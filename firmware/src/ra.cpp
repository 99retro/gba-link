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
#include "library.h"
#include "played.h"
#include "link.h"
#include "ra.h"
#include "notice_art.h"
#include "cheats_parse.h"
#include <LittleFS.h>
#include <PNGdec.h>
#include <new>
#include "rc_client.h"
#include "rc_consoles.h"

extern const char *const LINK_VERSION;
void logf(const char *fmt, ...);

// RetroAchievements' view of GBA memory: IWRAM, then EWRAM, then save RAM.
static String notice_line1, notice_line2, notice_badge_url;  // set with want_flash
static volatile bool want_flash;  // set in the unlock event, served from ra_task (the link is busy in there)
static const uint32_t RA_SIZE = 0x58000;
static const uint32_t MAX_WORDS = 1024;                 // 2 kB a frame: about two frames a second
static const uint16_t WANTED = 0xFFFF;
static const uint32_t PROBE_MS = 2000, STALE_MS = 5000;

static rc_client_t *rc;
static SemaphoreHandle_t state_lock, link_lock;
static String want_user, want_password;
static bool want_login, want_logout, want_reload;
static volatile int login_state;                        // 0 idle or done, 1 in progress, 2 failed

static uint16_t *slot;                                  // per RA word: 0 unwanted, WANTED, or snapshot index + 1
static uint32_t list[MAX_WORDS];                        // wanted RA words, ascending
static uint16_t snapshot[MAX_WORDS];
static uint32_t wanted;
static bool list_changed, have_snapshot, full, in_frame;
static jmp_buf frame_abort;

static RaState pub;                                     // what the rest of the Link sees (state_lock)
static String game_key, header_title, achievements = "[]";  // (state_lock)
static String present_key;                              // the game whose agent answered last (state_lock)
static bool game_loaded, need_hash, list_stale;
static uint32_t frames, aborted_frames, frame_ms;

static void set_status(const String &text) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool news = pub.status != text;
    pub.status = text;
    xSemaphoreGive(state_lock);
    if (news) logf("ra: %s", text.c_str());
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

static String badge(const rc_client_achievement_t *a, bool locked = false) {
    const char *url = locked && a->badge_locked_url ? a->badge_locked_url : a->badge_url;
    return url ? String(url) : String("https://media.retroachievements.org/Badge/") + a->badge_name + (locked ? "_lock.png" : ".png");
}

// The game's achievements for the page, made again after an unlock.
static void make_list() {
    String s;
    s.reserve(24576);
    s = "[";
    rc_client_achievement_list_t *list =
        rc_client_create_achievement_list(rc, RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS);
    for (uint32_t b = 0; list && b < list->num_buckets; b++) {
        for (uint32_t i = 0; i < list->buckets[b].num_achievements; i++) {
            const rc_client_achievement_t *a = list->buckets[b].achievements[i];
            if (s.length() > 1) s += ",";
            s += "{\"title\":" + json(a->title) + ",\"description\":" + json(a->description) + ",\"points\":" + String(a->points) +
                 ",\"unlocked\":" + json((bool)a->unlocked) + ",\"progress\":" + json(a->measured_progress) +
                 ",\"percent\":" + String((int)a->measured_percent) + ",\"badge\":" + json(badge(a, !a->unlocked)) + "}";
        }
    }
    if (list) rc_client_destroy_achievement_list(list);
    s += "]";
    xSemaphoreTake(state_lock, portMAX_DELAY);
    achievements = s;
    xSemaphoreGive(state_lock);
}

static void summary_to_pub() {
    rc_client_user_game_summary_t summary;
    rc_client_get_user_game_summary(rc, &summary);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    pub.unlocked = summary.num_unlocked_achievements;
    pub.total = summary.num_promoted_achievements;
    pub.points = summary.points_unlocked;
    uint32_t unlocked = pub.unlocked, total = pub.total;
    String key = game_key;
    xSemaphoreGive(state_lock);
    played_ra(key, unlocked, total);
}

static void on_event(const rc_client_event_t *event, rc_client_t *) {
    switch (event->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
            const rc_client_achievement_t *a = event->achievement;
            time_t now = time(nullptr);
            xSemaphoreTake(state_lock, portMAX_DELAY);
            pub.unlock_title = a->title;
            pub.unlock_description = a->description;
            pub.unlock_points = a->points;
            pub.unlock_badge = badge(a);
            pub.unlock_at = now > 1700000000 ? (uint32_t)now : 0;
            pub.unlocks++;
            xSemaphoreGive(state_lock);
            logf("ra: UNLOCKED %s: %s (%u)", a->title, a->description, (unsigned)a->points);
            list_stale = true;
            notice_line1 = a->title;
            notice_line2 = String("+") + a->points + " " + a->description;
            notice_badge_url = badge(a);
            want_flash = true;
            break;
        }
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

// What is running, from its cartridge header: "CODEvvcc" (game code, version, header checksum) and its title.
static bool probe(String &key, String &title) {
    uint8_t header[32];
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_read(0x080000A0, header, sizeof header);
    xSemaphoreGive(link_lock);
    if (!ok) return false;
    char text[16];
    title = "";
    for (int i = 0; i < 12 && header[i] >= 0x20 && header[i] < 0x7F; i++) title += (char)header[i];
    title.trim();
    key = "";
    for (int i = 12; i < 16; i++) key += (char)(isalnum(header[i]) ? header[i] : '_');
    snprintf(text, sizeof text, "%02X%02X", header[0x1C], header[0x1D]);
    key += text;
    return true;
}

static void unload_game() {
    if (game_loaded) logf("ra: %s closed", pub.game.c_str());
    rc_client_unload_game(rc);
    game_loaded = false;
    memset(slot, 0, RA_SIZE / 2 * sizeof *slot);
    wanted = 0;
    full = have_snapshot = list_changed = false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    pub.tracking = false;
    pub.unlocked = pub.total = pub.points = pub.game_id = 0;
    pub.presence = pub.icon = "";
    achievements = "[]";
    xSemaphoreGive(state_lock);
}

// A game appeared (or the one there got its MD5): the Link's own bookkeeping, then RetroAchievements.
static void game_seen(const String &key, const String &title) {
    unload_game();
    LibraryGame known;
    bool have = library_get(key, known);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    game_key = key;
    header_title = title;
    pub.game = have && known.name.length() ? known.name : title;
    int dot = pub.game.lastIndexOf('.');
    if (dot > 0 && pub.game.length() - dot <= 4) pub.game = pub.game.substring(0, dot);
    xSemaphoreGive(state_lock);
    played_start(key);
    need_hash = !have || known.md5.length() != 32;
}

static bool load_ra() {
    String md5 = library_md5(game_key);
    if (md5.length() != 32) {
        need_hash = true;
        set_status("this game needs the MD5 of its ROM: open the page, Library");
        return false;
    }
    int result = RC_NO_RESPONSE;
    rc_client_begin_load_game(rc, md5.c_str(), on_done, &result);
    if (result == RC_NO_GAME_LOADED) {  // not a ROM the site knows
        need_hash = true;
        set_status("RetroAchievements does not know this ROM (MD5 " + md5 + ")");
        return false;
    }
    if (result != RC_OK) {
        set_status("could not load the game from RetroAchievements, trying again");
        return false;
    }
    const rc_client_game_t *info = rc_client_get_game_info(rc);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    pub.game = info->title;
    pub.game_id = info->id;
    pub.icon = info->badge_url ? String(info->badge_url)
               : info->badge_name && info->badge_name[0] ? String("https://media.retroachievements.org/Images/") + info->badge_name + ".png"
                                                         : String();
    pub.tracking = true;
    xSemaphoreGive(state_lock);
    game_loaded = true;
    need_hash = false;
    frames = aborted_frames = 0;
    summary_to_pub();
    make_list();
    set_status("playing " + pub.game);
    logf("ra: %u of %u achievements unlocked, watching %u words", (unsigned)pub.unlocked, (unsigned)pub.total, (unsigned)wanted);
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
    pub.user = info->display_name;
    pub.score = info->score + info->score_casual;
    xSemaphoreGive(state_lock);
    logf("ra: logged in as %s", info->display_name);
}

static void frame() {
    in_frame = true;
    if (setjmp(frame_abort) == 0) {
        rc_client_do_frame(rc);
        frames++;
    } else {
        aborted_frames++;  // something was missing: nothing was tested
    }
    in_frame = false;
}

static void presence() {  // the game's line of what goes on, every few seconds
    static uint32_t next;
    if ((int32_t)(millis() - next) < 0) return;
    next = millis() + 5000;
    char line[128] = "";
    if (rc_client_has_rich_presence(rc)) rc_client_get_rich_presence_message(rc, line, sizeof line);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    pub.presence = line;
    xSemaphoreGive(state_lock);
}

// ---------------------------------------------------------------- task


static std::string latin1(const String &s) {  // the font is Latin-1; anything else becomes '?'
    std::string out;
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = s[i];
        if (c < 0x80) out += (char)c;
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.length()) {
            uint32_t u = (c & 0x1F) << 6 | (s[i + 1] & 0x3F);
            out += u < 0x100 ? (char)u : '?';
            i++;
        } else {
            out += '?';
            while (i + 1 < s.length() && (s[i + 1] & 0xC0) == 0x80) i++;
        }
    }
    return out;
}

// Pieces of 256 bytes, the link held for each: RetroAchievements reads in between.
static bool notice_io(uint32_t address, uint8_t *data, int len, bool write) {
    for (int at = 0; at < len; at += 256) {
        bool ok = false;
        for (int tries = 0; !ok && tries < 3; tries++) {  // a game busy for a moment: once more
            xSemaphoreTake(link_lock, portMAX_DELAY);
            ok = link_hello() && (write ? link_write(address + at, data + at, min(256, len - at))
                                        : link_read(address + at, data + at, min(256, len - at)));
            xSemaphoreGive(link_lock);
        }
        if (!ok) return false;
    }
    return true;
}

// Keeps the link busy for ms: the agent draws the box again at each word (agent v6/v7, late in the
// VBlank), a word every ~0.5 ms. Castlevania leaves only the last few lines of the VBlank after its
// own sprite updates, so no gap at all: a yield every 10 ms (1.8 ms without a word) beat against the
// frame and the box blinked in pairs. This core's other tasks (web, saves) wait the few seconds;
// Wi-Fi is on the other core. flag: written with the link already held, the pings straight after.
static bool notice_ping(uint32_t ms, const uint8_t *flag = nullptr) {
    UBaseType_t was = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 2);
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && (!flag || link_write(NOTICE_FLAG, flag, 4));
    uint32_t worst = 0, over = 0, n = 0, last = micros();
    for (uint32_t t0 = millis(); ok && millis() - t0 < ms;) {
        link_ping();
        uint32_t now = micros(), gap = now - last;
        last = now, n++;
        if (gap > worst) worst = gap;
        if (gap > 2000) over++;
    }
    xSemaphoreGive(link_lock);
    vTaskPrioritySet(nullptr, was);
    if (ms > 1000) logf("gba: %u pings, worst gap %u us, %u over 2 ms", n, worst, over);
    return ok;
}

// The box at the top of the GBA's screen (agent v6), staged at the end of EWRAM. Only if the game
// leaves that zeroed; after, the game's own tiles, palette and OAM go back through the stage and the
// stage is zeroed again.
// The badge (a PNG from RetroAchievements, 64x64) as 16x16 RGBA for notice_art_badge: averaged in
// 4x4 blocks (any size divisible by 16), see-through blended over the box's colour.
static uint32_t badge_sum[256][3];
static int badge_w;
static PNG *badge_png;
static bool badge_rgba(const String &url, uint8_t out[16 * 16 * 4]) {
    Body body = {};
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 15000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &body;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    bool ok = esp_http_client_perform(http) == ESP_OK && esp_http_client_get_status_code(http) == 200 && body.length;
    esp_http_client_cleanup(http);
    if (ok && !badge_png) {  // some 48 KB, kept in PSRAM
        void *room = heap_caps_malloc(sizeof(PNG), MALLOC_CAP_SPIRAM);
        if (room) badge_png = new (room) PNG;
    }
    ok = ok && badge_png;
    memset(badge_sum, 0, sizeof badge_sum);
    if (ok && badge_png->openRAM((uint8_t *)body.data, body.length, [](PNGDRAW *draw) -> int {
            static uint16_t line[256];
            if (draw->iWidth > 256) return 0;
            badge_png->getLineAsRGB565(draw, line, PNG_RGB565_LITTLE_ENDIAN, 0x003A151E);  // the box (00BBGGRR)
            int row = draw->y * 16 / badge_w;
            for (int x = 0; x < draw->iWidth; x++) {
                uint16_t c = line[x];
                uint32_t *s = badge_sum[row * 16 + x * 16 / draw->iWidth];
                s[0] += (c >> 11) << 3, s[1] += (c >> 5 & 63) << 2, s[2] += (c & 31) << 3;
            }
            return 1;
        }) == PNG_SUCCESS) {
        badge_w = badge_png->getHeight();
        int w = badge_png->getWidth(), h = badge_w;
        ok = w >= 16 && h >= 16 && w <= 256 && badge_png->decode(nullptr, 0) == PNG_SUCCESS;
        badge_png->close();
        uint32_t n = (uint32_t)(w / 16) * (h / 16);  // pixels per block (the rest of a size not divisible by 16 is a little brighter)
        for (int i = 0; ok && i < 256; i++) {
            for (int k = 0; k < 3; k++) out[i * 4 + k] = badge_sum[i][k] / n;
            out[i * 4 + 3] = 255;
        }
    } else ok = false;
    free(body.data);
    return ok;
}

static bool notice_show(const String &l1, const String &l2, const uint8_t *badge) {
    static uint8_t stage[NOTICE_END - NOTICE_STAGE], old[1024], tiles[1024];
    uint8_t dispcnt[2], old_oam[32], old_pal[32];
    uint16_t pal[16], oam[16];
    if (!notice_io(NOTICE_STAGE, stage, sizeof stage, false)) return false;
    for (uint8_t b : stage)
        if (b) {
            logf("gba: the game uses the end of EWRAM, no box");
            return false;
        }
    if (!notice_io(0x04000000, dispcnt, 2, false) || !notice_io(0x040043E0, old_oam, 32, false) ||
        !notice_io(0x040047E0, old_pal, 32, false))
        return false;
    bool map_1d = dispcnt[0] & 0x40;
    // page 7 reads OBJ VRAM 0x06010000 on at 0x04008000
    uint32_t vram = 0x04008000u + (NOTICE_TILES - 0x06010000u);
    if (!notice_io(vram, old, 512, false) || !notice_io(vram + (map_1d ? 0x200 : 0x400), old + 512, 512, false))
        return false;
    memset(tiles, 0, sizeof tiles);
    if (badge) notice_art_badge(latin1(l1).c_str(), latin1(l2).c_str(), badge, tiles, pal);
    else notice_art(latin1(l1).c_str(), latin1(l2).c_str(), tiles, pal);
    notice_oam(map_1d, (const uint16_t *)old_oam, oam);
    for (int i = 0; i < 1024; i++) stage[notice_stage_at(map_1d, i)] = tiles[i];
    memcpy(stage + (NOTICE_PAL - NOTICE_STAGE), pal, 32);
    memcpy(stage + (NOTICE_OAM - NOTICE_STAGE), oam, 32);
    static const uint8_t magic[4] = {0x49, 0x54, 0x4F, 0x4E};
    bool ok = notice_io(NOTICE_STAGE, stage, NOTICE_FLAG - NOTICE_STAGE, true) && notice_ping(4000, magic);
    // Out in one step: the flag's first byte is one word on the link, so the agent stops at once and
    // the game's next OAM update takes the box away whole (moving the four sprites byte by byte
    // showed them torn for a frame). Then the game's tiles, palette and OAM go back through the
    // stage, the flag's byte last, for a moment; then all zero.
    static const uint8_t stop = 0;
    notice_io(NOTICE_FLAG, (uint8_t *)&stop, 1, true);
    // What the game put there since the box went: a block it rewrote stays as the game has it (put
    // back from 4 s before, Castlevania's streamed sprite tiles showed stale for frames: it blinked
    // on the way out); only a block still the box's gets the game's old one. Then two late VBlanks.
    vTaskDelay(pdMS_TO_TICKS(50));
    static uint8_t now[1024];
    uint8_t now_pal[32], now_oam[32];
    bool fresh = notice_io(vram, now, 512, false) && notice_io(vram + (map_1d ? 0x200 : 0x400), now + 512, 512, false) &&
                 notice_io(0x040047E0, now_pal, 32, false) && notice_io(0x040043E0, now_oam, 32, false);
    uint8_t *pal_at = stage + (NOTICE_PAL - NOTICE_STAGE), *oam_at = stage + (NOTICE_OAM - NOTICE_STAGE);
    memcpy(stage, fresh && memcmp(now, stage, 1024) ? now : old, 1024);
    memcpy(pal_at, fresh && memcmp(now_pal, pal_at, 32) ? now_pal : old_pal, 32);
    memcpy(oam_at, fresh && memcmp(now_oam, oam_at, 32) ? now_oam : old_oam, 32);
    bool back = notice_io(NOTICE_STAGE, stage, NOTICE_FLAG - NOTICE_STAGE, true) &&
                notice_io(NOTICE_FLAG, (uint8_t *)magic, 1, true);
    notice_ping(40);
    memset(stage, 0, sizeof stage);
    back = notice_io(NOTICE_FLAG, stage, 4, true) && notice_io(NOTICE_STAGE, stage, sizeof stage, true) && back;
    logf("gba: notice %s%s", ok ? "shown" : "failed", back ? "" : ", NOT all put back");
    return ok;
}

// An unlock on the GBA's own screen: the box (agent v6), or else three white flashes through the
// blend registers (v4 on).
static void flash_screen() {
    if (gba_agent() >= 6) {
        static uint8_t badge[16 * 16 * 4];
        bool have = notice_badge_url.length() && badge_rgba(notice_badge_url, badge);
        if (notice_badge_url.length() && !have) logf("gba: no badge from %s", notice_badge_url.c_str());
        if (notice_show(notice_line1, notice_line2, have ? badge : nullptr)) return;
    }
    if (gba_agent() < 4) return;
    static const uint8_t bright[2] = {0xBF, 0x00}, full[1] = {16}, none[1] = {0};
    uint8_t saved[2];
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_read(0x04000050, saved, 2);
    xSemaphoreGive(link_lock);
    for (int i = 0; ok && i < 3; i++) {
        xSemaphoreTake(link_lock, portMAX_DELAY);
        ok = link_poke(0x04000050, bright, 2) && link_poke(0x04000054, full, 1);
        xSemaphoreGive(link_lock);
        delay(120);
        xSemaphoreTake(link_lock, portMAX_DELAY);
        ok = link_poke(0x04000054, none, 1) && link_poke(0x04000050, saved, 2) && ok;
        xSemaphoreGive(link_lock);
        delay(120);
    }
}

// ---- Cheats (cheats_parse.h): per game key, in /cheats/<key>.txt, put back twice a second.
static std::vector<Cheat> cheats;
static String cheats_for;  // whose list is in cheats ("" none loaded)

static String cheats_path(const String &key) { return "/cheats/" + key + ".txt"; }

String cheats_get(const String &key) {
    File f = LittleFS.open(cheats_path(key), "r");
    String text = f ? f.readString() : "";
    return text;
}

String cheats_set(const String &key, const String &text) {
    if (key.isEmpty() || key.indexOf('/') >= 0 || key.indexOf('.') >= 0 || text.length() > 8192) return "{\"ok\":false}";
    std::vector<int> bad;
    auto list = cheats_parse(text.c_str(), &bad);
    LittleFS.mkdir("/cheats");
    if (text.length()) {
        File f = LittleFS.open(cheats_path(key), "w");
        if (!f) return "{\"ok\":false}";
        f.print(text);
    } else LittleFS.remove(cheats_path(key));
    xSemaphoreTake(state_lock, portMAX_DELAY);
    cheats_for = "";  // read again by the task
    xSemaphoreGive(state_lock);
    String out = String("{\"ok\":true,\"codes\":") + list.size() + ",\"bad\":[";
    for (size_t i = 0; i < bad.size(); i++) out += (i ? "," : "") + String(bad[i]);
    logf("cheats: %s, %u codes", key.c_str(), (unsigned)list.size());
    return out + "]}";
}

static void cheats_tick() {
    static uint32_t next;
    if ((int32_t)(millis() - next) < 0) return;
    next = millis() + 500;
    String key = ra_present_key();
    if (key.isEmpty() || gba_agent() < 4) return;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool stale = cheats_for != key;
    xSemaphoreGive(state_lock);
    if (stale) {
        cheats = cheats_parse(cheats_get(key).c_str());
        xSemaphoreTake(state_lock, portMAX_DELAY);
        cheats_for = key;
        xSemaphoreGive(state_lock);
        if (cheats.size()) logf("cheats: %u on for %s", (unsigned)cheats.size(), key.c_str());
    }
    if (cheats.empty()) return;
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello();
    for (const Cheat &c : cheats) {
        uint8_t v[2] = {(uint8_t)c.value, (uint8_t)(c.value >> 8)};
        ok = ok && link_poke(c.address, v, c.size);
    }
    xSemaphoreGive(link_lock);
}

static void ra_task(void *) {
    uint32_t next_probe = 0, next_login = 0, alive = 0, next_load = 0;
    for (;; delay(game_loaded ? 2 : 50)) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        bool login = want_login, logout = want_logout, reload = want_reload;
        String user = want_user, password = want_password;
        want_login = want_logout = want_reload = false;
        want_password = "";
        xSemaphoreGive(state_lock);
        if (want_flash) want_flash = false, flash_screen();
        cheats_tick();

        if (reload && game_key.length()) {  // the library changed: look at the game again
            String key = game_key, title = header_title;
            game_seen(key, title);
            next_load = 0;
        }
        if (logout) {
            unload_game();
            rc_client_logout(rc);
            Preferences prefs;
            prefs.begin("ra");
            prefs.remove("user");
            prefs.remove("token");
            xSemaphoreTake(state_lock, portMAX_DELAY);
            pub.user = "";
            xSemaphoreGive(state_lock);
            logf("ra: logged out");
            next_load = 0;
        }

        // The game, RetroAchievements or not.
        if ((int32_t)(millis() - next_probe) >= 0) {
            next_probe = millis() + (game_loaded ? PROBE_MS * 5 : PROBE_MS);
            String key, title;
            if (probe(key, title)) {
                alive = millis();
                xSemaphoreTake(state_lock, portMAX_DELAY);
                present_key = key;
                xSemaphoreGive(state_lock);
                if (key != game_key) game_seen(key, title), next_load = 0;
            } else if (millis() - alive > STALE_MS) {
                xSemaphoreTake(state_lock, portMAX_DELAY);
                present_key = "";
                xSemaphoreGive(state_lock);
                if (!game_loaded && !game_key.length()) set_status("waiting for a game with the link agent");
            }
        }
        if (game_key.length() && millis() - alive > 60000) {  // switched off or back in the menu for a minute
            unload_game();
            game_key = "";
            xSemaphoreTake(state_lock, portMAX_DELAY);
            pub.game = "";
            xSemaphoreGive(state_lock);
            set_status("waiting for a game with the link agent");
        }

        if (WiFi.status() != WL_CONNECTED) {
            if (!game_loaded) set_status("no network");
            continue;
        }
        if (login) {
            do_login(user, password, "");
            next_load = 0;
        } else if (!logged_in() && (int32_t)(millis() - next_login) >= 0) {
            next_login = millis() + 30000;
            Preferences prefs;
            prefs.begin("ra", true);
            if (prefs.isKey("token")) do_login(prefs.getString("user"), "", prefs.getString("token"));
        }
        if (!logged_in()) {
            if (game_loaded) unload_game();
            set_status("log in to RetroAchievements on the page");
            continue;
        }
        if (!game_loaded) {
            if (game_key.length() && (int32_t)(millis() - next_load) >= 0 && present_key.length()) {
                if (!load_ra()) next_load = millis() + (need_hash ? 3600000 : 30000);
            }
            continue;
        }
        if (read_snapshot()) {
            alive = millis();
            frame();
            presence();
            summary_to_pub();
            if (list_stale) list_stale = false, make_list();
        } else if (millis() - alive > STALE_MS) {
            rc_client_idle(rc);  // paused, switched off or back in the menu: keep the session alive
        }
    }
}

// ---------------------------------------------------------------- public

void ra_begin() {
    state_lock = xSemaphoreCreateMutex();
    link_lock = xSemaphoreCreateMutex();
    pub.status = "starting";
    slot = (uint16_t *)ps_calloc(RA_SIZE / 2, sizeof *slot);
    if (!slot) {
        pub.status = "disabled: this board has no PSRAM";
        return logf("ra: %s", pub.status.c_str());
    }
    link_begin();
    rc = rc_client_create(read_memory, server_call);
    rc_client_set_hardcore_enabled(rc, 0);  // softcore only, see the note at the top
    rc_client_set_event_handler(rc, on_event);
    rc_client_set_get_time_millisecs_function(rc, [](const rc_client_t *) -> rc_clock_t { return millis(); });
    rc_client_enable_logging(rc, RC_CLIENT_LOG_LEVEL_WARN, [](const char *message, const rc_client_t *) { logf("ra: %s", message); });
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
    xSemaphoreTake(state_lock, portMAX_DELAY);
    String key = game_key;
    xSemaphoreGive(state_lock);
    if (!key.length()) return;
    LibraryGame g{key, md5, "", ""};
    if (library_set(g)) ra_library_changed();
}

void ra_library_changed() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    want_reload = true;
    xSemaphoreGive(state_lock);
}

RaState ra_state() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    RaState copy = pub;
    xSemaphoreGive(state_lock);
    return copy;
}

String ra_present_key() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    String key = present_key;
    xSemaphoreGive(state_lock);
    return key;
}

String ra_achievements() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    String s = achievements;
    xSemaphoreGive(state_lock);
    return s;
}

String ra_json() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    String s = String("{\"status\":") + json(pub.status) + ",\"user\":" + json(pub.user) + ",\"login\":" + String(login_state) +
               ",\"score\":" + String(pub.score) + ",\"game\":" + json(pub.game) + ",\"header\":" + json(header_title) + ",\"key\":" + json(game_key) +
               ",\"present\":" + json(present_key.length() > 0) + ",\"need_hash\":" + json((bool)need_hash) + ",\"loaded\":" + json((bool)game_loaded) +
               ",\"id\":" + String(pub.game_id) + ",\"icon\":" + json(pub.icon) + ",\"presence\":" + json(pub.presence) +
               ",\"unlocked\":" + String(pub.unlocked) + ",\"total\":" + String(pub.total) + ",\"points\":" + String(pub.points) +
               ",\"unlock\":{\"title\":" + json(pub.unlock_title) + ",\"description\":" + json(pub.unlock_description) +
               ",\"points\":" + String(pub.unlock_points) + ",\"badge\":" + json(pub.unlock_badge) + ",\"at\":" + String(pub.unlock_at) +
               ",\"n\":" + String(pub.unlocks) + "},\"words\":" + String(wanted) + ",\"frame_ms\":" + String(frame_ms) +
               ",\"frames\":" + String(frames) + ",\"aborted\":" + String(aborted_frames) + ",\"link_words\":" + String(link_words) +
               ",\"link_repeats\":" + String(link_repeats) + ",\"link_mismatches\":" + String(link_mismatches) + ",\"agent\":" + String(link_version()) + "}";
    xSemaphoreGive(state_lock);
    return s;
}

bool gba_read(uint32_t address, uint8_t *out, int len) {
    if (!link_lock || (address & 1) || (len & 1)) return false;
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_read(address, out, len);
    xSemaphoreGive(link_lock);
    return ok;
}

String ra_peek(uint32_t address, int len) {
    uint8_t bytes[64];
    len = constrain(len, 2, (int)sizeof bytes) & ~1;
    if (!gba_read(address, bytes, len)) return "";
    String s;
    char hex[4];
    for (int i = 0; i < len; i++) {
        snprintf(hex, sizeof hex, "%02X", bytes[i]);
        s += hex;
    }
    return s;
}

int gba_agent() { return link_version(); }

bool gba_write(uint32_t address, const uint8_t *data, int len) {
    if (!link_lock) return false;
    for (int at = 0; at < len; at += 256) {  // the link held a piece at a time: RetroAchievements reads in between
        xSemaphoreTake(link_lock, portMAX_DELAY);
        if (link_hello()) link_write(address + at, data + at, min(256, len - at));
        xSemaphoreGive(link_lock);
        delay(2);
    }
    // A write the agent served late lands one answer behind, sometimes in a run already checked (seen with
    // Castlevania: bytes 0-15 zeroed by the run after them). So read it all back and put right byte by byte.
    for (int pass = 0; pass < 4; pass++) {
        int wrong = 0;
        for (int at = 0; at < len; at += 256) {
            int n = min(256, len - at);
            uint8_t back[256];
            xSemaphoreTake(link_lock, portMAX_DELAY);
            if (!link_hello() || !link_read(address + at, back, n)) wrong += n;
            else
                for (int i = 0; i < n; i++)
                    if (back[i] != data[at + i]) wrong++, link_write(address + at + i, data + at + i, 1);
            xSemaphoreGive(link_lock);
            delay(2);
        }
        logf("gba: write check %d, %d bytes put right", pass + 1, wrong);
        if (!wrong) return true;
    }
    return false;
}

void gba_flash(const String &badge) {
    notice_badge_url = badge.length() && !badge.startsWith("http") ? "https://media.retroachievements.org/Badge/" + badge + ".png" : badge;
    notice_line1 = "Conquista!";
    notice_line2 = "+10 GBA Link";
    want_flash = true;
}

String gba_write_trace(uint32_t address, uint8_t b) {
    xSemaphoreTake(link_lock, portMAX_DELAY);
    String out = link_write_trace(address, b);
    xSemaphoreGive(link_lock);
    return out;
}

bool gba_reset(bool to_menu) {
    if (!link_lock) return false;
    xSemaphoreTake(link_lock, portMAX_DELAY);
    bool ok = link_hello() && link_version() >= 3 && link_reset(to_menu);
    xSemaphoreGive(link_lock);
    if (ok) logf("gba: %s", to_menu ? "back to the EZ-Flash menu" : "game restarted");
    return ok;
}
