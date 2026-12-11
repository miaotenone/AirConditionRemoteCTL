#pragma once
#include "config_store.h"

// Bench provisioning over the USB serial port -- lets us set WiFi + MQTT
// config without the phone / captive portal, which makes repeatable bring-up
// and integration testing practical.
//
//   scan                list visible WiFi networks
//   show                print the current config (passwords masked)
//   set <key> <value>   validate and commit one field; WiFi waits for a test
//                       keys: ssid pass open host port user mqttpass prefix name brand
//   reset               wipe WiFi + config and restart (same as boot-time 'r')
//   restart             reboot; refused while replacement WiFi is being tested
//
// Worker-only. Returns true only when a committed setting changed. Scans are
// asynchronous; replacement WiFi credentials are tested before persistence.
bool serial_console_poll(AppConfig& cfg);
