// RetroAchievements on GBA Link, and the game the link agent is running (see ra.cpp).
#pragma once
#include <Arduino.h>

#include "mqtt_payload.h"

void ra_begin();
// Log in with a password (exchanged for a token, which is what gets stored).
void ra_login(const String &user, const String &password);
void ra_logout();
// The MD5 of the ROM of the game that is running (the page's file picker): kept in the library.
void ra_set_hash(const String &md5);
// The library changed (library.cpp): the game running is looked at again.
void ra_library_changed();
RaState ra_state();
// The header key of the game whose agent is answering ("BZME00D8"), "" none.
String ra_present_key();
String ra_achievements();  // the running game's achievements, JSON
String ra_json();          // the state for the page, JSON
// len bytes of GBA memory from an even address, through the agent (one piece: hold the link no longer than that).
bool gba_read(uint32_t address, uint8_t *out, int len);
// Debug aid: bytes of GBA memory as hex. Empty on failure.
String ra_peek(uint32_t address, int len);
// The agent's protocol (2: reads; 3: also writes and resets; 0: none seen yet).
int gba_agent();
// v3 agents: bytes into EWRAM, IWRAM or save RAM; restart the game or go back to the EZ-Flash menu.
bool gba_write(uint32_t address, const uint8_t *data, int len);
bool gba_reset(bool to_menu);
String gba_write_trace(uint32_t address, uint8_t b);
// Cheat codes per game key (cheats_parse.h): the text kept, and a JSON summary when set.
String cheats_get(const String &key);
String cheats_set(const String &key, const String &text);
void gba_flash(const String &badge = "");  // badge: a RetroAchievements badge number or a PNG address  // the unlock flash, as a test (agent v4)  // diagnostics
