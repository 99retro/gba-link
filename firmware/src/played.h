// Time played, the last start and the favourites, per game (played_text.h).
#pragma once
#include <Arduino.h>
#include "played_text.h"

void played_begin();
void played_start(const String &key);  // a game started (ra.cpp: its header's key)
void played_tick(bool playing);        // every couple of seconds (main.cpp): adds the time while a game runs
bool played_fav(const String &md5, bool on);
void played_ra(const String &md5, uint32_t unlocked, uint32_t total);  // its achievements (ra.cpp); md5 "": the game running
String played_json();
Played played_get(const String &md5);
PlayedMap played_all();
String played_now(Played &p);  // the game running (its MD5) and what is known of it; "" none
uint32_t played_changes();  // goes up when a favourite changes (menu_link.cpp: the TV's stars)
