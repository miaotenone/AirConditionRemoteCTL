#include "config_store.h"
#include <Preferences.h>
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

namespace {
bool save_settings(const NetworkSettings& settings, const AcState& initial);
template <size_t N> bool field(char (&out)[N], const String& value, char (&error)[48]) {
    if (value.length() >= N) {
        snprintf(error, sizeof(error), "Stored configuration field too long");
        return false;
    }
    memcpy(out, value.c_str(), value.length() + 1);
    return true;
}
bool write_settings(const NetworkSettings& settings, void* context) {
    return save_settings(settings, *static_cast<AcState*>(context));
}
} // namespace

bool config_network_settings(const AppConfig& cfg, NetworkSettings& out, char (&error)[48]) {
    error[0] = '\0';
    if (!field(out.wifi_ssid, cfg.wifi_ssid, error) ||
        !field(out.wifi_pass, cfg.wifi_pass, error) ||
        !field(out.mqtt_host, cfg.mqtt_host, error) ||
        !field(out.mqtt_user, cfg.mqtt_user, error) ||
        !field(out.mqtt_pass, cfg.mqtt_pass, error) ||
        !field(out.topic_prefix, cfg.topic_prefix, error) ||
        !field(out.device_name, cfg.device_name, error))
        return false;
    out.mqtt_port = cfg.mqtt_port;
    out.brand = cfg.brand;
    return network_settings_valid(out, error);
}

void config_apply_network_settings(AppConfig& cfg, const NetworkSettings& settings) {
    cfg.wifi_ssid = settings.wifi_ssid;
    cfg.wifi_pass = settings.wifi_pass;
    cfg.mqtt_host = settings.mqtt_host;
    cfg.mqtt_port = settings.mqtt_port;
    cfg.mqtt_user = settings.mqtt_user;
    cfg.mqtt_pass = settings.mqtt_pass;
    cfg.topic_prefix = settings.topic_prefix;
    cfg.device_name = settings.device_name;
    cfg.brand = settings.brand;
}

bool config_commit_network_settings(AppConfig& cfg, const NetworkSettings& staged, bool wifi_tested,
                                    char (&error)[48], ConfigCommitHandler on_commit) {
    NetworkSettings current;
    if (!config_network_settings(cfg, current, error)) return false;
    if (!network_settings_commit(current, staged, wifi_tested, write_settings, &cfg.initial, error))
        return false;
    config_apply_network_settings(cfg, current);
    if (on_commit) on_commit(current);
    return true;
}

bool config_store_load(AppConfig& cfg) {
    Preferences prefs;
    if (!prefs.begin("acctl", false)) {
        Serial.println("[cfg] cannot open storage");
        return false;
    }
    String json = prefs.getString("cfg", "");
    prefs.end();
    if (json.isEmpty()) return false;
    DynamicJsonDocument doc(2048);
    if (deserializeJson(doc, json.c_str()) || !doc.is<JsonObject>()) {
        Serial.println("[cfg] invalid stored JSON");
        return false;
    }
    const char* names[] = {"wifi_ssid", "wifi_pass",    "mqtt_host",  "mqtt_user",
                           "mqtt_pass", "topic_prefix", "device_name"};
    for (const char* name : names) {
        if (doc.containsKey(name) && !doc[name].is<const char*>()) {
            Serial.println("[cfg] invalid stored field type");
            return false;
        }
    }
    if ((doc.containsKey("mqtt_port") &&
         (!doc["mqtt_port"].is<uint16_t>() || doc["mqtt_port"].as<unsigned>() == 0)) ||
        (doc.containsKey("brand") && !doc["brand"].is<uint8_t>())) {
        Serial.println("[cfg] invalid stored port or brand");
        return false;
    }
    NetworkSettings base, staged;
    char error[48];
    if (!config_network_settings(cfg, base, error)) return false;
    NetworkConfigPatch patch;
    patch.wifi_ssid = doc["wifi_ssid"].as<const char*>();
    patch.wifi_pass = doc["wifi_pass"].as<const char*>();
    patch.mqtt_host = doc["mqtt_host"].as<const char*>();
    patch.mqtt_user = doc["mqtt_user"].as<const char*>();
    patch.mqtt_pass = doc["mqtt_pass"].as<const char*>();
    patch.topic_prefix = doc["topic_prefix"].as<const char*>();
    patch.device_name = doc["device_name"].as<const char*>();
    // Empty saved WiFi passwords explicitly represent an open network.
    patch.wifi_open = doc.containsKey("wifi_pass") && !doc["wifi_pass"].as<const char*>()[0];
    if (doc.containsKey("mqtt_port")) base.mqtt_port = doc["mqtt_port"].as<uint16_t>();
    if (doc.containsKey("brand")) base.brand = doc["brand"].as<uint8_t>();
    if (!network_settings_patch(base, patch, staged, error)) {
        Serial.printf("[cfg] %s\n", error);
        return false;
    }
    AppConfig next = cfg;
    config_apply_network_settings(next, staged);
    next.initial.power = doc["init_power"] | next.initial.power;
    next.initial.mode = doc["init_mode"] | next.initial.mode;
    next.initial.temp = doc["init_temp"] | next.initial.temp;
    next.initial.fan = doc["init_fan"] | next.initial.fan;
    ac_state_clamp(next.initial);
    cfg = next;
    return true;
}

namespace {
bool save_settings(const NetworkSettings& settings, const AcState& initial) {
    DynamicJsonDocument doc(2048);
    doc["wifi_ssid"] = settings.wifi_ssid;
    doc["wifi_pass"] = settings.wifi_pass;
    doc["mqtt_host"] = settings.mqtt_host;
    doc["mqtt_port"] = settings.mqtt_port;
    doc["mqtt_user"] = settings.mqtt_user;
    doc["mqtt_pass"] = settings.mqtt_pass;
    doc["topic_prefix"] = settings.topic_prefix;
    doc["device_name"] = settings.device_name;
    doc["brand"] = settings.brand;
    doc["init_power"] = initial.power;
    doc["init_mode"] = initial.mode;
    doc["init_temp"] = initial.temp;
    doc["init_fan"] = initial.fan;
    char json[2048];
    if (doc.overflowed() || measureJson(doc) >= sizeof(json)) return false;
    size_t length = serializeJson(doc, json, sizeof(json));
    Preferences prefs;
    if (!prefs.begin("acctl", false)) return false;
    bool saved = prefs.putString("cfg", json) == length;
    prefs.end();
    if (!saved) Serial.println("[cfg] configuration write failed");
    return saved;
}
} // namespace

bool config_store_save(const AppConfig& cfg) {
    NetworkSettings settings;
    char error[48];
    if (!config_network_settings(cfg, settings, error)) {
        Serial.printf("[cfg] %s\n", error);
        return false;
    }
    return save_settings(settings, cfg.initial);
}

bool config_commit_brand(AppConfig& cfg, uint8_t expected, uint8_t desired,
                         ConfigCommitHandler on_commit) {
    if (cfg.brand != desired && cfg.brand != expected) return false;
    NetworkSettings settings;
    char error[48];
    if (!config_network_settings(cfg, settings, error)) return false;
    if (cfg.brand != desired) {
        settings.brand = desired;
        if (!save_settings(settings, cfg.initial)) return false;
        cfg.brand = desired;
    }
    if (on_commit) on_commit(settings);
    return true;
}

bool config_store_clear() {
    Preferences prefs;
    if (!prefs.begin("acctl", false)) return false;
    // Includes cfg, st_* shadow, ctl_local and future app-owned keys. This
    // namespace belongs to the app; driver WiFi NVS is erased separately.
    bool cleared = prefs.clear();
    prefs.end();
    if (!cleared) Serial.println("[cfg] factory reset write failed");
    return cleared;
}
