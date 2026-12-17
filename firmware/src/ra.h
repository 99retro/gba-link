// RetroAchievements on GBA Link (see ra.cpp).
#pragma once
#include <Arduino.h>

void ra_begin();
// Log in with a password (exchanged for a token, which is what gets stored).
void ra_login(const String &user, const String &password);
void ra_logout();
// RetroAchievements names a game by the MD5 of its ROM, which cannot be read
// over the link port: the web page computes it from the ROM file once and it
// is remembered for the game that is running (by its cartridge header).
void ra_set_hash(const String &md5);
// For the web interface (JSON).
String ra_json();
// Debug aid: bytes of GBA memory as hex, read through the agent. Empty on failure.
String ra_peek(uint32_t address, int len);
