// What the Link says over MQTT, as plain text builders: no network, no hardware. The firmware uses them
// (mqtt.cpp, ra.cpp, main.cpp), which checks on a computer that every entity
// announced to Home Assistant reads a key that the state really has.
#pragma once
#include "json.h"

struct RaState {
    String status, user, game, presence;  // presence: the game's own line of what is going on (rich presence)
    bool tracking = false;
    uint32_t unlocked = 0, total = 0, points = 0, unlocks = 0;  // unlocks: achievements unlocked since power on
    String unlock_title, unlock_description;
    uint32_t unlock_points = 0;
    uint32_t score = 0;  // the account's points, hardcore and softcore together
    uint32_t game_id = 0, unlock_at = 0;  // the game on RetroAchievements; Unix time of the last unlock (0 none)
    String icon;                          // the game's icon (an image URL), "" none
    String unlock_badge;                  // the last unlock's badge (an image URL)
};

inline String number(uint32_t n) { return String(std::to_string(n).c_str()); }

inline String unlock_json(const RaState &ra) {
    return String("{\"event_type\":\"unlocked\",\"title\":") + json(ra.unlock_title) + ",\"description\":" + json(ra.unlock_description) +
           ",\"points\":" + number(ra.unlock_points) + ",\"game\":" + json(ra.game) + "}";
}

inline String ra_state_json(const RaState &ra) {
    return String("{\"status\":") + json(ra.status) + ",\"user\":" + json(ra.user) + ",\"game\":" + json(ra.game) + ",\"tracking\":" + json(ra.tracking) + ",\"presence\":" + json(ra.presence) +
           ",\"unlocked\":" + number(ra.unlocked) + ",\"total\":" + number(ra.total) + ",\"points\":" + number(ra.points) + ",\"unlock\":" + unlock_json(ra) + "}";
}

// <base>/state. rssi goes in as text: it is negative, and "null" when the Link is its own access point.
inline String link_state_json(const String &version, bool link, const String &ip, const String &rssi, uint32_t memory_kb, const String &key, const String &ra) {
    return String("{\"version\":") + json(version) + ",\"link\":" + json(link) + ",\"ip\":" + json(ip) + ",\"rssi\":" + rssi + ",\"memory\":" + number(memory_kb) +
           ",\"key\":" + json(key) + ",\"ra\":" + ra + "}";
}

// What Home Assistant needs to build the device and its entities: one retained message, an empty one takes
// them away again. Same shape as SC64 Link's.
inline String discovery_json(const String &id, const String &base, const String &version, const String &ip) {
    String uid = "gbalink_" + id, state = base + "/state";
    auto part = [&](const char *key, const char *platform, const char *name, const String &extra) {
        return String("\"") + key + "\":{\"p\":\"" + platform + "\",\"name\":\"" + name + "\",\"uniq_id\":\"" + uid + "_" + key + "\"," + extra + "}";
    };
    auto value = [&](const char *template_) { return String("\"stat_t\":\"") + state + "\",\"val_tpl\":\"{{ " + template_ + " }}\""; };
    auto command = [&](const char *what) { return String("\"cmd_t\":\"") + base + "/set/" + what + "\""; };
    const String diagnostic = ",\"ent_cat\":\"diagnostic\"";
    String parts =
        part("game", "sensor", "Game", value("value_json.ra.game") + ",\"ic\":\"mdi:gamepad-variant\"") + "," +
        part("status", "sensor", "RetroAchievements", value("value_json.ra.status") + ",\"ic\":\"mdi:trophy-outline\"") + "," +
        part("unlocked", "sensor", "Achievements unlocked", value("value_json.ra.unlocked") + ",\"stat_cla\":\"measurement\",\"ic\":\"mdi:trophy\"") + "," +
        part("total", "sensor", "Achievements total", value("value_json.ra.total") + ",\"ic\":\"mdi:trophy-outline\"") + "," +
        part("points", "sensor", "Points", value("value_json.ra.points") + ",\"stat_cla\":\"measurement\",\"ic\":\"mdi:star\"") + "," +
        part("presence", "sensor", "In the game", value("value_json.ra.presence") + ",\"ic\":\"mdi:message-text-outline\"") + "," +
        part("last", "sensor", "Last achievement", value("value_json.ra.unlock.title") + ",\"ic\":\"mdi:trophy-award\"") + "," +
        part("account", "sensor", "RetroAchievements account", value("value_json.ra.user") + ",\"ic\":\"mdi:account\"" + diagnostic) + "," +
        part("memory", "sensor", "Free memory", value("value_json.memory") + ",\"unit_of_meas\":\"kB\",\"dev_cla\":\"data_size\",\"stat_cla\":\"measurement\"" + diagnostic) + "," +
        part("rssi", "sensor", "Wi-Fi signal", value("value_json.rssi") + ",\"dev_cla\":\"signal_strength\",\"unit_of_meas\":\"dBm\"" + diagnostic) + "," +
        part("playing", "binary_sensor", "Playing", value("'ON' if value_json.ra.tracking else 'OFF'") + ",\"ic\":\"mdi:controller\"") + "," +
        part("link", "binary_sensor", "Game on the link", value("'ON' if value_json.link else 'OFF'") + ",\"dev_cla\":\"connectivity\"") + "," +
        part("save", "button", "Copy the save", command("save") + ",\"ic\":\"mdi:content-save\"") + "," +
        part("restart", "button", "Restart", command("restart") + ",\"dev_cla\":\"restart\",\"ent_cat\":\"config\"") + "," +
        part("unlock", "event", "Achievement", String("\"stat_t\":\"") + base + "/unlock\",\"evt_typ\":[\"unlocked\"],\"ic\":\"mdi:trophy-variant\"");
    return String("{\"dev\":{\"ids\":[\"") + uid + "\"],\"name\":\"GBA Link\",\"mf\":\"99retro\",\"mdl\":\"ESP32-S3 on the GBA link port\",\"sw\":" + json(version) +
           ",\"cu\":\"http://" + ip + "/\"},\"o\":{\"name\":\"gba-link\",\"sw\":" + json(version) + "},\"avty_t\":\"" + base + "/status\",\"cmps\":{" + parts + "}}";
}
