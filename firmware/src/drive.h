// Copies of the saves in the owner's Google Drive. See drive.cpp.
#pragma once
#include <Arduino.h>

#include <vector>

void drive_begin();
void drive_connect();     // ask Google for a code; the owner types it at the address given
void drive_disconnect();  // forget the account (the files stay in the Drive)
void drive_sync();        // look now: send what is queued, list what is there
void drive_send(const String &path, const String &game);  // a new copy (saves.cpp) to go up
void drive_fetch(const String &id);                        // one of the listed copies down into the Link
bool drive_fetched(std::vector<uint8_t> &out, String &name);  // the copy fetched, once it is there
// {"state":"off|asking|code|on|error","code","url","expires","account","folder","busy","queued","last","error",
//  "versions":[{"id","name","time","size"}],"fetched":"" or the name of the copy held}
String drive_json();
