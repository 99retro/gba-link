#include "library.h"

#include <LittleFS.h>
#include <Preferences.h>

#include <map>

#include "json.h"
#include "save_table.h"

void logf(const char *fmt, ...);

static SemaphoreHandle_t lock;
static std::map<String, LibraryGame> games;

bool library_key_ok(const String &key) {
    if (key.length() != 8) return false;
    for (int i = 0; i < 8; i++) {
        char c = key[i];
        if (i < 4 ? !(isalnum((unsigned char)c) || c == '_') : !isxdigit((unsigned char)c)) return false;
    }
    return true;
}

static bool md5_ok(const String &md5) {
    if (md5.length() != 32) return false;
    for (char c : md5)
        if (!isxdigit((unsigned char)c)) return false;
    return true;
}

uint32_t library_save_size(const String &save) {
    if (save == "EEPROM512") return 0x200;
    if (save == "EEPROM") return 0x2000;
    if (save == "SRAM") return 0x8000;
    if (save == "FLASH") return 0x10000;
    if (save == "FLASH1M") return 0x10000;  // ponytail: only the bank the game has selected can be read: half of it
    return 0;
}

static String clean(String text) {  // no tabs or line ends in a field
    text.replace("\t", " ");
    text.replace("\r", " ");
    text.replace("\n", " ");
    return text.substring(0, 120);
}

static void store() {
    File f = LittleFS.open("/library.tsv", "w");
    if (!f) return;
    for (auto &e : games) f.printf("%s\t%s\t%s\t%s\n", e.second.key.c_str(), e.second.md5.c_str(), e.second.save.c_str(), e.second.name.c_str());
    f.close();
}

void library_begin() {
    lock = xSemaphoreCreateMutex();
    File f = LittleFS.open("/library.tsv", "r");
    while (f && f.available()) {
        String line = f.readStringUntil('\n');
        int a = line.indexOf('\t'), b = line.indexOf('\t', a + 1), c = line.indexOf('\t', b + 1);
        if (a < 0 || b < 0 || c < 0) continue;
        LibraryGame g{line.substring(0, a), line.substring(a + 1, b), line.substring(b + 1, c), line.substring(c + 1)};
        if (library_key_ok(g.key)) games[g.key] = g;
    }
    if (f) f.close();
    // What firmware 0.1.x knew (MD5s only, in NVS) is still found: library_md5 looks there too.
}

bool library_table(const String &code, String &save, String &name) {
    int lo = 0, hi = SAVE_TABLE_ROWS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strncmp(SAVE_TABLE[mid].code, code.c_str(), 4);
        if (!c) return save = SAVE_TABLE[mid].save, name = SAVE_TABLE[mid].name, true;
        if (c < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    return false;
}

// What is known of a game: what the page told, then the kernel's table for what it did not.
bool library_get(const String &key, LibraryGame &out) {
    xSemaphoreTake(lock, portMAX_DELAY);
    auto it = games.find(key);
    bool found = it != games.end();
    if (found) out = it->second;
    xSemaphoreGive(lock);
    if (!found) out = LibraryGame{key, library_md5(key), "", ""};
    String save, name;
    if (library_table(key.substring(0, 4), save, name)) {
        if (!out.save.length()) out.save = save;
        if (!out.name.length()) out.name = name;
        found = true;
    }
    return found || out.md5.length();
}

String library_md5(const String &key) {
    xSemaphoreTake(lock, portMAX_DELAY);
    auto it = games.find(key);
    String md5 = it != games.end() ? it->second.md5 : String();
    xSemaphoreGive(lock);
    if (md5.length() || !library_key_ok(key)) return md5;
    Preferences prefs;
    prefs.begin("hash", true);
    md5 = prefs.getString(key.c_str(), "");
    prefs.end();
    return md5;
}

bool library_set(const LibraryGame &given) {
    LibraryGame g = given;
    g.md5.toLowerCase();
    if (!library_key_ok(g.key) || (g.md5.length() && !md5_ok(g.md5))) return false;
    g.save = clean(g.save), g.name = clean(g.name);
    xSemaphoreTake(lock, portMAX_DELAY);
    LibraryGame &there = games[g.key];
    if (!g.md5.length()) g.md5 = there.md5;  // a save type alone keeps the MD5 known
    if (!g.save.length()) g.save = there.save;
    if (!g.name.length()) g.name = there.name;
    bool changed = there.md5 != g.md5 || there.save != g.save || there.name != g.name || there.key != g.key;
    there = g;
    if (changed) store();
    xSemaphoreGive(lock);
    if (changed && g.md5.length()) {
        Preferences prefs;
        prefs.begin("hash");
        prefs.putString(g.key.c_str(), g.md5);
        prefs.end();
    }
    return true;
}

bool library_remove(const String &key) {
    xSemaphoreTake(lock, portMAX_DELAY);
    bool there = games.erase(key) > 0;
    if (there) store();
    xSemaphoreGive(lock);
    Preferences prefs;
    prefs.begin("hash");
    if (library_key_ok(key) && prefs.isKey(key.c_str())) prefs.remove(key.c_str()), there = true;
    prefs.end();
    return there;
}

String library_json() {
    xSemaphoreTake(lock, portMAX_DELAY);
    String s = "[";
    for (auto &e : games) {
        if (s.length() > 1) s += ",";
        s += "{\"key\":" + json(e.second.key) + ",\"md5\":" + json(e.second.md5) + ",\"save\":" + json(e.second.save) + ",\"name\":" + json(e.second.name) + "}";
    }
    xSemaphoreGive(lock);
    return s + "]";
}
