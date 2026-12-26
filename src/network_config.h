#pragma once
#include <stdint.h>

constexpr unsigned NET_MQTT_MAX_ENDPOINTS = 4;
struct MqttEndpoint {
    char host[64] = "";
    uint16_t port = 0;
};
// Each entry can include :65535 and a comma (or the final NUL).
constexpr unsigned NET_MQTT_LIST_SIZE = NET_MQTT_MAX_ENDPOINTS * (sizeof(MqttEndpoint::host) + 6);

// Bounded, owning configuration transfer type; no Arduino heap objects in the
// worker/main mailbox. nullptr and blank form fields preserve current values.
struct NetworkSettings {
    char wifi_ssid[33] = "", wifi_pass[65] = "";
    char mqtt_host[NET_MQTT_LIST_SIZE] = "", mqtt_user[65] = "", mqtt_pass[129] = "";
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

// One configuration field carries one or more broker addresses, separated by
// commas, semicolons or whitespace. A single value is the legacy configuration.
struct MqttEndpointList {
    MqttEndpoint items[NET_MQTT_MAX_ENDPOINTS];
    uint8_t count = 0;
};
// Trims separators, applies default_port unless the entry ends with ":port".
// An empty list is valid and means "no broker configured" (offline mode).
bool mqtt_endpoints_parse(const char* text, uint16_t default_port, MqttEndpointList& out,
                          char (&error)[48]);
using NetworkSettingsWriter = bool (*)(const NetworkSettings&, void*);
bool network_settings_patch(const NetworkSettings& current, const NetworkConfigPatch& patch,
                            NetworkSettings& staged, char (&error)[48]);
bool network_settings_valid(const NetworkSettings& settings, char (&error)[48]);
bool network_settings_commit(NetworkSettings& current, const NetworkSettings& staged, bool wifi_ok,
                             NetworkSettingsWriter write, void* context, char (&error)[48]);
