// Copies of the saves in the owner's Google Drive: SAROO Link's drive.cpp (itself SC64 Link's), for GBA saves.
//
// Every new copy saves.cpp makes of a game's save also goes to a folder "GBA Link" in a Google Drive, a file of
// its own named after the game and the time: the folder is the history. Any of them comes back through the page
// as a .sav file, which goes into the card's SAVER folder as it is (the Link cannot write the cartridge's save).
//
// Signing in is Google's way for devices with no keyboard: the Link asks for a code, the owner types it at
// google.com/device on any phone or computer, and the Link is handed a token to keep. It asks for the narrowest
// permission there is (drive.file): the files this app itself makes, nothing else in the Drive. The app's secret
// is not in this firmware: codes and tokens are asked for through SC64 Link's relay (its relay/worker.js, POST
// /drive/code and /drive/token, which have nothing of the N64 in them), so Google's page names the app that is
// registered there. The saves go straight to Google.
//
// One task, started when there is something to do; every call to Google is made from it and may take seconds.
#include "drive.h"

#include <MD5Builder.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>

#include "drive_text.h"
#include "saves.h"
#include "json.h"

void logf(const char *fmt, ...);
#include <LittleFS.h>
#include <vector>

static const char *const RELAY = "https://sc64-link-relay.udemyfreecourses.workers.dev";
static const char *const FOLDER = "GBA Link";
static const char *const API = "https://www.googleapis.com/drive/v3/files";
static const char *const UPLOAD = "https://www.googleapis.com/upload/drive/v3/files";
static const size_t KEPT = 200;  // copies left in the folder, all games together

enum State { OFF, ASKING, CODE, ON, FAILED };
static volatile State state;
static volatile bool want_login, want_logout, want_sync;
static std::vector<std::pair<String, String>> queue;  // (path in the Link's flash, game), behind the lock
static String fetch_id, fetched_name;                 // a copy asked for by the page, and the one held
static std::vector<uint8_t> fetched;                  // (behind the lock)
static const char *volatile busy = "";
static String refresh, pass, folder, sent;                                                          // (the task's own)
static String user_code, verify_url, account, last, problem, versions = "[]", folder_shown;  // (shown: behind the lock)
static uint32_t access_until, code_until, retry_at;
static SemaphoreHandle_t lock;
static TaskHandle_t task;

static void show(String &what, const String &value) {
    xSemaphoreTake(lock, portMAX_DELAY);
    what = value;
    xSemaphoreGive(lock);
}

// ---------------------------------------------------------------- calls

struct Body {
    char *data;
    size_t length;
};

static esp_err_t on_http(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    int status = esp_http_client_get_status_code(event->client);
    if (status >= 300 && status < 400) return ESP_OK;  // the note that comes with a redirect is not the answer
    Body *body = (Body *)event->user_data;
    // In PSRAM: an answer may be a whole save file. ponytail: grown a piece at a time, fine for half a megabyte.
    char *grown = (char *)ps_realloc(body->data, body->length + event->data_len + 1);
    if (!grown) return ESP_FAIL;
    memcpy(grown + body->length, event->data, event->data_len);
    body->data = grown;
    body->length += event->data_len;
    body->data[body->length] = 0;
    return ESP_OK;
}

// One HTTPS request: the status (0: it did not get there) and what came back, which the caller frees.
static int call(esp_http_client_method_t method, const String &url, const char *type, const void *data, size_t length, Body &body, bool signed_in = true) {
    body = {};
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 30000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &body;
    config.buffer_size_tx = 2048;  // the token in the header is long
    esp_http_client_handle_t http = esp_http_client_init(&config);
    esp_http_client_set_method(http, method);
    String bearer = "Bearer " + pass;
    if (signed_in) esp_http_client_set_header(http, "Authorization", bearer.c_str());
    if (type) esp_http_client_set_header(http, "Content-Type", type);
    if (data) esp_http_client_set_post_field(http, (const char *)data, length);
    int status = esp_http_client_perform(http) == ESP_OK ? esp_http_client_get_status_code(http) : 0;
    esp_http_client_cleanup(http);
    return status;
}

// The same for an answer that is text.
static int ask(esp_http_client_method_t method, const String &url, const char *type, const void *data, size_t length, String &answer, bool signed_in = true) {
    Body body;
    int status = call(method, url, type, data, length, body, signed_in);
    answer = body.data ? String(body.data) : String();
    free(body.data);
    return status;
}

static int form(const char *door, const String &fields, String &answer) {
    return ask(HTTP_METHOD_POST, String(RELAY) + door, "application/x-www-form-urlencoded", fields.c_str(), fields.length(), answer, false);
}

static void keep() {
    Preferences prefs;
    prefs.begin("drive", false);
    prefs.putString("refresh", refresh);
    prefs.putString("account", account);
}

static void forget(const char *why) {
    refresh = pass = sent = "";
    show(account, "");
    show(versions, "[]");
    show(last, "");
    show(problem, why);
    keep();
    state = *why ? FAILED : OFF;
}

// ---------------------------------------------------------------- signing in

static bool token() {  // an access token that is still good
    if (pass.length() && (int32_t)(millis() - access_until) < 0) return true;
    String answer;
    int status = form("/drive/token", "refresh_token=" + drive_escaped(refresh), answer);
    if (status == 200 && drive_value(answer, "access_token").length()) {
        pass = drive_value(answer, "access_token");
        access_until = millis() + (max(drive_value(answer, "expires_in").toInt(), 120L) - 60) * 1000;
        return true;
    }
    logf("drive: no token (%d %s: %s)", status, drive_value(answer, "error").c_str(), drive_value(answer, "error_description").c_str());
    if (status == 400 || status == 401) forget("Google no longer lets the Link in: connect again");  // the owner took the access back
    return false;
}

static void login() {
    want_login = false;
    state = ASKING;
    show(problem, "");
    String answer;
    int status = form("/drive/code", "", answer);
    String device = drive_value(answer, "device_code");
    if (status != 200 || !device.length()) {
        logf("drive: no code (%d %s)", status, drive_value(answer, "error").c_str());
        show(problem, status == 501 ? "this relay has no Google sign-in" : "could not ask Google for a code");
        state = refresh.length() ? ON : FAILED;
        return;
    }
    show(user_code, drive_value(answer, "user_code"));
    show(verify_url, drive_value(answer, "verification_url"));
    uint32_t every = max(drive_value(answer, "interval").toInt(), 5L) * 1000, life = max(drive_value(answer, "expires_in").toInt(), 60L) * 1000;
    code_until = millis() + life;
    state = CODE;
    for (uint32_t began = millis(); millis() - began < life && !want_logout && !want_login;) {
        for (uint32_t waited = 0; waited < every && !want_logout && !want_login; waited += 250) delay(250);
        status = form("/drive/token", "device_code=" + drive_escaped(device), answer);
        String error = drive_value(answer, "error");
        if (status == 200 && drive_value(answer, "refresh_token").length()) {
            refresh = drive_value(answer, "refresh_token");
            pass = drive_value(answer, "access_token");
            access_until = millis() + (max(drive_value(answer, "expires_in").toInt(), 120L) - 60) * 1000;
            String who;
            if (ask(HTTP_METHOD_GET, "https://www.googleapis.com/drive/v3/about?fields=user(emailAddress)", nullptr, nullptr, 0, who) == 200) {
                show(account, drive_value(who, "emailAddress"));
            }
            keep();
            logf("drive: connected");
            state = ON;
            saves_send_newest();  // what the Link already kept goes up too: the newest copy of each game
            want_sync = true;
            return;
        }
        if (error == "slow_down") every += 5000;
        else if (error != "authorization_pending" && status) {
            logf("drive: sign-in ended (%d %s)", status, error.c_str());
            show(problem, error == "access_denied" ? "the access was refused at Google's page" : "Google did not accept the sign-in");
            state = refresh.length() ? ON : FAILED;
            return;
        }
    }
    if (!want_login) show(problem, want_logout ? "" : "the code ran out: connect again");
    state = refresh.length() ? ON : want_logout ? OFF : FAILED;
}

// ---------------------------------------------------------------- the copies

// The folder is looked for every time: one the owner threw away is simply made again.
static bool find_folder() {
    String answer, query = String("name='") + FOLDER + "' and mimeType='application/vnd.google-apps.folder' and trashed=false";
    if (ask(HTTP_METHOD_GET, String(API) + "?fields=files(id)&q=" + drive_escaped(query), nullptr, nullptr, 0, answer) != 200) return false;
    folder = drive_value(answer, "id");
    if (!folder.length()) {
        String make = String("{\"name\":") + json(FOLDER) + ",\"mimeType\":\"application/vnd.google-apps.folder\"}";
        if (ask(HTTP_METHOD_POST, String(API) + "?fields=id", "application/json", make.c_str(), make.length(), answer) != 200) return false;
        folder = drive_value(answer, "id");
    }
    show(folder_shown, folder);
    return folder.length() > 0;
}

// The copies in the folder, newest first, also as the page's list.
static bool list(std::vector<DriveFile> &files) {
    String answer, query = "'" + folder + "' in parents and trashed=false";
    String url = String(API) + "?pageSize=200&orderBy=createdTime%20desc&fields=files(id,name,md5Checksum,size,createdTime)&q=" + drive_escaped(query);
    if (ask(HTTP_METHOD_GET, url, nullptr, nullptr, 0, answer) != 200) return false;
    files = drive_files(answer);
    String text = "[";
    for (size_t i = 0; i < files.size(); i++)
        text += String(i ? "," : "") + "{\"id\":" + json(files[i].id) + ",\"name\":" + json(files[i].name) + ",\"time\":" + json(files[i].time) + ",\"size\":" + files[i].size + "}";
    show(versions, text + "]");
    show(last, files.empty() ? String() : files[0].time);
    return true;
}

static int create(const String &name, const uint8_t *data, size_t size) {
    String head = String("--gbalink\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n{\"name\":") + json(name) + ",\"parents\":[" + json(folder) +
                  "]}\r\n--gbalink\r\nContent-Type: application/octet-stream\r\n\r\n", answer;
    const char *tail = "\r\n--gbalink--";
    uint8_t *whole = (uint8_t *)ps_malloc(head.length() + size + strlen(tail));
    if (!whole) return 0;
    memcpy(whole, head.c_str(), head.length());
    memcpy(whole + head.length(), data, size);
    memcpy(whole + head.length() + size, tail, strlen(tail));
    int status = ask(HTTP_METHOD_POST, String(UPLOAD) + "?uploadType=multipart&fields=id", "multipart/related; boundary=gbalink", whole, head.length() + size + strlen(tail), answer);
    free(whole);
    return status;
}

// "Zelda Minish Cap 2026-12-17 03-20.sav", from the copy's Unix time.
static String copy_name(const String &path, const String &game) {
    time_t t = path.substring(path.lastIndexOf('/') + 1).toInt();
    struct tm when;
    localtime_r(&t, &when);
    char stamp[24];
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M", &when);
    String name = game.length() ? game : path.substring(7, 15);
    name.replace("/", " ");
    return name + " " + stamp + ".sav";
}

// What is queued goes up; the folder's oldest beyond KEPT go away. False: try again later.
static bool send_copies() {
    std::vector<DriveFile> files;
    busy = "listing";
    if (!token() || !find_folder()) return false;
    for (;;) {
        xSemaphoreTake(lock, portMAX_DELAY);
        if (queue.empty()) {
            xSemaphoreGive(lock);
            break;
        }
        auto next = queue.front();
        xSemaphoreGive(lock);
        File f = LittleFS.open(next.first, "r");
        if (f) {
            std::vector<uint8_t> data(f.size());
            f.read(data.data(), data.size());
            f.close();
            busy = "sending";
            int status = create(copy_name(next.first, next.second), data.data(), data.size());
            logf(status == 200 ? "drive: %s sent" : "drive: %s did not go up", next.first.c_str());
            if (status != 200) return false;
        }
        xSemaphoreTake(lock, portMAX_DELAY);
        if (!queue.empty() && queue.front() == next) queue.erase(queue.begin());
        xSemaphoreGive(lock);
    }
    if (!list(files)) return false;
    for (size_t i = KEPT; i < files.size(); i++) {
        String gone;
        ask(HTTP_METHOD_DELETE, String(API) + "/" + files[i].id, nullptr, nullptr, 0, gone);
    }
    return true;
}

// One copy of the folder down into the Link's memory, for the page to take.
static void bring(const String &id) {
    busy = "fetching";
    Body body = {};
    int status = token() ? call(HTTP_METHOD_GET, String(API) + "/" + drive_escaped(id) + "?alt=media", nullptr, nullptr, 0, body) : 0;
    String name;
    if (status == 200) {
        String about;
        if (ask(HTTP_METHOD_GET, String(API) + "/" + drive_escaped(id) + "?fields=name", nullptr, nullptr, 0, about) == 200) name = drive_value(about, "name");
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    fetched.assign((uint8_t *)body.data, (uint8_t *)body.data + (status == 200 ? body.length : 0));
    fetched_name = status == 200 ? (name.length() ? name : String("save.sav")) : String();
    xSemaphoreGive(lock);
    if (status != 200) show(problem, "the copy did not come down from Google");
    free(body.data);
}

// ---------------------------------------------------------------- the task

static void run(void *) {
    for (;; delay(1000)) {
        busy = "";
        if (want_logout) {
            want_logout = false;
            forget("");
        }
        if (WiFi.status() != WL_CONNECTED) continue;
        if (want_login) login();
        if (state != ON) continue;
        xSemaphoreTake(lock, portMAX_DELAY);
        String id = fetch_id;
        fetch_id = "";
        bool queued = !queue.empty();
        xSemaphoreGive(lock);
        if (id.length()) bring(id);
        if (!want_sync && (!queued || (int32_t)(millis() - retry_at) < 0)) continue;
        want_sync = false;
        retry_at = millis() + (send_copies() ? 0 : 300000);  // what did not go up is tried again in five minutes
    }
}

static void wake() {
    if (!task) xTaskCreate(run, "drive", 12288, nullptr, 1, &task);  // room for a TLS handshake
}

void drive_begin() {
    lock = xSemaphoreCreateMutex();
    Preferences prefs;
    prefs.begin("drive", true);
    refresh = prefs.getString("refresh", "");
    account = prefs.getString("account", "");
    if (!refresh.length()) return;
    state = ON;
    wake();
}

void drive_connect() {
    want_login = true;
    wake();
}

void drive_disconnect() {
    want_logout = true;
    wake();
}

void drive_sync() { want_sync = true; }

void drive_send(const String &path, const String &game) {
    if (!lock || (state != ON && state != CODE)) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    queue.push_back({path, game});
    xSemaphoreGive(lock);
}

void drive_fetch(const String &id) {
    xSemaphoreTake(lock, portMAX_DELAY);
    fetch_id = id;
    fetched.clear();
    fetched_name = "";
    xSemaphoreGive(lock);
}

bool drive_fetched(std::vector<uint8_t> &out, String &name) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool there = fetched_name.length() > 0;
    if (there) out = fetched, name = fetched_name;
    xSemaphoreGive(lock);
    return there;
}

String drive_json() {
    static const char *const names[] = {"off", "asking", "code", "on", "error"};
    State now = state;
    xSemaphoreTake(lock, portMAX_DELAY);
    String text = String("{\"state\":\"") + names[now] + "\",\"code\":" + json(now == CODE ? user_code : String()) + ",\"url\":" + json(now == CODE ? verify_url : String()) +
                  ",\"expires\":" + (now == CODE ? max((int32_t)(code_until - millis()) / 1000, (int32_t)0) : 0) + ",\"account\":" + json(account) + ",\"folder\":" + json(FOLDER) +
                  ",\"busy\":" + json(busy) + ",\"queued\":" + String(queue.size()) + ",\"last\":" + json(last) + ",\"error\":" + json(problem) + ",\"versions\":" + versions +
                  ",\"fetched\":" + json(fetched_name) + "}";
    xSemaphoreGive(lock);
    return text;
}
