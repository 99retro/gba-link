// GBA Link: an ESP32-S3 on the Game Boy Advance link port, talking to the link
// agent that the EZ-Flash kernel adds to every game.
//
//   - Wi-Fi: joins the saved network; with none (or out of reach) it opens the
//     access point "GBA-Link", where http://192.168.4.1/ takes the network.
//   - http://gbalink.local/ shows the state and takes the RetroAchievements login.
//   - ArduinoOTA updates it over the network.
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <stdarg.h>

#include "json.h"
#include "ra.h"
#include "ui.h"

extern const char *const LINK_VERSION = FW_VERSION;

static WebServer web(80);
static bool provisioning;
static String log_text;
static SemaphoreHandle_t log_lock;

void logf(const char *fmt, ...) {
    char line[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    Serial.println(line);
    if (!log_lock) return;
    xSemaphoreTake(log_lock, portMAX_DELAY);
    log_text += String(millis() / 1000) + "s " + line + "\n";
    if (log_text.length() > 6000) log_text.remove(0, log_text.indexOf('\n', log_text.length() - 4000) + 1);
    xSemaphoreGive(log_lock);
}

static void send_json(const String &body) { web.send(200, "application/json", body); }

static void api_status() {
    xSemaphoreTake(log_lock, portMAX_DELAY);
    String log = log_text;
    xSemaphoreGive(log_lock);
    send_json(String("{\"version\":") + json(FW_VERSION) + ",\"wifi\":{\"setup\":" + json((bool)provisioning) + ",\"ssid\":" +
              json(WiFi.SSID()) + ",\"ip\":" + json(WiFi.localIP().toString()) + ",\"rssi\":" + String((int)WiFi.RSSI()) +
              "},\"ra\":" + ra_json() + ",\"log\":" + json(log) + "}");
}

static void api_wifi() {
    String ssid = web.arg("ssid"), password = web.arg("password");
    if (!ssid.length()) return web.send(400, "text/plain", "ssid");
    send_json("{\"ok\":true}");
    delay(300);
    logf("wifi: network \"%s\" saved, restarting", ssid.c_str());
    WiFi.persistent(true);
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(ssid.c_str(), password.c_str());
    delay(1500);
    ESP.restart();
}

void setup() {
    Serial.begin(115200);
    log_lock = xSemaphoreCreateMutex();
    logf("GBA Link %s starting", FW_VERSION);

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
    MDNS.begin("gbalink");
    MDNS.addService("http", "tcp", 80);
    ArduinoOTA.setHostname("gbalink");
    ArduinoOTA.begin();

    web.on("/", [] {
        web.sendHeader("Content-Encoding", "gzip");
        web.send_P(200, "text/html; charset=utf-8", (const char *)UI_GZ, UI_GZ_LEN);
    });
    web.on("/api/status", api_status);
    web.on("/api/wifi", HTTP_POST, api_wifi);
    web.on("/api/ra/login", HTTP_POST, [] {
        ra_login(web.arg("user"), web.arg("password"));
        send_json("{\"ok\":true}");
    });
    web.on("/api/ra/logout", HTTP_POST, [] {
        ra_logout();
        send_json("{\"ok\":true}");
    });
    web.on("/api/ra/hash", HTTP_POST, [] {
        ra_set_hash(web.arg("md5"));
        send_json("{\"ok\":true}");
    });
    web.on("/api/peek", [] {
        String hex = ra_peek(strtoul(web.arg("address").c_str(), nullptr, 16), web.arg("len").toInt());
        send_json(String("{\"ok\":") + json(hex.length() > 0) + ",\"hex\":" + json(hex) + "}");
    });
    web.begin();
    ra_begin();
}

void loop() {
    web.handleClient();
    ArduinoOTA.handle();
    if (provisioning && WiFi.status() == WL_CONNECTED) {    // the saved network came back
        provisioning = false;
        WiFi.softAPdisconnect(true);
        logf("wifi: %s, http://%s/", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    }
    delay(2);
}
