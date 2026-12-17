// RetroAchievements on GBA Link.
//
// The link agent in the game answers memory reads over the link port. This
// module runs rcheevos' rc_client, lets it tell us which bytes it reads,
// fetches exactly those through the agent and evaluates the achievements.
//
// Softcore only, and best effort: the words of a "frame" are read one after
// the other while the game keeps running (about 4 kB/s), so we see a few
// states per second, not every frame, and values read together may be a few
// milliseconds apart. A frame is only evaluated when everything it reads was
// fetched (see read_memory).
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <setjmp.h>

#include "json.h"
#include "link.h"
#include "ra.h"
#include "rc_client.h"
#include "rc_consoles.h"

extern const char *const LINK_VERSION;
void logf(const char *fmt, ...);

// RetroAchievements' view of GBA memory: IWRAM, then EWRAM, then save RAM.
static const uint32_t RA_SIZE = 0x58000;
static const uint32_t MAX_WORDS = 1024;                 // 2 kB a frame: about two frames a second
static const uint16_t WANTED = 0xFFFF;
static const uint32_t PROBE_MS = 2000, STALE_MS = 5000;

static rc_client_t *rc;
static SemaphoreHandle_t state_lock, link_lock;
static String status = "starting", want_user, want_password, want_hash;
static bool want_login, want_logout;
static volatile int login_state;                        // 0 idle or done, 1 in progress, 2 failed

static uint16_t *slot;                                  // per RA word: 0 unwanted, WANTED, or snapshot index + 1
static uint32_t list[MAX_WORDS];                        // wanted RA words, ascending
static uint16_t snapshot[MAX_WORDS];
static uint32_t wanted;
static bool list_changed, have_snapshot, full, in_frame;
static jmp_buf frame_abort;

static String game_title, game_key, shown_user, last_unlock;
static bool game_loaded, need_hash;
static uint32_t frames, aborted_frames, unlocked, total, frame_ms;

static void set_status(const String &text) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (status != text) logf("ra: %s", text.c_str());
    status = text;
    xSemaphoreGive(state_lock);
}

static uint32_t gba_address(uint32_t ra) {
    if (ra < 0x8000) return 0x03000000 + ra;
    if (ra < 0x48000) return 0x02000000 + ra - 0x8000;
    return 0x0E000000 + ra - 0x48000;
}

// ---------------------------------------------------------------- memory for rc_client

static bool want(uint32_t word) {
    if (slot[word]) return true;
    if (wanted == MAX_WORDS) {
        if (!full) logf("ra: this set reads more memory than the %lu words allowed, some achievements are off",
                        (unsigned long)MAX_WORDS);
        return !(full = true);
    }
    slot[word] = WANTED;
    wanted++;
    return list_changed = true;
}

// rc_client reads game memory through here, and that is also how we learn which bytes it
// needs. All reads of a frame happen before any achievement is tested, so when a read
// lands on memory that was not fetched yet (typically the target of a pointer that just
// moved) the frame is abandoned: evaluating it on made-up zeroes could unlock something.
// Outside a frame (load-time validation) the answer only has to be "this address exists".
static uint32_t read_memory(uint32_t address, uint8_t *buffer, uint32_t num_bytes, rc_client_t *) {
    if (!num_bytes || address >= RA_SIZE || num_bytes > RA_SIZE - address) return 0;
    bool missing = !have_snapshot;
    for (uint32_t word = address / 2; word <= (address + num_bytes - 1) / 2; word++) {
        if (!want(word)) return 0;                  // over the cap: rc_client disables what needs it
        missing = missing || slot[word] == WANTED;
    }
    if (missing) {
        if (in_frame) longjmp(frame_abort, 1);
        memset(buffer, 0, num_bytes);
        return num_bytes;
    }
    for (uint32_t i = 0; i < num_bytes; i++) {
        uint32_t a = address + i;
        buffer[i] = snapshot[slot[a / 2] - 1] >> (a & 1 ? 8 : 0);
    }
    return num_bytes;
}

// Fetch every wanted word through the agent. The words are grouped by the agent's 64 KiB
// pages, up to LINK_MAX_RUN a run, wherever in the page they are.
static bool read_snapshot() {
    static uint16_t fresh[MAX_WORDS];
    if (list_changed) {
        uint32_t n = 0;
        for (uint32_t word = 0; word < RA_SIZE / 2 && n < wanted; word++)
            if (slot[word]) list[n++] = word;
    }
    uint32_t start = millis();
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = true;
    for (uint32_t i = 0; ok && i < wanted;) {
        uint16_t offsets[LINK_MAX_RUN];
        int page = link_page(gba_address(list[i] * 2)), n = 0;
        while (i + n < wanted && n < LINK_MAX_RUN && link_page(gba_address(list[i + n] * 2)) == page) {
            offsets[n] = gba_address(list[i + n] * 2) & 0xFFFF;
            n++;
        }
        ok = link_run(page, offsets, n, fresh + i);
        i += n;
    }
    xSemaphoreGive(link_lock);
    if (!ok) return false;
    memcpy(snapshot, fresh, wanted * sizeof *fresh);
    if (list_changed) {
        for (uint32_t i = 0; i < wanted; i++) slot[list[i]] = i + 1;
        list_changed = false;
    }
    have_snapshot = true;
    frame_ms = millis() - start;
    return true;
}

// ---------------------------------------------------------------- server calls

struct Body {
    char *data;
    size_t length;
};

static esp_err_t on_http(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    Body *body = (Body *)event->user_data;
    char *grown = (char *)realloc(body->data, body->length + event->data_len + 1);
    if (!grown) return ESP_FAIL;
    memcpy(grown + body->length, event->data, event->data_len);
    body->data = grown;
    body->length += event->data_len;
    body->data[body->length] = 0;
    return ESP_OK;
}

// Blocking HTTPS request (certificates checked against the built-in bundle). rc_client is
// only ever driven from the RA task, so blocking it here is fine.
static void server_call(const rc_api_request_t *request, rc_client_server_callback_t callback, void *callback_data,
                        rc_client_t *client) {
    char agent[160];
    int n = snprintf(agent, sizeof agent, "GBALink/%s (ESP32-S3; EZ-Flash Omega DE) ", LINK_VERSION);
    rc_client_get_user_agent_clause(client, agent + n, sizeof agent - n);
    Body body = {};
    esp_http_client_config_t config = {};
    config.url = request->url;
    config.user_agent = agent;
    config.timeout_ms = 30000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &body;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    if (request->post_data) {
        esp_http_client_set_method(http, HTTP_METHOD_POST);
        esp_http_client_set_header(http, "Content-Type",
                                   request->content_type ? request->content_type : "application/x-www-form-urlencoded");
        esp_http_client_set_post_field(http, request->post_data, strlen(request->post_data));
    }
    rc_api_server_response_t response = {};
    response.http_status_code = esp_http_client_perform(http) == ESP_OK ? esp_http_client_get_status_code(http)
                                                                        : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    response.body = body.data ? body.data : "";
    response.body_length = body.length;
    callback(&response, callback_data);
    esp_http_client_cleanup(http);
    free(body.data);
}

static void on_done(int result, const char *error_message, rc_client_t *, void *userdata) {
    *(int *)userdata = result;
    if (result != RC_OK) logf("ra: %s", error_message ? error_message : "request failed");
}

static void on_event(const rc_client_event_t *event, rc_client_t *) {
    switch (event->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
            xSemaphoreTake(state_lock, portMAX_DELAY);
            last_unlock = String(event->achievement->title) + " (" + String(event->achievement->points) + ")";
            xSemaphoreGive(state_lock);
            logf("ra: UNLOCKED %s", event->achievement->title);
            break;
        case RC_CLIENT_EVENT_GAME_COMPLETED:
            logf("ra: game completed");
            break;
        case RC_CLIENT_EVENT_SERVER_ERROR:
            logf("ra: server error in %s: %s", event->server_error->api, event->server_error->error_message);
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------- the game

// What is running, from its cartridge header: "CODE-vv-cc title" (version, header checksum).
static bool probe(String &key, String &title) {
    uint8_t header[32];
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_read(0x080000A0, header, sizeof header);
    xSemaphoreGive(link_lock);
    if (!ok) return false;
    char text[16];
    title = "";
    for (int i = 0; i < 12 && header[i] >= 0x20 && header[i] < 0x7F; i++) title += (char)header[i];
    key = "";
    for (int i = 12; i < 16; i++) key += (char)(header[i] >= 0x20 && header[i] < 0x7F ? header[i] : '_');
    snprintf(text, sizeof text, "%02X%02X", header[0x1C], header[0x1D]);
    key += text;
    return true;
}

static void unload_game() {
    if (game_loaded) logf("ra: %s closed", game_title.c_str());
    rc_client_unload_game(rc);
    game_loaded = false;
    memset(slot, 0, RA_SIZE / 2 * sizeof *slot);
    wanted = 0;
    full = have_snapshot = list_changed = false;
    unlocked = total = 0;
}

static bool start_game(const String &key, const String &title) {
    unload_game();
    xSemaphoreTake(state_lock, portMAX_DELAY);
    game_key = key;
    game_title = title;
    xSemaphoreGive(state_lock);
    Preferences prefs;
    prefs.begin("hash", true);
    String hash = prefs.getString(key.c_str(), "");
    prefs.end();
    need_hash = hash.length() != 32;
    if (need_hash) {
        set_status("game " + title + " (" + key + ") needs the MD5 of its ROM: open the web page");
        return false;
    }
    int result = RC_NO_RESPONSE;
    rc_client_begin_load_game(rc, hash.c_str(), on_done, &result);
    if (result == RC_NO_GAME_LOADED) {              // not a ROM the site knows: ask for the MD5 again
        need_hash = true;
        set_status("RetroAchievements does not know this ROM (" + title + ", MD5 " + hash + ")");
        return false;
    }
    if (result != RC_OK) {
        set_status("could not load " + title + " from RetroAchievements, trying again");
        return false;
    }
    rc_client_user_game_summary_t summary;
    rc_client_get_user_game_summary(rc, &summary);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    game_title = rc_client_get_game_info(rc)->title;
    unlocked = summary.num_unlocked_achievements;
    total = summary.num_promoted_achievements;
    xSemaphoreGive(state_lock);
    game_loaded = true;
    frames = aborted_frames = 0;
    set_status("playing " + game_title);
    logf("ra: %lu of %lu achievements unlocked, watching %lu words", (unsigned long)unlocked, (unsigned long)total,
         (unsigned long)wanted);
    return true;
}

static bool logged_in() { return rc_client_get_user_info(rc) != nullptr; }

static void do_login(const String &user, const String &password, const String &token) {
    int result = RC_NO_RESPONSE;
    if (password.length()) {
        rc_client_begin_login_with_password(rc, user.c_str(), password.c_str(), on_done, &result);
    } else {
        rc_client_begin_login_with_token(rc, user.c_str(), token.c_str(), on_done, &result);
    }
    login_state = result == RC_OK ? 0 : 2;
    if (result != RC_OK) return;
    const rc_client_user_t *info = rc_client_get_user_info(rc);
    Preferences prefs;
    prefs.begin("ra");
    prefs.putString("user", info->username);
    prefs.putString("token", info->token);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    shown_user = info->display_name;
    xSemaphoreGive(state_lock);
    logf("ra: logged in as %s", info->display_name);
}

static void frame() {
    in_frame = true;
    if (setjmp(frame_abort) == 0) {
        rc_client_do_frame(rc);
        frames++;
    } else {
        aborted_frames++;                           // something was missing: nothing was tested
    }
    in_frame = false;
}

// ---------------------------------------------------------------- task

static void ra_task(void *) {
    uint32_t next_probe = 0, next_login = 0, alive = 0;
    for (;; delay(game_loaded ? 2 : 100)) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        bool login = want_login, logout = want_logout;
        String user = want_user, password = want_password, hash = want_hash;
        want_login = want_logout = false;
        want_password = want_hash = "";
        xSemaphoreGive(state_lock);

        if (hash.length() && game_key.length()) {
            Preferences prefs;
            prefs.begin("hash");
            prefs.putString(game_key.c_str(), hash);
            prefs.end();
            logf("ra: MD5 %s kept for %s", hash.c_str(), game_key.c_str());
            unload_game();
            game_key = "";
            next_probe = 0;
        }
        if (logout) {
            unload_game();
            rc_client_logout(rc);
            Preferences prefs;
            prefs.begin("ra");
            prefs.remove("user");
            prefs.remove("token");
            xSemaphoreTake(state_lock, portMAX_DELAY);
            shown_user = "";
            xSemaphoreGive(state_lock);
            logf("ra: logged out");
        }
        if (WiFi.status() != WL_CONNECTED) {
            set_status("no network");
            continue;
        }
        if (login) {
            do_login(user, password, "");
        } else if (!logged_in() && (int32_t)(millis() - next_login) >= 0) {
            next_login = millis() + 30000;
            Preferences prefs;
            prefs.begin("ra", true);
            if (prefs.isKey("token")) do_login(prefs.getString("user"), "", prefs.getString("token"));
        }
        if (!logged_in()) {
            if (game_loaded) unload_game();
            set_status("log in to RetroAchievements on the web page");
            continue;
        }

        if ((int32_t)(millis() - next_probe) >= 0) {
            next_probe = millis() + PROBE_MS;
            String key, title;
            if (!probe(key, title)) {
                if (!game_loaded) set_status("waiting for a game with the link agent");
            } else if (key != game_key || (!game_loaded && !need_hash)) {
                if (!start_game(key, title)) next_probe = millis() + 30000;
                alive = millis();
                continue;
            }
        }
        if (!game_loaded) continue;
        if (read_snapshot()) {
            alive = millis();
            frame();
            rc_client_user_game_summary_t summary;
            rc_client_get_user_game_summary(rc, &summary);
            unlocked = summary.num_unlocked_achievements;
        } else if (millis() - alive > STALE_MS) {
            rc_client_idle(rc);                     // paused, switched off or back in the menu: keep the session alive
            if (millis() - alive > 60000) {
                unload_game();
                game_key = "";
            }
        }
    }
}

// ---------------------------------------------------------------- public

void ra_begin() {
    state_lock = xSemaphoreCreateMutex();
    link_lock = xSemaphoreCreateMutex();
    slot = (uint16_t *)ps_calloc(RA_SIZE / 2, sizeof *slot);
    if (!slot) {
        status = "disabled: this board has no PSRAM";
        return logf("ra: %s", status.c_str());
    }
    link_begin();
    rc = rc_client_create(read_memory, server_call);
    rc_client_set_hardcore_enabled(rc, 0);          // softcore only, see the note at the top
    rc_client_set_event_handler(rc, on_event);
    rc_client_set_get_time_millisecs_function(rc, [](const rc_client_t *) -> rc_clock_t { return millis(); });
    rc_client_enable_logging(rc, RC_CLIENT_LOG_LEVEL_WARN,
                             [](const char *message, const rc_client_t *) { logf("ra: %s", message); });
    // Core 1: an exchange runs with this core's interrupts off, and Wi-Fi lives on core 0.
    xTaskCreatePinnedToCore(ra_task, "ra", 32768, nullptr, 1, nullptr, 1);
}

void ra_login(const String &user, const String &password) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    want_user = user;
    want_password = password;
    want_login = true;
    login_state = 1;
    xSemaphoreGive(state_lock);
}

void ra_logout() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    want_logout = true;
    xSemaphoreGive(state_lock);
}

void ra_set_hash(const String &md5) {
    String hash = md5;
    hash.toLowerCase();
    if (hash.length() != 32) return;
    for (char c : hash)
        if (!isxdigit((unsigned char)c)) return;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    want_hash = hash;
    xSemaphoreGive(state_lock);
}

String ra_json() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    String s = String("{\"status\":") + json(status) + ",\"user\":" + json(shown_user) + ",\"login\":" + String(login_state) +
               ",\"game\":" + json(game_title) + ",\"key\":" + json(game_key) + ",\"need_hash\":" + json((bool)need_hash) +
               ",\"loaded\":" + json((bool)game_loaded) + ",\"unlocked\":" + String(unlocked) + ",\"total\":" + String(total) +
               ",\"last_unlock\":" + json(last_unlock) + ",\"words\":" + String(wanted) + ",\"frame_ms\":" + String(frame_ms) +
               ",\"frames\":" + String(frames) + ",\"aborted\":" + String(aborted_frames) + ",\"link_words\":" +
               String(link_words) + ",\"link_repeats\":" + String(link_repeats) + ",\"link_mismatches\":" +
               String(link_mismatches) + "}";
    xSemaphoreGive(state_lock);
    return s;
}

String ra_peek(uint32_t address, int len) {
    uint8_t bytes[64];
    len = constrain(len, 2, (int)sizeof bytes) & ~1;
    if (!link_lock || (address & 1)) return "";
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_read(address, bytes, len);
    xSemaphoreGive(link_lock);
    String s;
    char hex[4];
    for (int i = 0; ok && i < len; i++) {
        snprintf(hex, sizeof hex, "%02X", bytes[i]);
        s += hex;
    }
    return s;
}
