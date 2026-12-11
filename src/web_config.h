#pragma once
#include "config_store.h"

// Compatibility entry point: requests setup for an unprovisioned device only.
// Runtime network work belongs to net_begin's worker, not the caller.
void web_config_run(AppConfig& cfg);

// Boot-time explicit serial reset, or worker-only confirmed reset. Never call
// directly from the control loop once the worker owns the WiFi stack.
bool web_config_reset();

// Worker-only adapter. cfg outlives the portal. Save requests validate and
// commit MQTT independently; WiFi is promoted only after successful association.
void web_config_begin(AppConfig& cfg);
void web_config_open(bool persistent = true);
void web_config_close();
void web_config_loop();
bool web_config_active();
bool web_config_persistent();
bool web_config_wifi_pending();
unsigned web_config_seconds();
const char* web_config_notice();
bool web_config_take_commit();
// Shared portal/serial validation and staged WiFi replacement, worker-only.
bool web_config_apply(const NetworkConfigPatch& patch, char (&error)[48]);

// True once, when the BOOT button (GPIO0) has been held down for
// RESET_HOLD_MS. Non-blocking: call it repeatedly from any loop that has to
// stay responsive. Main owns the confirmation flow; the worker never calls it.
bool reset_button_hold_detected();
