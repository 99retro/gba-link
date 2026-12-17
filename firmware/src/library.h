// The games the Link knows, by the key of their cartridge header ("BZME00D8": game code, version, header
// checksum): the MD5 of the whole ROM (what RetroAchievements names a game by, and which cannot be read over the
// link port), the save type and the file name on the card. The web page fills it from the ROM files, one at a time
// or the whole card at once (it reads the files in the browser, nothing is uploaded but these few words).
// Kept in /library.tsv; the MD5 also in the NVS namespace "hash", where firmware 0.1.x kept it.
#pragma once
#include <Arduino.h>

struct LibraryGame {
    String key, md5, save, name;  // save: "EEPROM512", "EEPROM", "SRAM", "FLASH", "FLASH1M" or "" (not known)
};

void library_begin();
bool library_get(const String &key, LibraryGame &out);
String library_md5(const String &key);
bool library_set(const LibraryGame &game);  // false: not a header key or not an MD5
bool library_remove(const String &key);
String library_json();  // [{"key","md5","save","name"},...]

// The EZ-Flash kernel's table (save_table.h) for a game code: its save type and name. False: not in it.
bool library_table(const String &code, String &save, String &name);
// "BZME00D8": 4 letters of game code, then version and checksum in hex.
bool library_key_ok(const String &key);
// Bytes of save memory for a save type, 0 when not known.
uint32_t library_save_size(const String &save);
