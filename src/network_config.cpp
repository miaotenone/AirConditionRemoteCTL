#include "network_config.h"
#include <stdio.h>
#include <string.h>

namespace {
bool fail(char (&error)[48], const char* message) {
    snprintf(error, sizeof(error), "%s", message);
    return false;
}
bool printable(const char* text) {
    for (; *text; ++text) {
        if (static_cast<unsigned char>(*text) < 32 || *text == 127) return false;
    }
    return true;
}
template <size_t N>
bool apply(char (&out)[N], const char* value, char (&error)[48], const char* name) {
    if (!value || !value[0]) return true;
    if (strlen(value) >= N || !printable(value)) return fail(error, name);
    strcpy(out, value);
    return true;
}
bool number(const char* text, unsigned base, unsigned max, unsigned& value) {
    if (!text || !*text) return false;
    if (base == 16 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
    if (!*text) return false;
    value = 0;
    for (; *text; ++text) {
        unsigned digit;
        if (*text >= '0' && *text <= '9')
            digit = unsigned(*text - '0');
        else if (*text >= 'a' && *text <= 'f')
            digit = unsigned(*text - 'a') + 10;
        else if (*text >= 'A' && *text <= 'F')
            digit = unsigned(*text - 'A') + 10;
        else
            return false;
        if (digit >= base || value > (max - digit) / base) return false;
        value = value * base + digit;
    }
    return value <= max;
}
bool host_character(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '-' || c == '_';
}
bool separator(char c) {
    return c == ',' || c == ';' || c == ' ' || c == '\t';
}
bool entry_port(const char* begin, const char* end, uint16_t& port) {
    if (begin == end) return false;
    unsigned value = 0;
    for (const char* c = begin; c < end; ++c) {
        if (*c < '0' || *c > '9') return false;
        const unsigned digit = unsigned(*c - '0');
        if (value > (65535 - digit) / 10) return false;
        value = value * 10 + digit;
    }
    if (!value) return false;
    port = static_cast<uint16_t>(value);
    return true;
}
} // namespace

bool mqtt_endpoints_parse(const char* text, uint16_t default_port, MqttEndpointList& out,
                          char (&error)[48]) {
    out.count = 0;
    error[0] = '\0';
    if (!text) return true;
    const char* cursor = text;
    for (;;) {
        while (*cursor && separator(*cursor))
            ++cursor;
        if (!*cursor) return true;
        if (out.count == NET_MQTT_MAX_ENDPOINTS)
            return fail(error, "MQTT host: at most 4 addresses");
        const char* start = cursor;
        while (*cursor && !separator(*cursor))
            ++cursor;
        const char* colon = nullptr;
        for (const char* c = start; c < cursor; ++c) {
            if (*c != ':') continue;
            if (colon) return fail(error, "MQTT host: use hostname or IPv4, not URL");
            colon = c;
        }
        const char* host_end = colon ? colon : cursor;
        const size_t host_length = size_t(host_end - start);
        if (!host_length) return fail(error, "MQTT host: use hostname or IPv4, not URL");
        MqttEndpoint& entry = out.items[out.count];
        if (host_length >= sizeof(entry.host)) return fail(error, "MQTT host too long or invalid");
        for (const char* c = start; c < host_end; ++c) {
            if (!host_character(*c)) return fail(error, "MQTT host: use hostname or IPv4, not URL");
        }
        memcpy(entry.host, start, host_length);
        entry.host[host_length] = '\0';
        entry.port = default_port;
        if (colon && !entry_port(colon + 1, cursor, entry.port))
            return fail(error, "MQTT port must be 1..65535");
        ++out.count;
    }
}

bool network_settings_patch(const NetworkSettings& current, const NetworkConfigPatch& patch,
                            NetworkSettings& staged, char (&error)[48]) {
    staged = current;
    error[0] = '\0';
    NetworkSettings next = current;
    if (!apply(next.wifi_ssid, patch.wifi_ssid, error, "SSID must be 1..32 printable bytes") ||
        !apply(next.wifi_pass, patch.wifi_pass, error, "WiFi password too long or invalid") ||
        !apply(next.mqtt_user, patch.mqtt_user, error, "MQTT user too long or invalid") ||
        !apply(next.mqtt_pass, patch.mqtt_pass, error, "MQTT password too long or invalid") ||
        !apply(next.topic_prefix, patch.topic_prefix, error, "Topic prefix too long or invalid") ||
        !apply(next.device_name, patch.device_name, error, "Device name too long or invalid"))
        return false;
    if (patch.mqtt_host && *patch.mqtt_host) {
        if (strlen(patch.mqtt_host) >= sizeof(next.mqtt_host))
            return fail(error, "MQTT host too long or invalid");
        strcpy(next.mqtt_host, patch.mqtt_host);
        // Normalize pasted tabs before validating the full list below.
        for (char* c = next.mqtt_host; *c; ++c)
            if (*c == '\t') *c = ' ';
    }
    unsigned value = 0;
    if (patch.mqtt_port && patch.mqtt_port[0]) {
        if (!number(patch.mqtt_port, 10, 65535, value) || !value) {
            return fail(error, "MQTT port must be 1..65535");
        }
        next.mqtt_port = static_cast<uint16_t>(value);
    }
    if (patch.brand && patch.brand[0]) {
        if (!number(patch.brand, 16, 255, value)) return fail(error, "Brand must be hex 00..FF");
        next.brand = static_cast<uint8_t>(value);
    }
    if (patch.wifi_open) next.wifi_pass[0] = '\0';
    if (!network_settings_valid(next, error)) return false;
    staged = next;
    return true;
}
bool network_settings_valid(const NetworkSettings& value, char (&error)[48]) {
    error[0] = '\0';
    if (!value.mqtt_port) return fail(error, "MQTT port must be 1..65535");
    MqttEndpointList endpoints;
    if (!mqtt_endpoints_parse(value.mqtt_host, value.mqtt_port, endpoints, error)) return false;
    if (value.mqtt_host[0] && !endpoints.count)
        return fail(error, "MQTT host: use hostname or IPv4, not URL");
    if (!value.topic_prefix[0]) return fail(error, "Topic prefix required");
    for (const char* c = value.topic_prefix; *c; ++c) {
        if (*c == '#' || *c == '+' || static_cast<unsigned char>(*c) < 33 || *c == 127) {
            return fail(error, "Topic prefix cannot contain spaces or +/#");
        }
    }
    if (!value.device_name[0]) return fail(error, "Device name required");
    for (const char* c = value.device_name; *c; ++c) {
        if (!host_character(*c) || *c == '.' || *c == '_') {
            return fail(error, "Device name: use letters, digits, hyphen");
        }
    }
    const size_t length = strlen(value.wifi_pass);
    if (length && length < 8) return fail(error, "WiFi password: 8..63 bytes or 64 hex");
    if (length == 64) {
        for (const char* c = value.wifi_pass; *c; ++c) {
            if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f') || (*c >= 'A' && *c <= 'F')))
                return fail(error, "64-byte WiFi password must be hex");
        }
    }
    return true;
}
bool network_settings_commit(NetworkSettings& current, const NetworkSettings& staged, bool wifi_ok,
                             NetworkSettingsWriter write, void* context, char (&error)[48]) {
    error[0] = '\0';
    NetworkSettings next = staged;
    if (!wifi_ok) {
        strcpy(next.wifi_ssid, current.wifi_ssid);
        strcpy(next.wifi_pass, current.wifi_pass);
    }
    if (!network_settings_valid(next, error)) return false;
    if (!write || !write(next, context)) return fail(error, "Configuration write failed");
    current = next;
    return true;
}
