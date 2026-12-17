// GBA Link: an ESP32-S3 on the Game Boy Advance link port, talking to the link agent that the EZ-Flash kernel
// (99retro/omega-de-kernel) adds to every game it starts with "BOOT WITH ADDON".
//
//   - Wi-Fi: joins the saved network; with none (or out of reach) it opens the access point "GBA-Link", where
//     http://192.168.4.1/ takes the network.
//   - http://gbalink.local/: the page (web/index.html): the game, its achievements, the library, the saves, Discord,
//     Google Drive, MQTT, updates.
//   - RetroAchievements (ra.cpp), copies of the save (saves.cpp) to the Link's flash and to Google Drive (drive.cpp),
//     the game on Discord (discord.cpp), Home Assistant over MQTT (mqtt.cpp), time played (played.cpp), its own
//     firmware from GitHub's releases (fwupdate.cpp) or over the network (ArduinoOTA).
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <stdarg.h>

#include "discord.h"
#include "drive.h"
#include "fwupdate.h"
#include "json.h"
#include "library.h"
#include "link.h"
#include "mqtt.h"
#include "played.h"
#include "ra.h"
#include "saves.h"
#include "ui.h"

extern const char *const LINK_VERSION = FW_VERSION;

static WebServer web(80);
static bool provisioning;
static String log_text, lang = "en", tz = "<-03>3";
static SemaphoreHandle_t log_lock;

void logf(const char *fmt, ...) {
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    Serial.println(line);
    if (!log_lock) return;
    char stamp[16];
    time_t now = time(nullptr);
    struct tm t;
    if (now > 1700000000 && localtime_r(&now, &t)) strftime(stamp, sizeof stamp, "%H:%M:%S ", &t);
    else snprintf(stamp, sizeof stamp, "%lus ", (unsigned long)(millis() / 1000));
    xSemaphoreTake(log_lock, portMAX_DELAY);
    log_text += String(stamp) + line + "\n";
    if (log_text.length() > 8000) log_text.remove(0, log_text.indexOf('\n', log_text.length() - 6000) + 1);
    xSemaphoreGive(log_lock);
}

// The texts the Link writes itself (Discord's line), in the page's language.
const char *link_text(const char *en, const char *pt) { return lang == "pt" ? pt : en; }

void link_restart(const char *why) {
    logf("%s: restarting", why);
    delay(500);
    ESP.restart();
}

// ---------------------------------------------------------------- what the GBA is doing

LinkNow link_now() {
    LinkNow n;
    RaState ra = ra_state();
    String key = ra.game.length() ? ra_present_key() : String();
    n.where = ra.game.length() ? "game" : "off";
    Played p;
    if (key.length()) p = played_get(key);
    n.md5 = key;
    n.game = ra.game;
    n.since = p.last, n.secs = p.secs;
    n.user = ra.user, n.icon = ra.icon, n.presence = ra.presence;
    n.game_id = ra.game_id, n.unlocked = ra.unlocked, n.total = ra.total, n.points = ra.points, n.unlocks = ra.unlocks;
    if (ra.unlocks) n.unlock_title = ra.unlock_title, n.unlock_badge = ra.unlock_badge, n.unlock_points = ra.unlock_points, n.unlock_at = ra.unlock_at;
    return n;
}

// ---------------------------------------------------------------- the page's API

static void send_json(const String &body) { web.send(200, "application/json", body); }
static void ok() { send_json("{\"ok\":true}"); }

static String wifi_json() {
    return String("{\"setup\":") + json((bool)provisioning) + ",\"ssid\":" + json(WiFi.SSID()) + ",\"ip\":" + json(WiFi.localIP().toString()) +
           ",\"rssi\":" + String((int)WiFi.RSSI()) + ",\"mac\":" + json(WiFi.macAddress()) + "}";
}

// Off unless set on the page: then every route asks for it (HTTP Basic, user "gba"), and so do
// updates over Wi-Fi.
static String web_password;

static void api_status() {
    time_t now = time(nullptr);
    send_json(String("{\"version\":") + json(FW_VERSION) + ",\"uptime\":" + String(millis() / 1000) + ",\"time\":" + String(now > 1700000000 ? (uint32_t)now : 0) +
              ",\"password\":" + json(web_password.length() > 0) + ",\"lang\":" + json(lang) + ",\"tz\":" + json(tz) + ",\"memory\":" + String(ESP.getFreeHeap() / 1024) + ",\"psram\":" + String(ESP.getFreePsram() / 1024) +
              ",\"flash\":{\"used\":" + String(LittleFS.usedBytes() / 1024) + ",\"total\":" + String(LittleFS.totalBytes() / 1024) + "}" +
              ",\"agent\":{\"gap_us\":" + String(link_gap_us) + "}" + ",\"wifi\":" + wifi_json() + ",\"ra\":" + ra_json() + ",\"mqtt\":" + json(mqtt_status()) +
              ",\"discord\":" + discord_json() + ",\"update\":" + update_json() + "}");
}

static void api_log() {
    xSemaphoreTake(log_lock, portMAX_DELAY);
    String log = log_text;
    xSemaphoreGive(log_lock);
    web.send(200, "text/plain; charset=utf-8", log);
}

static void api_wifi() {
    String ssid = web.arg("ssid"), password = web.arg("password");
    if (!ssid.length()) return web.send(400, "text/plain", "ssid");
    ok();
    delay(300);
    logf("wifi: network \"%s\" saved", ssid.c_str());
    WiFi.persistent(true);
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(ssid.c_str(), password.c_str());
    delay(1500);
    link_restart("wifi");
}

static void api_wifi_scan() {
    int n = WiFi.scanNetworks();
    String s = "[";
    for (int i = 0; i < n; i++) s += String(i ? "," : "") + "{\"ssid\":" + json(WiFi.SSID(i)) + ",\"rssi\":" + String(WiFi.RSSI(i)) + ",\"open\":" + json(WiFi.encryptionType(i) == WIFI_AUTH_OPEN) + "}";
    WiFi.scanDelete();
    send_json(s + "]");
}

// POST /api/library: one game per line, "key<TAB>md5<TAB>save type<TAB>file name" (the page's card scan), or the
// fields key, md5, save, name for one.
static void api_library_post() {
    int added = 0, refused = 0;
    auto one = [&](const String &key, const String &md5, const String &save, const String &name) {
        (library_set(LibraryGame{key, md5, save, name}) ? added : refused)++;
    };
    if (web.hasArg("lines")) {
        String all = web.arg("lines");
        for (int at = 0; at < (int)all.length();) {
            int end = all.indexOf('\n', at);
            if (end < 0) end = all.length();
            String line = all.substring(at, end);
            at = end + 1;
            int a = line.indexOf('\t'), b = line.indexOf('\t', a + 1), c = line.indexOf('\t', b + 1);
            if (a > 0 && b > a && c > b) one(line.substring(0, a), line.substring(a + 1, b), line.substring(b + 1, c), line.substring(c + 1));
        }
    } else {
        one(web.arg("key"), web.arg("md5"), web.arg("save"), web.arg("name"));
    }
    if (added) ra_library_changed();
    send_json(String("{\"added\":") + added + ",\"refused\":" + refused + "}");
}

static void send_file(const std::vector<uint8_t> &data, const String &name) {
    String safe = name;
    safe.replace("\"", "'");
    web.sendHeader("Content-Disposition", "attachment; filename=\"" + safe + "\"");
    web.setContentLength(data.size());
    web.send(200, "application/octet-stream", "");
    web.sendContent((const char *)data.data(), data.size());
}

static void api_saves_file() {
    std::vector<uint8_t> data;
    String name;
    if (!saves_read(web.arg("path"), web.arg("fmt") == "emu", data, name)) return web.send(404, "text/plain", "no such copy");
    send_file(data, name);
}

static void api_drive() {
    String what = web.arg("do");
    if (what == "connect") drive_connect();
    else if (what == "disconnect") drive_disconnect();
    else if (what == "sync") drive_sync();
    else if (what == "fetch") drive_fetch(web.arg("id"));
    send_json(drive_json());
}

static void api_drive_file() {
    std::vector<uint8_t> data;
    String name;
    if (!drive_fetched(data, name)) return web.send(404, "text/plain", "nothing fetched");
    send_file(data, name);
}

static void api_now() {
    LinkNow n = link_now();
    send_json(String("{\"where\":\"") + n.where + "\",\"game\":" + json(n.game) + ",\"key\":" + json(n.md5) + ",\"since\":" + String(n.since) + ",\"secs\":" +
              String(n.secs) + ",\"ra\":{\"user\":" + json(n.user) + ",\"id\":" + String(n.game_id) + ",\"icon\":" + json(n.icon) + ",\"presence\":" +
              json(n.presence) + ",\"unlocked\":" + String(n.unlocked) + ",\"total\":" + String(n.total) + ",\"points\":" + String(n.points) + "}}");
}

static void api_mqtt() {
    if (web.method() == HTTP_POST) mqtt_configure(web.arg("host"), web.arg("port").toInt(), web.arg("user"), web.arg("password"));
    Preferences prefs;
    prefs.begin("mqtt", true);
    String user = prefs.getString("user", "");
    uint16_t port = prefs.getUShort("port", 1883);
    prefs.end();
    send_json(String("{\"host\":") + json(mqtt_host()) + ",\"port\":" + port + ",\"user\":" + json(user) + ",\"status\":" + json(mqtt_status()) + "}");
}

static void api_settings() {
    Preferences prefs;
    prefs.begin("link");
    if (web.hasArg("lang") && (web.arg("lang") == "pt" || web.arg("lang") == "en")) prefs.putString("lang", lang = web.arg("lang"));
    if (web.hasArg("tz") && web.arg("tz").length() < 40) {
        prefs.putString("tz", tz = web.arg("tz"));
        setenv("TZ", tz.c_str(), 1);
        tzset();
    }
    if (web.hasArg("password")) {
        prefs.putString("pass", web_password = web.arg("password"));
        prefs.end();
        logf("security: password %s from %s, restarting", web_password.length() ? "set" : "removed", web.client().remoteIP().toString().c_str());
        ok();
        link_restart("the password changed");  // so that updates over Wi-Fi ask for it too
        return;
    }
    if (web.hasArg("gap")) link_gap_us = constrain(web.arg("gap").toInt(), 40, 2000), prefs.putUInt("gap", link_gap_us);
    prefs.end();
    ok();
}

static void routes() {
    web.addMiddleware([](WebServer &server, Middleware::Callback next) {
        if (web_password.length() && !server.authenticate("gba", web_password.c_str())) {
            server.requestAuthentication(BASIC_AUTH, "GBA Link");
            return true;
        }
        return next();
    });
    web.on("/", [] {
        web.sendHeader("Content-Encoding", "gzip");
        web.sendHeader("Cache-Control", "no-cache");
        web.sendHeader("ETag", UI_ETAG);
        if (web.header("If-None-Match") == UI_ETAG) return web.send(304);
        web.send_P(200, "text/html; charset=utf-8", (const char *)UI, UI_SIZE);
    });
    for (const UiLang &l : UI_LANGS) {
        web.on(l.path, [&l] {
            web.sendHeader("Content-Encoding", "gzip");
            web.sendHeader("Cache-Control", "no-cache");
            web.send_P(200, "application/json", (const char *)l.data, l.size);
        });
    }
    web.on("/api/status", api_status);
    web.on("/api/log", api_log);
    web.on("/api/now", api_now);
    web.on("/api/wifi", HTTP_POST, api_wifi);
    web.on("/api/wifi/scan", api_wifi_scan);
    web.on("/api/settings", HTTP_POST, api_settings);
    web.on("/api/restart", HTTP_POST, [] {
        ok();
        link_restart("asked on the page");
    });
    web.on("/api/ra/login", HTTP_POST, [] {
        ra_login(web.arg("user"), web.arg("password"));
        ok();
    });
    web.on("/api/ra/logout", HTTP_POST, [] {
        ra_logout();
        ok();
    });
    web.on("/api/ra/hash", HTTP_POST, [] {
        ra_set_hash(web.arg("md5"));
        if (web.hasArg("save") || web.hasArg("name")) {
            String key = ra_present_key();
            if (key.length()) library_set(LibraryGame{key, web.arg("md5"), web.arg("save"), web.arg("name")});
        }
        ok();
    });
    web.on("/api/achievements", [] { send_json(ra_achievements()); });
    web.on("/api/played", [] { send_json(played_json()); });
    web.on("/api/fav", HTTP_POST, [] { send_json(String("{\"ok\":") + json(played_fav(web.arg("key"), web.arg("on") == "1")) + "}"); });
    web.on("/api/library", HTTP_GET, [] { send_json(library_json()); });
    web.on("/api/library", HTTP_POST, api_library_post);
    web.on("/api/library/remove", HTTP_POST, [] {
        bool gone = library_remove(web.arg("key"));
        if (gone) ra_library_changed();
        send_json(String("{\"ok\":") + json(gone) + "}");
    });
    web.on("/api/saves", HTTP_GET, [] { send_json(saves_json()); });
    web.on("/api/saves/now", HTTP_POST, [] {
        saves_now();
        ok();
    });
    web.on("/api/saves/file", HTTP_GET, api_saves_file);
    web.on("/api/saves/delete", HTTP_POST, [] { send_json(String("{\"ok\":") + json(saves_delete(web.arg("path"))) + "}"); });
    web.on("/api/drive", api_drive);
    web.on("/api/drive/file", HTTP_GET, api_drive_file);
    web.on("/api/discord", [] {
        String what = web.arg("do");
        if (what == "connect") discord_connect();
        else if (what == "disconnect") discord_disconnect();
        send_json(discord_json());
    });
    web.on("/api/mqtt", api_mqtt);
    web.on("/api/peek", [] {
        String hex = ra_peek(strtoul(web.arg("address").c_str(), nullptr, 16), web.arg("len").toInt());
        send_json(String("{\"ok\":") + json(hex.length() > 0) + ",\"hex\":" + json(hex) + "}");
    });
    web.on("/api/diag/write", HTTP_POST, [] {
        send_json(String("{\"trace\":") + json(gba_write_trace(strtoul(web.arg("address").c_str(), nullptr, 16), strtoul(web.arg("byte").c_str(), nullptr, 16))) + "}");
    });
    web.on("/api/cheats", [] {
        String key = web.hasArg("key") ? web.arg("key") : ra_present_key();
        if (web.method() == HTTP_POST) return send_json(cheats_set(key, web.arg("text")));
        send_json(String("{\"key\":") + json(key) + ",\"text\":" + json(cheats_get(key)) + "}");
    });
    web.on("/api/diag/flash", HTTP_POST, [] {
        gba_flash(web.arg("badge"));
        send_json(String("{\"ok\":") + json(gba_agent() >= 4) + "}");
    });
    web.on("/api/gba/reset", HTTP_POST, [] {
        if (gba_agent() < 3) return web.send(409, "application/json", "{\"ok\":false,\"why\":\"agent\"}");
        send_json(String("{\"ok\":") + json(gba_reset(web.arg("to") == "menu")) + "}");
    });
    // A copy of a save back into the cartridge's save RAM (v3 agents), then back to the EZ-Flash menu: the kernel
    // copies that RAM into the card's SAVER file when it starts. Body (text/plain): the .sav file in hex.
    web.on("/api/saves/restore", HTTP_POST, [] {
        if (gba_agent() < 4) return web.send(409, "application/json", "{\"ok\":false,\"why\":\"agent\"}");
        String hex = web.arg("plain");
        std::vector<uint8_t> data(hex.length() / 2);
        for (size_t i = 0; i < data.size(); i++) data[i] = strtoul(hex.substring(i * 2, i * 2 + 2).c_str(), nullptr, 16);
        if (data.empty() || data.size() > 0x10000) return web.send(400, "application/json", "{\"ok\":false,\"why\":\"size\"}");
        bool ok = gba_write(0x0E000000, data.data(), data.size());
        logf("saves: %u bytes written to the save RAM%s", (unsigned)data.size(), ok ? "" : " - FAILED");
        if (ok && web.arg("menu") == "1") ok = gba_reset(true);
        send_json(String("{\"ok\":") + json(ok) + "}");
    });
    update_web(web);
    web.onNotFound([] {
        if (provisioning) {  // a phone checking for a captive portal: send it to the page
            web.sendHeader("Location", "http://192.168.4.1/");
            return web.send(302, "text/plain", "");
        }
        web.send(404, "text/plain", "not found");
    });
}

// ---------------------------------------------------------------- tasks

// The calls that need TLS and may take seconds: Discord and the updates (Drive and RetroAchievements have their own).
static void net_task(void *) {
    for (;; delay(250)) {
        discord_turn();
        update_turn();
    }
}

void setup() {
    Serial.begin(115200);
    log_lock = xSemaphoreCreateMutex();
    logf("GBA Link %s starting", FW_VERSION);
    if (!LittleFS.begin(true)) logf("flash: no file system");

    Preferences prefs;
    prefs.begin("link", true);
    lang = prefs.getString("lang", "en");
    tz = prefs.getString("tz", "<-03>3");
    web_password = prefs.getString("pass", "");
    link_gap_us = prefs.getUInt("gap", link_gap_us);
    prefs.end();

    WiFi.persistent(true);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setHostname("gbalink");
    WiFi.begin();
    if (WiFi.waitForConnectResult(15000) == WL_CONNECTED) {
        logf("wifi: %s, http://%s/", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    } else {
        provisioning = true;
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP("GBA-Link");
        WiFi.begin();
        logf("wifi: no network, join \"GBA-Link\" and open http://192.168.4.1/");
    }
    configTzTime(tz.c_str(), "pool.ntp.org", "time.google.com");
    MDNS.begin("gbalink");
    MDNS.addService("http", "tcp", 80);
    ArduinoOTA.setHostname("gbalink");
    if (web_password.length()) ArduinoOTA.setPassword(web_password.c_str());
    ArduinoOTA.begin();

    routes();
    const char *headers[] = {"If-None-Match"};
    web.collectHeaders(headers, 1);
    web.begin();
    library_begin();
    played_begin();
    ra_begin();
    saves_begin();
    drive_begin();
    discord_begin();
    update_begin();
    String id = WiFi.macAddress();
    id.replace(":", "");
    id.toLowerCase();
    mqtt_begin(id.substring(6));
    xTaskCreatePinnedToCore(net_task, "net", 16384, nullptr, 1, nullptr, 0);
}

// The board's RGB LED (as on SC64 Link): gold blinking after an unlock, blue blinking while the
// Wi-Fi setup network is up, green with a game the agent answers in, dim white otherwise.
#ifndef LED_PIN
#define LED_PIN 48  // ESP32-S3 DevKitC-1 (38 on some clones)
#endif
static uint32_t led_unlocks = UINT32_MAX, led_gold_until;
static bool led_game;
static void led_tick() {
    static uint32_t next, shown = UINT32_MAX;
    if ((int32_t)(millis() - next) < 0) return;
    next = millis() + 100;
    bool blink = (millis() / 400) & 1;
    uint32_t colour = 0x060608;  // 0xRRGGBB
    if ((int32_t)(led_gold_until - millis()) > 0) colour = blink ? 0x302000 : 0x080500;
    else if (provisioning) colour = blink ? 0x000018 : 0;
    else if (led_game) colour = 0x001000;
    if (colour == shown) return;
    shown = colour;
    rgbLedWrite(LED_PIN, colour >> 16, (colour >> 8) & 0xFF, colour & 0xFF);
}

void loop() {
    web.handleClient();
    ArduinoOTA.handle();
    if (provisioning && WiFi.status() == WL_CONNECTED) {  // the saved network came back
        provisioning = false;
        WiFi.softAPdisconnect(true);
        logf("wifi: %s, http://%s/", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    }
    static uint32_t tick;
    if (millis() - tick > 2000) {
        tick = millis();
        RaState ra = ra_state();
        played_tick(ra.game.length() > 0);
        led_game = ra_present_key().length() > 0;
        if (led_unlocks != UINT32_MAX && ra.unlocks != led_unlocks) led_gold_until = millis() + 8000;
        led_unlocks = ra.unlocks;
        mqtt_loop(link_state_json(FW_VERSION, ra_present_key().length() > 0, WiFi.localIP().toString(), provisioning ? String("null") : String((int)WiFi.RSSI()),
                                  ESP.getFreeHeap() / 1024, ra_present_key(), ra_state_json(ra)));
        if (mqtt_restart_requested()) link_restart("asked over MQTT");
        if (mqtt_save_requested()) saves_now();
    }
    led_tick();
    delay(2);
}
