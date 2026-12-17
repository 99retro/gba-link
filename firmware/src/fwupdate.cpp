// The Link's own firmware from the project's releases on GitHub (fwupdate, not update: the core has an Update.h).
// Which release is the newest comes from where github.com sends a visit to <repo>/releases/latest (its tag), not
// from api.github.com: that one answers only 60 times an hour per address, and a house with other things asking
// has none left. The firmware is the release's gba-link-<version>-ota.bin, written to the other half of the
// flash as it comes (certificates checked against the built-in bundle); the board keeps running the old one until
// it restarts, and that waits for no game running.
#include "fwupdate.h"
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include "json.h"
#include "ra.h"
#include "fwupdate_text.h"

void logf(const char *fmt, ...);
void link_restart(const char *why);
extern const char *const LINK_VERSION;

static const char *const REPO = "https://github.com/99retro/gba-link";
static SemaphoreHandle_t lock;
static String latest, state, from;  // behind the lock. from: a firmware from somewhere else, asked for on the page
static volatile bool automatic, want_look, want_install, want_try, installed;
static volatile uint32_t looks;

static void say(const String &text) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool news = state != text;
    state = text;
    xSemaphoreGive(lock);
    if (news && text.length() && text.indexOf('%') < 0) logf("update: %s", text.c_str());
}

UpdateView update_view() {
    UpdateView v;
    xSemaphoreTake(lock, portMAX_DELAY);
    v.latest = latest, v.state = state;
    xSemaphoreGive(lock);
    v.newer = update_newer(v.latest, LINK_VERSION);
    v.automatic = automatic;
    return v;
}

static void agent(char *out, size_t size) { snprintf(out, size, "GBALink/%s (ESP32-S3; EZ-Flash Omega DE)", LINK_VERSION); }

static esp_err_t on_look(esp_http_client_event_t *event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Location")) *(String *)event->user_data = event->header_value;
    return ESP_OK;
}

static void look() {
    char name[64];
    agent(name, sizeof name);
    String url = String(REPO) + "/releases/latest", location;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.user_agent = name;
    config.timeout_ms = 8000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.disable_auto_redirect = true;  // where it sends us is the answer
    config.buffer_size = 2048;
    config.event_handler = on_look;
    config.user_data = &location;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    esp_err_t err = esp_http_client_perform(http);
    int status = esp_http_client_get_status_code(http);
    esp_http_client_cleanup(http);
    String found = update_version(update_tag(location));
    if (!found.length()) {
        logf("update: GitHub did not say which release is the newest (error %d, status %d)", (int)err, status);
        return;  // what was known before stays
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    bool news = found != latest;
    latest = found;
    xSemaphoreGive(lock);
    if (news) logf("update: the newest release is %s, this is %s", found.c_str(), LINK_VERSION);
    looks = looks + 1;
}

struct Download {
    bool keep, begun, failed;
    size_t got, total;
    uint8_t first;
    const char *what;
};

static esp_err_t on_firmware(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA || !event->data_len || esp_http_client_get_status_code(event->client) != 200) return ESP_OK;  // not the redirect's own page
    Download *d = (Download *)event->user_data;
    if (!d->begun) {
        int64_t length = esp_http_client_get_content_length(event->client);
        d->total = length > 0 ? (size_t)length : 0;
        d->first = *(uint8_t *)event->data;
        if (d->first != 0xE9 || (d->keep && !Update.begin(d->total ? d->total : UPDATE_SIZE_UNKNOWN))) {  // 0xE9: an ESP32 program starts with it
            d->failed = true;
            return ESP_FAIL;
        }
        d->begun = true;
    }
    if (d->keep && Update.write((uint8_t *)event->data, event->data_len) != (size_t)event->data_len) {
        d->failed = true;
        return ESP_FAIL;
    }
    size_t before = d->got;
    d->got += event->data_len;
    if (d->total && before * 10 / d->total != d->got * 10 / d->total) say(String(d->what) + ": " + String((unsigned)(d->got * 100 / d->total)) + "%");
    return ESP_OK;
}

// The firmware at url into the other half of the flash (keep), or only fetched to see that it comes.
static bool download(const String &url, const char *what, bool keep) {
    char name[64];
    agent(name, sizeof name);
    Download d = {};
    d.keep = keep, d.what = what;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.user_agent = name;
    config.timeout_ms = 20000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    // GitHub sends the download on to a signed address of many hundreds of letters: it has to fit a header coming
    // and the request going. 8192 and not 4096: what malloc gives up to 4096 bytes is internal RAM, of which TLS
    // and the flash writer leave next to nothing (seen: down to 1 KB, the download dead at 1.2 MB); more is PSRAM.
    config.buffer_size = 8192;
    config.buffer_size_tx = 8192;
    config.event_handler = on_firmware;
    config.user_data = &d;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    esp_err_t err = esp_http_client_perform(http);
    int status = esp_http_client_get_status_code(http);
    esp_http_client_cleanup(http);
    bool ok = err == ESP_OK && status == 200 && d.begun && !d.failed && (!d.total || d.got == d.total);
    if (keep && ok && !Update.end(true)) {
        String why = Update.errorString();
        Update.abort();
        say(String(what) + ": not installed (" + why + ")");
        return false;
    }
    if (keep && d.begun && !ok) Update.abort();
    if (!ok) say(String(what) + ": the download failed (error " + String((int)err) + ", status " + String(status) + ", " + String((unsigned)d.got) + " bytes" + (d.begun || !d.got ? "" : ", not a firmware") + (d.failed && d.begun ? String(", ") + Update.errorString() : String()) + ", memory down to " + String((unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024) + " KB)");
    else if (!keep) say(String(what) + ": the download works (" + String((unsigned)d.got) + " bytes), nothing installed");
    return ok;
}

static void install(bool keep) {
    xSemaphoreTake(lock, portMAX_DELAY);
    String url = from, version = latest;
    from = "";
    xSemaphoreGive(lock);
    String what = url.length() ? String("a firmware from elsewhere") : version;
    if (!url.length()) {
        if (!version.length()) return say("GitHub was not reached yet: nothing to install");
        url = String(REPO) + "/releases/download/v" + version + "/gba-link-" + version + "-ota.bin";
    }
    say(what + ": 0%");
    if (!download(url, what.c_str(), keep) || !keep) return;
    installed = true;
    say(what + " installed: the Link restarts into it when no game is running");
}

// No game to disturb: no agent answering on the cable.
static bool quiet() { return !ra_present_key().length(); }

void update_turn() {
    static uint32_t next_look = 60000;
    static uint8_t tries;  // by itself: three tries per start, ten minutes apart; a release that does not install
    static uint32_t next_try;  // is not fetched over and over
    if (!lock) return;
    if (installed) {
        if (quiet()) link_restart("update: new firmware installed");
        return;
    }
    if (WiFi.status() != WL_CONNECTED) return;
    if (want_look || (int32_t)(millis() - next_look) >= 0) {
        look();
        want_look = false;
        next_look = millis() + 24 * 3600 * 1000;
    }
    if (want_try) want_try = false, install(false);
    bool go = want_install;
    if (!go && automatic && tries < 3 && (int32_t)(millis() - next_try) >= 0 && quiet() && update_view().newer) go = true, tries++, next_try = millis() + 600000;
    if (go) want_install = false, install(true);
}

bool update_look() {
    uint32_t before = looks;
    want_look = true;
    for (int i = 0; i < 100 && want_look; i++) delay(100);
    return looks != before;
}

void update_install(const String &url) {
    xSemaphoreTake(lock, portMAX_DELAY);
    from = url;
    xSemaphoreGive(lock);
    want_install = true;
}

void update_automatic(bool on) {
    automatic = on;
    Preferences prefs;
    prefs.begin("update");
    prefs.putBool("auto", on);
    prefs.end();
    logf("update: by itself %s", on ? "on" : "off");
}

void update_begin() {
    lock = xSemaphoreCreateMutex();
    Preferences prefs;
    prefs.begin("update", true);
    automatic = prefs.getBool("auto", false);
    prefs.end();
}

String update_json() {
    UpdateView v = update_view();
    return "{\"version\":" + json(LINK_VERSION) + ",\"latest\":" + json(v.latest) + ",\"newer\":" + json(v.newer) + ",\"auto\":" + json(v.automatic) + ",\"state\":" + json(v.state) + "}";
}

void update_web(WebServer &web) {
    web.on("/api/update", HTTP_GET, [&web] { web.send(200, "application/json", update_json()); });
    web.on("/update", HTTP_POST, [&web] {
        String action = web.arg("action");
        if (action == "check") update_look();
        else if (action == "install") update_install(web.arg("url"));
        else if (action == "try") want_try = true;
        else if (action == "auto") update_automatic(web.arg("value").toInt());
        else return web.send(400, "text/plain", "action: check, install, auto or try");
        web.send(200, "application/json", update_json());
    });
}
