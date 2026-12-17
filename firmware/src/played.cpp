#include "played.h"

#include <LittleFS.h>

#include "played_text.h"

static SemaphoreHandle_t lock;
static PlayedMap all;
static std::string now_md5;  // the game running, "" none
static uint32_t counted_at, saved_at, changes;

static void save() {
    File f = LittleFS.open("/played.tsv", "w");
    if (!f) return;
    std::string text = played_format(all);
    f.write((const uint8_t *)text.data(), text.size());
    f.close();
    saved_at = millis();
}

void played_begin() {
    lock = xSemaphoreCreateMutex();
    File f = LittleFS.open("/played.tsv", "r");
    if (f) all = played_parse(f.readString().c_str()), f.close();
}

void played_start(const String &md5) {
    if (!lock || !played_key(md5.c_str())) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    now_md5 = md5.c_str();
    time_t t = time(nullptr);
    all[now_md5].last = t > 1700000000 ? (uint32_t)t : 0;
    counted_at = millis();
    save();
    xSemaphoreGive(lock);
}

void played_tick(bool playing) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (now_md5.size()) {
        uint32_t ms = millis() - counted_at;
        counted_at += ms - ms % 1000;
        if (playing) all[now_md5].secs += ms / 1000;
        // ponytail: written every 5 minutes and when the game ends; a power cut loses at most that much
        if (!playing || millis() - saved_at > 300000) save();
        if (!playing) now_md5.clear();
    }
    xSemaphoreGive(lock);
}

void played_ra(const String &md5, uint32_t unlocked, uint32_t total) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    std::string key = md5.length() ? md5.c_str() : now_md5;
    if (played_key(key) && (all[key].unlocked != unlocked || all[key].total != total)) {
        all[key].unlocked = unlocked, all[key].total = total;
        save();  // ponytail: once at the start and once an unlock, a few writes a session
    }
    xSemaphoreGive(lock);
}

bool played_fav(const String &md5, bool on) {
    if (!lock || !played_key(md5.c_str())) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    all[md5.c_str()].fav = on;
    changes++;
    save();
    xSemaphoreGive(lock);
    return true;
}

String played_json() {
    if (!lock) return "{}";
    xSemaphoreTake(lock, portMAX_DELAY);
    std::string out = played_json(all);
    xSemaphoreGive(lock);
    return String(out.c_str());
}

Played played_get(const String &md5) {
    Played p;
    if (!lock) return p;
    xSemaphoreTake(lock, portMAX_DELAY);
    auto it = all.find(md5.c_str());
    if (it != all.end()) p = it->second;
    xSemaphoreGive(lock);
    return p;
}

String played_now(Played &p) {
    if (!lock) return "";
    xSemaphoreTake(lock, portMAX_DELAY);
    String md5 = now_md5.c_str();
    if (now_md5.size()) p = all[now_md5];
    xSemaphoreGive(lock);
    return md5;
}

PlayedMap played_all() {
    if (!lock) return {};
    xSemaphoreTake(lock, portMAX_DELAY);
    PlayedMap copy = all;
    xSemaphoreGive(lock);
    return copy;
}

uint32_t played_changes() { return changes; }
