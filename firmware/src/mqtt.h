// MQTT: the Link's state for anything that speaks it (Home Assistant, Node-RED, a script).
// Off until a broker is set on the page. See mqtt.cpp for the topics.
#pragma once
#include <Arduino.h>

void mqtt_begin(const String &device_id);
// New settings (the page's form); an empty host turns it off, an empty password keeps the one stored.
void mqtt_configure(const String &host, uint16_t port, const String &user, const String &password);
// Call often from the main loop with the state to publish (mqtt_payload.h).
void mqtt_loop(const String &state);
// One line for the page, and the broker set (the page shows it in its form).
String mqtt_status();
String mqtt_host();
// Asked for over MQTT, for the main loop to carry out (each read once).
bool mqtt_restart_requested();
bool mqtt_save_requested();
