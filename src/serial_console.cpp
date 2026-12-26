#include "serial_console.h"
#include <Arduino.h>
#include <WiFi.h>
#include <string.h>
#include "web_config.h"
#include "wifi_scan.h"

namespace {
constexpr size_t kMaxLineLength = (sizeof("set host ") - 1) + (NET_MQTT_LIST_SIZE - 1);
bool s_scanning = false;
void factory_reset() {
    if (web_config_reset()) {
        Serial.println("[cfg] factory reset; restarting");
        delay(100);
        ESP.restart();
    } else {
        Serial.println("[cfg] factory reset failed");
    }
}
void scan_result(WifiScanState state) {
    if (state != WifiScanState::ready) {
        Serial.println("[scan] scan failed");
    } else {
        Serial.printf("[scan] %u network(s) visible\n", wifi_scan_count());
        for (unsigned i = 0; i < wifi_scan_count(); ++i) {
            const auto& network = wifi_scan_network(i);
            Serial.printf("  %4d dBm  %s%s\n", int(network.rssi), network.ssid,
                          network.secure ? "" : "  (open)");
        }
    }
    s_scanning = false;
}
} // namespace

bool serial_console_poll(AppConfig& cfg) {
    static String line;
    static bool overflow = false;
    bool committed = false;
    if (s_scanning) {
        auto result = wifi_scan_poll();
        if (result != WifiScanState::scanning) scan_result(result);
    }
    // Bound each worker visit even under an uninterrupted stream of input.
    for (unsigned read = 0; read < 96 && Serial.available(); ++read) {
        char c = char(Serial.read());
        if (c != '\r' && c != '\n') {
            if (line.length() < kMaxLineLength)
                line += c;
            else
                overflow = true;
            continue;
        }
        if (overflow) {
            Serial.println("[cfg] line too long; ignored");
            overflow = false;
            line = "";
            continue;
        }
        line.trim();
        if (line.isEmpty()) continue;
        String cmd = line, arg;
        int space = line.indexOf(' ');
        if (space >= 0) {
            cmd = line.substring(0, space);
            arg = line.substring(space + 1);
            arg.trim();
        }
        line = "";
        if (cmd == "scan") {
            if (s_scanning) continue;
            if (web_config_wifi_pending()) {
                Serial.println("[scan] WiFi test in progress; retry after result");
                continue;
            }
            auto result = wifi_scan_request(true);
            s_scanning = result == WifiScanState::scanning;
            if (!s_scanning) scan_result(result);
        } else if (cmd == "show") {
            Serial.printf("[cfg] ssid=%s pass=%s host=%s port=%u\n", cfg.wifi_ssid.c_str(),
                          cfg.wifi_pass.length() ? "***" : "(empty)", cfg.mqtt_host.c_str(),
                          unsigned(cfg.mqtt_port));
            Serial.printf("[cfg] user=%s mqttpass=%s prefix=%s name=%s brand=0x%02X\n",
                          cfg.mqtt_user.c_str(), cfg.mqtt_pass.length() ? "***" : "(empty)",
                          cfg.topic_prefix.c_str(), cfg.device_name.c_str(), cfg.brand);
        } else if (cmd == "set") {
            String key = arg, value;
            int split = arg.indexOf(' ');
            if (split >= 0) {
                key = arg.substring(0, split);
                value = arg.substring(split + 1);
                value.trim();
            }
            NetworkConfigPatch patch;
            const char* text = value.c_str();
            if (key == "ssid")
                patch.wifi_ssid = text;
            else if (key == "pass")
                patch.wifi_pass = text;
            else if (key == "host")
                patch.mqtt_host = text;
            else if (key == "port")
                patch.mqtt_port = text;
            else if (key == "user")
                patch.mqtt_user = text;
            else if (key == "mqttpass")
                patch.mqtt_pass = text;
            else if (key == "prefix")
                patch.topic_prefix = text;
            else if (key == "name")
                patch.device_name = text;
            else if (key == "brand")
                patch.brand = text;
            else if (key == "open" && value == "1")
                patch.wifi_open = true;
            else {
                Serial.println(
                    "[cfg] keys: ssid pass open host port user mqttpass prefix name brand");
                continue;
            }
            char error[48];
            if (web_config_apply(patch, error)) {
                committed = true;
                Serial.println(web_config_wifi_pending() ? "[cfg] app saved; testing WiFi"
                                                         : "[cfg] saved");
            } else {
                Serial.printf("[cfg] %s\n", error);
            }
        } else if (cmd == "reset" || cmd == "r") {
            factory_reset();
        } else if (cmd == "restart") {
            if (web_config_wifi_pending()) {
                Serial.println("[cfg] WiFi test in progress; restart refused, retry after result");
                continue;
            }
            Serial.println("[cfg] restarting");
            delay(100);
            ESP.restart();
        } else {
            // Never echo unknown input: it could be a mistyped secret command.
            Serial.println("[cfg] try: scan | show | set <key> <value> | reset | restart");
        }
    }
    // Compatibility with wifi_reset.py: raw r bytes, no newline. This is a
    // boot-only escape and does not add a blocking serial wait to startup.
    // Complete buffered line commands (e.g. restart) still use the parser.
    if (millis() < 3000 && !overflow && !line.isEmpty()) {
        bool raw_reset = true;
        for (const char* p = line.c_str(); *p; ++p)
            if (*p != 'r') raw_reset = false;
        if (raw_reset) {
            line = "";
            factory_reset();
        }
    }
    return committed;
}
