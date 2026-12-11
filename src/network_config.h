#pragma once
#include <stdint.h>

// Bounded, owning configuration transfer type; no Arduino heap objects in the
// worker/main mailbox. nullptr and blank form fields preserve current values.
struct NetworkSettings {
    char wifi_ssid[33] = "", wifi_pass[65] = "";
    char mqtt_host[64] = "", mqtt_user[65] = "", mqtt_pass[129] = "";
    char topic_prefix[64] = "ac", device_name[33] = "ac-gateway";
    uint16_t mqtt_port = 1883;
    uint8_t brand = 0x10;
};
struct NetworkConfigPatch {
    const char* wifi_ssid = nullptr;
    const char* wifi_pass = nullptr;
    const char* mqtt_host = nullptr;
    const char* mqtt_port = nullptr;
    const char* mqtt_user = nullptr;
    const char* mqtt_pass = nullptr;
    const char* topic_prefix = nullptr;
    const char* device_name = nullptr;
    const char* brand = nullptr;
    bool wifi_open = false;
};
using NetworkSettingsWriter = bool (*)(const NetworkSettings&, void*);
bool network_settings_patch(const NetworkSettings& current, const NetworkConfigPatch& patch,
                            NetworkSettings& staged, char (&error)[48]);
bool network_settings_valid(const NetworkSettings& settings, char (&error)[48]);
bool network_settings_commit(NetworkSettings& current, const NetworkSettings& staged, bool wifi_ok,
                             NetworkSettingsWriter write, void* context, char (&error)[48]);
