// Copies of the save of the game that is running, read through the link agent while it runs.
//
// The EZ-Flash Omega keeps the save of the game it runs in its own SRAM at 0x0E000000 (EEPROM and flash saves
// too, in its own layout), and on the next boot copies that SRAM byte for byte into SAVER/<game>.sav on the card
// (WriteSram/ReadSram in the kernel's ezkernelnew.c). So what the Link reads there IS that .sav file: a copy can go
// back onto the card as it is.
//
// A copy is made a minute after a game starts and then every ten minutes while it runs, kept only when it differs
// from the newest copy of that game; ten per game stay in the Link's flash (/saves/<key>/<unix time>.sav), and
// each new one also goes to Google Drive when it is linked (drive.cpp).
#pragma once
#include <Arduino.h>

#include <vector>

void saves_begin();
void saves_now();  // a copy now (the page's button)
// {"busy":"" or what it does,"progress":0-100,"error":"","games":[{"key","name","save","copies":[{"path","time","size"}]}]}
String saves_json();
// A copy's bytes, as on the card (emu false) or as emulators keep an EEPROM save (emu true: each 8 bytes reversed).
// False when the path is not one of the copies.
bool saves_read(const String &path, bool emu, std::vector<uint8_t> &out, String &file_name);
bool saves_delete(const String &path);
// Queues the newest copy of every game for Google Drive (when Drive gets linked).
void saves_send_newest();
