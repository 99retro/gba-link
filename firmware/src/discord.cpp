// What the GBA is doing, on its owner's Discord profile ("Playing The Minish Cap", its line of what goes on, the
// achievements, the time), with no computer and no Discord app open: the way consoles do it.
//
// Signing in is Discord's way for devices with no keyboard (OAuth2's device flow, as Google's for the Drive): the
// Link asks for a code, the owner types it at discord.com/activate on any phone or computer, and the Link is handed
// a token to keep. The app is a public client: no secret here or anywhere. The permission asked for is the narrowest
// there is, sdk.social_layer_presence: the status, nothing of messages, friends or servers.
//
// The status is a "headless session" of Discord's Social SDK (users/@me/headless-sessions), the call the SDK makes
// for consoles. It is not in Discord's documentation: it is what Switch homebrew uses (switch-discord-activity,
// llsc12/SwitchRPC) and what the SDK itself sends. A session is kept alive by posting it again (each 15 minutes); a
// new game is a new session (the old one taken off first, or Discord keeps the old timer and image).
//
// Every call to Discord is made from discord_turn(), on games.cpp's task (the one with room for TLS), and may take
// seconds: no task of its own, the Link's internal RAM has no 12 KB left for one.
#include "discord.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>

#include "json.h"

void logf(const char *fmt, ...);

static const char *const API = "https://discord.com/api/v10";
static const char *const SDK = "https://gaming-sdk.com/api/v9";  // the Social SDK's own address for the same API
static const char *const SCOPE = "openid sdk.social_layer_presence";
static const uint32_t KEEP_MS = 15 * 60 * 1000, CHANGE_MS = 15000;  // posted again at least each 15 min, at most each 15 s

enum State { OFF, ASKING, CODE, ON, FAILED };
static volatile State state;
static volatile bool want_login, want_logout;
static String refresh, pass, session, device, posted, posted_key;                         // (the task's own)
static String user_code, verify_url, account, problem, shown;                               // (behind the lock)
static uint32_t access_until, code_until, poll_ms = 5000, posted_at, first_seen;
static SemaphoreHandle_t lock;

static void show(String &what, const String &value) {
    xSemaphoreTake(lock, portMAX_DELAY);
    what = value;
    xSemaphoreGive(lock);
}

// One HTTPS request to Discord: the status (0: it did not get there) and its answer.
static esp_err_t on_http(esp_http_client_event_t *event) {
    if (event->event_id == HTTP_EVENT_ON_DATA) ((String *)event->user_data)->concat((const char *)event->data, event->data_len);
    return ESP_OK;
}

static int call(const String &url, const char *type, const String &body, String &answer, bool signed_in = true) {
    answer = "";
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 20000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &answer;
    config.buffer_size_tx = 2048;  // the token in the header is long
    config.method = body.length() || type ? HTTP_METHOD_POST : HTTP_METHOD_GET;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    String bearer = "Bearer " + pass;
    if (signed_in) esp_http_client_set_header(http, "Authorization", bearer.c_str());
    esp_http_client_set_header(http, "User-Agent", "Discord Embedded/0.0.8");  // the SDK's, as the Switch's homebrew sends it
    if (type) esp_http_client_set_header(http, "Content-Type", type);
    if (body.length()) esp_http_client_set_post_field(http, body.c_str(), body.length());
    int status = esp_http_client_perform(http) == ESP_OK ? esp_http_client_get_status_code(http) : 0;
    esp_http_client_cleanup(http);
    return status;
}

static int form(const char *door, const String &fields, String &answer) {
    return call(String(SDK) + door, "application/x-www-form-urlencoded", fields + "&client_id=" + DISCORD_APP, answer, false);
}

static void keep() {
    Preferences prefs;
    prefs.begin("discord", false);
    prefs.putString("refresh", refresh);
    prefs.putString("account", account);
}

static void forget(const char *why) {
    refresh = pass = session = posted = posted_key = "";
    show(account, "");
    show(shown, "");
    show(problem, why);
    keep();
    state = *why ? FAILED : OFF;
}

// The tokens of an answer of /oauth2/token: kept (the refresh token changes each time).
static bool took(const String &answer) {
    if (!discord_value(answer, "access_token").length()) return false;
    pass = discord_value(answer, "access_token");
    access_until = millis() + (max(discord_value(answer, "expires_in").toInt(), 120L) - 60) * 1000;
    if (discord_value(answer, "refresh_token").length()) refresh = discord_value(answer, "refresh_token");
    keep();
    return true;
}

static bool token() {  // an access token that is still good
    if (pass.length() && (int32_t)(millis() - access_until) < 0) return true;
    String answer;
    int status = form("/oauth2/token", "grant_type=refresh_token&refresh_token=" + refresh, answer);
    if (status == 200 && took(answer)) return true;
    logf("discord: no token (%d %s)", status, discord_value(answer, "error").c_str());
    if (status == 400 || status == 401) forget("Discord no longer lets the Link in: connect again");  // the owner took the access back
    return false;
}

// ---------------------------------------------------------------- signing in

static void ask_code() {
    String answer;
    state = ASKING;
    int status = form("/oauth2/device/authorize", "scope=openid%20sdk.social_layer_presence", answer);
    if (status != 200 || !discord_value(answer, "device_code").length()) {
        logf("discord: no code (%d %s)", status, answer.substring(0, 120).c_str());
        show(problem, "Discord gave no code (" + String(status) + ")");
        state = FAILED;
        return;
    }
    device = discord_value(answer, "device_code");
    poll_ms = max(discord_value(answer, "interval").toInt(), 5L) * 1000;
    code_until = millis() + discord_value(answer, "expires_in").toInt() * 1000;
    show(user_code, discord_value(answer, "user_code"));
    show(verify_url, discord_value(answer, "verification_uri_complete"));
    show(problem, "");
    state = CODE;
}

static void wait_code() {  // the owner typing the code: Discord says "authorization_pending" until then
    if ((int32_t)(millis() - code_until) >= 0) {
        show(problem, "The code was not typed in time");
        state = FAILED;
        return;
    }
    String answer;
    int status = form("/oauth2/token", "grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&device_code=" + device, answer);
    if (status != 200) {
        String error = discord_value(answer, "error");
        if (error == "slow_down") poll_ms += 5000;
        else if (error.length() && error != "authorization_pending") {
            show(problem, "Discord said " + error);
            state = FAILED;
        }
        return;
    }
    if (!took(answer)) return;
    state = ON;
    logf("discord: linked");
}

static bool name_me() {  // the account's name for the page and the TV, once a boot (it can change on Discord)
    String answer;
    if (call(String(SDK) + "/oauth2/@me", nullptr, "", answer) != 200) return false;
    String user = answer.substring(max(answer.indexOf("\"user\""), 0));  // after the app's own part: its name is the app's
    String name = discord_value(user, "global_name");
    show(account, name.length() ? name : discord_value(user, "username"));
    keep();
    return true;
}

// ---------------------------------------------------------------- the status

static bool post(const String &activity, bool with_session) {
    String body = "{\"activities\":[" + activity + "]" + (with_session && session.length() ? ",\"token\":" + json(session) : String()) + "}", answer;
    int status = call(String(SDK) + "/users/@me/headless-sessions", "application/json", body, answer);
    if (status == 401) {
        pass = "";
        if (!token()) return false;
        status = call(String(SDK) + "/users/@me/headless-sessions", "application/json", body, answer);
    }
    if (status != 200 && with_session && session.length()) return session = "", post(activity, false);  // the session ended on Discord's side
    if (status != 200) {
        logf("discord: status refused (%d %s)", status, answer.substring(0, 160).c_str());
        show(problem, "Discord refused the status (" + String(status) + ")");
        return false;
    }
    session = discord_value(answer, "token");
    show(problem, "");
    return true;
}

static void drop() {  // the status off Discord
    if (!session.length()) return;
    String answer;
    call(String(SDK) + "/users/@me/headless-sessions/delete", "application/json", "{\"token\":" + json(session) + "}", answer);
    session = "";
}

static void update() {
    LinkNow now = link_now();
    uint32_t clock = time(nullptr) > 1700000000 ? (uint32_t)time(nullptr) : 0;
    String key = String(now.where) + now.md5;
    if (key != posted_key) first_seen = clock;
    String activity = discord_activity(now, link_text, clock, first_seen);
    if (!activity.length()) {
        if (posted.length()) drop(), posted = "", posted_key = key, show(shown, "");
        return;
    }
    bool fresh = key != posted_key, changed = activity != posted, due = (int32_t)(millis() - posted_at - KEEP_MS) >= 0;
    if (!fresh && !(changed && (int32_t)(millis() - posted_at - CHANGE_MS) >= 0) && !due) return;
    if (!token()) return;
    if (fresh && session.length()) drop(), delay(2000);  // a new game: a new session, or Discord keeps the old timer
    if (post(activity, !fresh)) posted = activity, posted_key = key, posted_at = millis(), show(shown, activity);
}

void discord_turn() {
    static uint32_t next;
    if ((int32_t)(millis() - next) < 0 && !want_login && !want_logout) return;
    next = millis() + (state == CODE ? poll_ms : 5000);
    if (want_logout) {
        want_logout = want_login = false;
        if (state == ON && token()) {
            drop();
            String answer;
            form("/oauth2/token/revoke", "token=" + refresh + "&token_type_hint=refresh_token", answer);
        }
        forget("");
        logf("discord: unlinked");
    }
    if (want_login) want_login = false, refresh = pass = session = "", ask_code();
    if (state == CODE) wait_code();
    static bool named;
    if (state != ON) named = false;
    if (state == ON && WiFi.isConnected() && token()) {
        if (!named) named = name_me();
        update();
    }
}

void discord_begin() {
    lock = xSemaphoreCreateMutex();
    Preferences prefs;
    prefs.begin("discord", true);
    refresh = prefs.getString("refresh", "");
    account = prefs.getString("account", "");
    if (refresh.length()) state = ON;
}

void discord_connect() { want_login = true; }

void discord_disconnect() { want_logout = true; }

static const char *const NAMES[] = {"off", "asking", "code", "on", "error"};

String discord_json() {
    xSemaphoreTake(lock, portMAX_DELAY);
    int32_t left = state == CODE ? (int32_t)(code_until - millis()) / 1000 : 0;
    String out = String("{\"state\":\"") + NAMES[state] + "\",\"code\":" + json(state == CODE ? user_code : String()) + ",\"url\":" + json(state == CODE ? verify_url : String()) +
                 ",\"expires\":" + String(max(left, (int32_t)0)) + ",\"account\":" + json(account) + ",\"shown\":" + (shown.length() ? shown : String("null")) +
                 ",\"error\":" + json(problem) + "}";
    xSemaphoreGive(lock);
    return out;
}
