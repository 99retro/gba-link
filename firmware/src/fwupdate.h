// The Link's own firmware from the project's releases on GitHub (fwupdate.cpp).
#pragma once
#include <Arduino.h>
#include <WebServer.h>

struct UpdateView {
    String latest;  // the newest release's version ("0.2.0"); "" while GitHub was not asked or did not answer
    String state;   // what it is at or what went wrong, for the page; "" when nothing
    bool newer;     // latest is newer than this firmware
    bool automatic; // a newer one is installed by itself
};
// Looks at GitHub a minute after the start and then once a day; installs when asked to, or by itself with automatic
// on; restarts into the new firmware only with no game running. The work is done in update_turn(), called often
// by main.cpp's network task: its stack fits a TLS handshake, and the board has no internal RAM
// for one more such stack (with one, 14 KB were left and every HTTPS call failed, 15/12/2026).
void update_begin();
void update_turn();
UpdateView update_view();
// Looks now and waits for the answer (up to 10 s). False when GitHub did not answer.
bool update_look();
// Installs the newest release, or the firmware at `url` (a build being tried). The view tells how it goes.
void update_install(const String &url = "");
void update_automatic(bool on);
// The view as JSON: {"version","latest","newer","auto","state"}.
String update_json();
// GET /api/update the view; POST /update action=check | install [url=] | auto value=0|1 | try (the newest
// release downloaded and thrown away: does the download work from here?)
void update_web(WebServer &web);
