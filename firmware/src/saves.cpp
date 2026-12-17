#include "saves.h"

#include <LittleFS.h>
#include <MD5Builder.h>

#include <vector>

#include "drive.h"
#include "json.h"
#include "library.h"
#include "ra.h"

void logf(const char *fmt, ...);

static const uint32_t SAVE_BASE = 0x0E000000, SAVE_MAX = 0x10000, CHUNK = 512;
static const uint32_t FIRST_MS = 60000, EVERY_MS = 600000;
static const int KEPT = 10;

static SemaphoreHandle_t lock;
static String busy, problem;  // behind the lock
static volatile int progress;
static volatile bool want_now;

static void show(String &what, const String &value) {
    xSemaphoreTake(lock, portMAX_DELAY);
    what = value;
    xSemaphoreGive(lock);
}

static bool path_ok(const String &path) {
    if (!path.startsWith("/saves/") || path.indexOf("..") >= 0 || !path.endsWith(".sav")) return false;
    String key = path.substring(7, 15);
    return library_key_ok(key) && path[15] == '/';
}

// The newest copy of a game: its path, "" none.
static String newest(const String &key, std::vector<String> *all = nullptr) {
    File dir = LittleFS.open("/saves/" + key);
    String best;
    for (File f = dir ? dir.openNextFile() : File(); f; f = dir.openNextFile()) {
        String name = String("/saves/") + key + "/" + f.name();
        if (all) all->push_back(name);
        if (name > best) best = name;  // names are Unix times of the same length
    }
    return best;
}

static String md5_of(const uint8_t *data, size_t n) {
    MD5Builder md5;
    md5.begin();
    md5.add(data, n);
    md5.calculate();
    return md5.toString();
}

static String md5_of_file(const String &path) {
    File f = LittleFS.open(path, "r");
    if (!f) return "";
    std::vector<uint8_t> data(f.size());
    f.read(data.data(), data.size());
    f.close();
    return md5_of(data.data(), data.size());
}

// The size of a save of unknown type: the end of what is not erased (0xFF), up to the next size a save can have.
static uint32_t trimmed(const uint8_t *data, uint32_t n) {
    uint32_t last = n;
    while (last && data[last - 1] == 0xFF) last--;
    for (uint32_t size : {0x200u, 0x2000u, 0x8000u, 0x10000u})
        if (last <= size) return last ? size : 0;
    return n;
}

static void copy_once() {
    String key = ra_present_key();
    if (!key.length()) return;
    LibraryGame game;
    library_get(key, game);
    uint32_t want = library_save_size(game.save), n = want ? want : SAVE_MAX;
    std::vector<uint8_t> data(n);
    show(busy, "reading");
    for (uint32_t at = 0; at < n; at += CHUNK) {
        progress = at * 100 / n;
        if (!gba_read(SAVE_BASE + at, data.data() + at, min(CHUNK, n - at))) {
            show(busy, "");
            show(problem, "the game stopped answering while its save was read");
            return;
        }
        delay(5);  // room for RetroAchievements' reads between pieces
    }
    progress = 100;
    if (!want) n = trimmed(data.data(), n);
    show(busy, "");
    if (!n) return show(problem, "this game has no save yet");
    String sum = md5_of(data.data(), n), last = newest(key);
    if (last.length() && md5_of_file(last) == sum) {
        logf("saves: %s unchanged since the last copy", key.c_str());
        return show(problem, "");
    }
    time_t now = time(nullptr);
    char name[48];
    snprintf(name, sizeof name, "/saves/%s/%010lu.sav", key.c_str(), (unsigned long)(now > 1700000000 ? now : millis() / 1000));
    LittleFS.mkdir("/saves");
    LittleFS.mkdir("/saves/" + key);
    File f = LittleFS.open(name, "w");
    if (!f || f.write(data.data(), n) != n) {
        if (f) f.close();
        LittleFS.remove(name);
        return show(problem, "the Link's flash is full");
    }
    f.close();
    show(problem, "");
    logf("saves: copy of %s, %u bytes", key.c_str(), (unsigned)n);
    std::vector<String> all;
    newest(key, &all);
    std::sort(all.begin(), all.end());
    for (int i = 0; i + KEPT < (int)all.size(); i++) LittleFS.remove(all[i]);
    drive_send(name, game.name.length() ? game.name : ra_state().game);
}

static void run(void *) {
    String seen;
    uint32_t next = 0;
    for (;; delay(500)) {
        String key = ra_present_key();
        if (key != seen) seen = key, next = millis() + FIRST_MS;
        if (want_now || (key.length() && (int32_t)(millis() - next) >= 0)) {
            if (!key.length()) show(problem, "no game with the link agent is running");
            want_now = false;
            next = millis() + EVERY_MS;
            if (key.length()) copy_once();
        }
    }
}

void saves_begin() {
    lock = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(run, "saves", 8192, nullptr, 1, nullptr, 1);
}

void saves_now() { want_now = true; }

String saves_json() {
    xSemaphoreTake(lock, portMAX_DELAY);
    String s = "{\"busy\":" + json(busy) + ",\"progress\":" + String(progress) + ",\"error\":" + json(problem) + ",\"games\":[";
    xSemaphoreGive(lock);
    File dir = LittleFS.open("/saves");
    bool first = true;
    for (File d = dir ? dir.openNextFile() : File(); d; d = dir.openNextFile()) {
        String key = d.name();
        if (!d.isDirectory() || !library_key_ok(key)) continue;
        std::vector<String> all;
        newest(key, &all);
        std::sort(all.rbegin(), all.rend());
        LibraryGame game;
        library_get(key, game);
        s += String(first ? "" : ",") + "{\"key\":" + json(key) + ",\"name\":" + json(game.name) + ",\"save\":" + json(game.save) + ",\"copies\":[";
        first = false;
        for (size_t i = 0; i < all.size(); i++) {
            File f = LittleFS.open(all[i], "r");
            s += String(i ? "," : "") + "{\"path\":" + json(all[i]) + ",\"time\":" + String(all[i].substring(16, 26).toInt()) + ",\"size\":" + String(f ? f.size() : 0) + "}";
            if (f) f.close();
        }
        s += "]}";
    }
    return s + "]}";
}

void saves_send_newest() {
    File dir = LittleFS.open("/saves");
    for (File d = dir ? dir.openNextFile() : File(); d; d = dir.openNextFile()) {
        String key = d.name(), last = d.isDirectory() && library_key_ok(key) ? newest(key) : String();
        if (!last.length()) continue;
        LibraryGame game;
        library_get(key, game);
        drive_send(last, game.name.length() ? game.name : key);
    }
}

bool saves_read(const String &path, bool emu, std::vector<uint8_t> &out, String &file_name) {
    if (!path_ok(path)) return false;
    File f = LittleFS.open(path, "r");
    if (!f) return false;
    out.resize(f.size());
    f.read(out.data(), out.size());
    f.close();
    if (emu)
        for (size_t at = 0; at + 8 <= out.size(); at += 8) std::reverse(out.begin() + at, out.begin() + at + 8);
    LibraryGame game;
    String key = path.substring(7, 15);
    library_get(key, game);
    file_name = game.name.length() ? game.name : key;
    int dot = file_name.lastIndexOf('.');
    if (dot > 0) file_name = file_name.substring(0, dot);
    file_name += ".sav";
    return true;
}

bool saves_delete(const String &path) { return path_ok(path) && LittleFS.remove(path); }
