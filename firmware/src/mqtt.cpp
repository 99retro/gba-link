// MQTT for the Link (same topics as SC64 Link and SAROO Link where they apply), base "gbalink":
//
//   gbalink/status       "online" / "offline" (last will), retained
//   gbalink/state        JSON, retained, every 5 s and right after a command:
//                        {"version","link","ip","rssi","memory","key","ra":{"status","user","game",
//                         "tracking","unlocked","total","points","unlock":{...}}}
//   gbalink/unlock       JSON, once per achievement unlocked: {"event_type":"unlocked","title",...}
//   gbalink/set/save     anything: copy the running game's save now
//   gbalink/set/restart  anything: restart the Link
//
// It also announces itself the way Home Assistant expects (homeassistant/device/gbalink_<id>/config,
// retained), so its entities show up there with no integration to install.
// ponytail: plain TCP only and a fixed base topic; TLS and a settable base are in SC64 Link's mqtt.cpp
// for when a broker outside the house or a second Link shows up.
#include <Preferences.h>
#include <WiFi.h>
#include <mqtt_client.h>

#include "mqtt.h"
#include "mqtt_payload.h"
#include "ra.h"

void logf(const char *fmt, ...);
extern const char *const LINK_VERSION;

static const uint32_t STATE_MS = 5000;
static const String base = "gbalink";

static esp_mqtt_client_handle_t client;
static SemaphoreHandle_t lock;  // guards last_error: the client's task writes it
static String id, host, user, password, last_error;
static uint16_t port;
static volatile bool connected, announce, restart, save_now, soon;

static void publish(const String &topic, const String &payload, bool retain) {
    esp_mqtt_client_publish(client, topic.c_str(), payload.c_str(), payload.length(), 1, retain);
}

static void on_event(void *, esp_event_base_t, int32_t event_id, void *event_data) {
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
    if (event_id == MQTT_EVENT_CONNECTED) {
        connected = true;
        announce = true;
        publish(base + "/status", "online", true);
        esp_mqtt_client_subscribe(client, (base + "/set/#").c_str(), 1);
        logf("mqtt: connected to %s", host.c_str());
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        if (connected) logf("mqtt: disconnected");
        connected = false;
    } else if (event_id == MQTT_EVENT_ERROR) {
        String reason = event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED ? "the broker refused (user or password?)" : "could not reach the broker";
        xSemaphoreTake(lock, portMAX_DELAY);
        bool news = reason != last_error;
        last_error = reason;
        xSemaphoreGive(lock);
        if (news) logf("mqtt: %s", reason.c_str());
    } else if (event_id == MQTT_EVENT_DATA && event->topic_len && event->current_data_offset == 0) {
        String topic(event->topic, event->topic_len), data(event->data, min(event->data_len, 40));
        String what = topic.substring(base.length() + 5);  // after "<base>/set/"
        if (what == "restart") restart = true;
        else if (what == "save") save_now = true;
        soon = true;  // whoever sent it sees the result at once
    }
}

static void connect() {
    if (client) {
        esp_mqtt_client_stop(client);
        esp_mqtt_client_destroy(client);
        client = nullptr;
    }
    connected = false;
    if (!host.length()) return;
    static String will, client_id;  // have to outlive the call
    will = base + "/status";
    client_id = "gbalink-" + id;
    esp_mqtt_client_config_t config = {};
    config.broker.address.hostname = host.c_str();
    config.broker.address.port = port;
    config.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
    config.credentials.client_id = client_id.c_str();
    if (user.length()) {
        config.credentials.username = user.c_str();
        config.credentials.authentication.password = password.c_str();
    }
    config.session.keepalive = 30;
    config.session.last_will.topic = will.c_str();
    config.session.last_will.msg = "offline";
    config.session.last_will.qos = 1;
    config.session.last_will.retain = 1;
    config.buffer.size = 1024;
    config.buffer.out_size = 4096;  // the announcement to Home Assistant is the big one
    client = esp_mqtt_client_init(&config);
    esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, on_event, nullptr);
    esp_mqtt_client_start(client);
}

void mqtt_begin(const String &device_id) {
    lock = xSemaphoreCreateMutex();
    id = device_id;
    Preferences prefs;
    prefs.begin("mqtt", true);
    host = prefs.getString("host", "");
    port = prefs.getUShort("port", 1883);
    user = prefs.getString("user", "");
    password = prefs.getString("pass", "");
    prefs.end();
    connect();
}

void mqtt_configure(const String &new_host, uint16_t new_port, const String &new_user, const String &new_password) {
    if (connected) {  // leave nothing behind under the old broker
        publish("homeassistant/device/gbalink_" + id + "/config", "", true);
        publish(base + "/status", "offline", true);
        delay(200);
    }
    host = new_host;
    port = new_port ? new_port : 1883;
    user = new_user;
    if (new_password.length() || !user.length()) password = new_password;
    Preferences prefs;
    prefs.begin("mqtt");
    prefs.putString("host", host);
    prefs.putUShort("port", port);
    prefs.putString("user", user);
    prefs.putString("pass", password);
    prefs.end();
    xSemaphoreTake(lock, portMAX_DELAY);
    last_error = "";
    xSemaphoreGive(lock);
    logf("mqtt: %s", host.length() ? ("broker " + host + ":" + String(port)).c_str() : "off");
    connect();
}

void mqtt_loop(const String &state) {
    static uint32_t next, unlocks = UINT32_MAX;
    if (!connected) return;
    if (announce) {
        announce = false;
        publish("homeassistant/device/gbalink_" + id + "/config", discovery_json(id, base, LINK_VERSION, WiFi.localIP().toString()), true);
    }
    RaState ra = ra_state();
    if (unlocks == UINT32_MAX) unlocks = ra.unlocks;  // those from before we connected are old news
    if (ra.unlocks != unlocks) {
        unlocks = ra.unlocks;
        publish(base + "/unlock", unlock_json(ra), false);
        soon = true;  // and the new totals right away
    }
    if (soon) next = millis();
    soon = false;
    if ((int32_t)(millis() - next) < 0) return;
    next = millis() + STATE_MS;
    publish(base + "/state", state, true);
}

String mqtt_status() {
    xSemaphoreTake(lock, portMAX_DELAY);
    String error = last_error;
    xSemaphoreGive(lock);
    return !host.length() ? String("off") : host + ":" + String(port) + (connected ? " connected" : error.length() ? " " + error : String(" connecting"));
}

String mqtt_host() { return host; }

bool mqtt_restart_requested() {
    bool asked = restart;
    restart = false;
    return asked;
}

bool mqtt_save_requested() {
    bool asked = save_now;
    save_now = false;
    return asked;
}
