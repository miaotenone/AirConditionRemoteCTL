#pragma once
#include <Arduino.h>
#include "config.h"
#include "ac_state.h"
#include "network_config.h"

// Everything that is configurable at runtime and persisted to NVS.
struct AppConfig {
    String wifi_ssid;
    String wifi_pass;
    String mqtt_host;
    uint16_t mqtt_port = DEFAULT_MQTT_PORT;
    String mqtt_user;
    String mqtt_pass;
    String topic_prefix = DEFAULT_TOPIC_PREFIX;
    String device_name = DEFAULT_DEVICE_NAME;
    uint8_t brand = BRAND_MIDEA1;
    AcState initial;
};

// Returns false when nothing has been stored yet (first boot).
bool config_store_load(AppConfig& cfg);

// Persist the current configuration.
bool config_store_save(const AppConfig& cfg);
// Called synchronously with the durable snapshot, before configuration callers acknowledge success.
using ConfigCommitHandler = void (*)(const NetworkSettings& committed);
// Worker-only compare-and-save. An already applied target succeeds without a flash write.
bool config_commit_brand(AppConfig& cfg, uint8_t expected, uint8_t desired,
                         ConfigCommitHandler on_commit = nullptr);

// Erase the stored configuration (factory reset of the app settings).
bool config_store_clear();

// Validate/convert without truncating credentials. Transfers across cores use
// NetworkSettings, never a byte-copy of AppConfig's Arduino Strings.
bool config_network_settings(const AppConfig& cfg, NetworkSettings& out, char (&error)[48]);
void config_apply_network_settings(AppConfig& cfg, const NetworkSettings& settings);
bool config_commit_network_settings(AppConfig& cfg, const NetworkSettings& staged, bool wifi_tested,
                                    char (&error)[48], ConfigCommitHandler on_commit = nullptr);
