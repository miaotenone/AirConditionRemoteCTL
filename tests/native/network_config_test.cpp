#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "network_config.h"

static int failures = 0;
static void expect(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
struct Store {
    bool succeeds = true;
    unsigned writes = 0;
    NetworkSettings saved;
};
static bool save(const NetworkSettings& value, void* context) {
    auto& store = *static_cast<Store*>(context);
    ++store.writes;
    if (!store.succeeds) return false;
    store.saved = value;
    return true;
}

int main() {
    NetworkSettings current;
    std::strcpy(current.wifi_ssid, "known-good");
    std::strcpy(current.wifi_pass, "old-wifi-password");
    std::strcpy(current.mqtt_host, "old-broker");
    std::strcpy(current.mqtt_pass, "old-broker-password");
    std::strcpy(current.topic_prefix, "ac");
    std::strcpy(current.device_name, "ac-gateway");
    NetworkSettings staged;
    char error[48] = {};
    NetworkConfigPatch patch;
    patch.mqtt_host = "new-broker";
    patch.mqtt_pass = "";
    expect("MQTT-only changes need no WiFi fields",
           network_settings_patch(current, patch, staged, error));
    expect("omitted WiFi credentials preserved",
           !std::strcmp(staged.wifi_ssid, "known-good") &&
               !std::strcmp(staged.wifi_pass, "old-wifi-password"));
    expect("blank broker password preserved",
           !std::strcmp(staged.mqtt_pass, "old-broker-password"));

    Store store;
    patch.wifi_ssid = "untested-network";
    patch.wifi_pass = "new-wifi-password";
    network_settings_patch(current, patch, staged, error);
    expect("failed new WiFi does not prevent independent MQTT save",
           network_settings_commit(current, staged, false, save, &store, error));
    expect("failed new WiFi keeps old committed credentials",
           !std::strcmp(current.wifi_ssid, "known-good") &&
               !std::strcmp(store.saved.wifi_pass, "old-wifi-password"));
    expect("MQTT host independently committed", !std::strcmp(current.mqtt_host, "new-broker"));
    expect("successful WiFi promotes tested credentials",
           network_settings_commit(current, staged, true, save, &store, error) &&
               !std::strcmp(current.wifi_ssid, "untested-network"));
    store.succeeds = false;
    std::strcpy(staged.mqtt_host, "must-not-commit");
    expect("NVS write failure is surfaced",
           !network_settings_commit(current, staged, true, save, &store, error) && error[0]);
    expect("NVS failure does not change committed snapshot",
           !std::strcmp(current.mqtt_host, "new-broker"));

    for (const char* invalid :
         {"0", "65536", "1883x", "-1", "+1883", " 1883", "99999999999999999"}) {
        patch = {};
        patch.mqtt_port = invalid;
        expect("invalid port returns explicit error and preserves configuration",
               !network_settings_patch(current, patch, staged, error) && error[0] &&
                   staged.mqtt_port == current.mqtt_port);
    }
    patch = {};
    patch.brand = "0x00";
    expect("Gree brand zero is a valid byte",
           network_settings_patch(current, patch, staged, error) && staged.brand == 0);
    for (const char* invalid : {"1ff", "10z", "-1", "+10"}) {
        patch.brand = invalid;
        expect("invalid brand returns explicit error",
               !network_settings_patch(current, patch, staged, error) && error[0]);
    }
    patch = {};
    patch.topic_prefix = "ac/#";
    expect("publish topic wildcards rejected",
           !network_settings_patch(current, patch, staged, error));
    patch = {};
    patch.mqtt_host = "mqtt://broker";
    expect("broker host syntax rejects accidental URL",
           !network_settings_patch(current, patch, staged, error));
    patch = {};
    patch.wifi_ssid = "123456789012345678901234567890123";
    expect("overlong SSID rejected, not truncated",
           !network_settings_patch(current, patch, staged, error));
    patch = {};
    patch.wifi_ssid = "open-network";
    patch.wifi_open = true;
    expect("explicit open network clears password",
           network_settings_patch(current, patch, staged, error) && !staged.wifi_pass[0]);
    patch = {};
    patch.mqtt_port = "8883";
    patch.brand = "0x20";
    expect("valid fields are applied", network_settings_patch(current, patch, staged, error) &&
                                           staged.mqtt_port == 8883 && staged.brand == 0x20);

    // One field carries one or more broker addresses. Commas, semicolons and
    // whitespace separate entries; each entry may override the default port.
    MqttEndpointList endpoints;
    expect("legacy single host still parses",
           mqtt_endpoints_parse("broker", 1883, endpoints, error) && endpoints.count == 1 &&
               !std::strcmp(endpoints.items[0].host, "broker") && endpoints.items[0].port == 1883);
    expect(
        "list trims blanks and honours a per-entry port",
        mqtt_endpoints_parse(" 192.168.1.27 , backup.example.com:1884 ", 1883, endpoints, error) &&
            endpoints.count == 2 && !std::strcmp(endpoints.items[0].host, "192.168.1.27") &&
            endpoints.items[0].port == 1883 &&
            !std::strcmp(endpoints.items[1].host, "backup.example.com") &&
            endpoints.items[1].port == 1884);
    expect("semicolon and whitespace also separate entries",
           mqtt_endpoints_parse("a;b c", 1883, endpoints, error) && endpoints.count == 3 &&
               !std::strcmp(endpoints.items[2].host, "c"));
    expect("an empty field still means offline mode",
           mqtt_endpoints_parse("", 1883, endpoints, error) && endpoints.count == 0);
    expect("trailing separators do not create empty entries",
           mqtt_endpoints_parse("broker,", 1883, endpoints, error) && endpoints.count == 1);
    for (const char* invalid :
         {"a,b,c,d,e", "a:0", "a:65536", "a:1x", "mqtt://a", "a:1:2", "a, b:c"}) {
        expect("invalid broker lists are rejected with an explicit error",
               !mqtt_endpoints_parse(invalid, 1883, endpoints, error) && error[0]);
    }
    patch = {};
    patch.mqtt_host = "192.168.1.27,backup.example.com:1884";
    expect("broker list passes configuration validation",
           network_settings_patch(current, patch, staged, error) &&
               !std::strcmp(staged.mqtt_host, "192.168.1.27,backup.example.com:1884"));
    patch = {};
    patch.mqtt_host = "a,b,c,d,e";
    expect("too many broker addresses rejected before commit",
           !network_settings_patch(current, patch, staged, error) && error[0]);
    patch.mqtt_host = " , ; ";
    expect("separators alone cannot silently disable the saved broker",
           !network_settings_patch(current, patch, staged, error) && error[0] &&
               !std::strcmp(staged.mqtt_host, "new-broker"));
    patch.mqtt_host = "first\tsecond:1884";
    expect("a pasted tab is normalized to a space in the saved broker list",
           network_settings_patch(current, patch, staged, error) &&
               !std::strcmp(staged.mqtt_host, "first second:1884"));
    patch.mqtt_host = "first\nsecond";
    expect("other control characters remain invalid in broker fields",
           !network_settings_patch(current, patch, staged, error));

    std::printf("network_config: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
