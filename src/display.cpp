#include "display.h"
#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <stdio.h>
#include <string.h>
#include "pins.h"
#include "config.h"
#include "version.h"

#if OLED_SH1106
static U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
#else
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
#endif

static uint8_t s_addr = OLED_I2C_ADDR;

// ---------------------------------------------------------------------------
// Layout constants
// ---------------------------------------------------------------------------
static const uint8_t W = 128;
static const uint8_t H = 64;
static const uint8_t HEADER_H = 12;

//: How long each page stays put, and how the swap is animated. Six 40 ms
//: frames = a ~240 ms slide, which reads as motion rather than a jump without
//: costing any visible latency.
#define DISPLAY_FRAME_MS 40UL
#define DISPLAY_ANIM_FRAMES 6

typedef void (*PageFn)(int16_t x);
static void page_aircon(int16_t x);
static void page_room(int16_t x);
static void page_link(int16_t x);
static void page_fw(int16_t x);

static const uint8_t PAGE_COUNT = 4;
static PageFn s_pages[PAGE_COUNT] = {page_aircon, page_room, page_link, page_fw};

static DisplayInfo s_info;
static bool s_ok = false; // an OLED answered the probe
static UiNavigation s_nav;
static uint8_t s_from = 0;
static uint8_t s_anim = 0; // frames left in the current slide
static bool s_dirty = true;
static bool s_manual = true; // display_lines() owns the screen
static uint32_t s_fp = 0;
static uint32_t s_lastFrame = 0;

//: Bound on a single I2C transaction. The default is unbounded enough that a
//: half-connected module turns every frame into seconds of stalling.
static const uint16_t OLED_I2C_TIMEOUT_MS = 50;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static const char* mode_name(uint8_t m) {
    static const char* t[] = {"AUTO", "COOL", "DRY", "FAN", "HEAT"};
    return (m <= AC_MODE_HEAT) ? t[m] : "?";
}

static const char* fan_name(uint8_t f) {
    static const char* t[] = {"AUTO", "LOW", "MED", "HIGH"};
    return (f <= AC_FAN_HIGH) ? t[f] : "?";
}

// A common chrome keeps status and navigation in the same place on every page.
// Protection takes priority over the connection badge, never over control logic.
static void header(int16_t x, const char* title, uint8_t page) {
    u8g2.setDrawColor(1);
    u8g2.drawBox(x, 0, W, HEADER_H);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 4, 9, title);
    const char* badge = s_info.local_control   ? "LOCAL"
                        : s_info.failsafe      ? "SAFE OFF"
                        : s_info.service_alive ? "SVC OK"
                                               : "NO HB";
    u8g2.drawStr(x + W - 4 - (int16_t)u8g2.getStrWidth(badge), 9, badge);
    u8g2.setDrawColor(1);
    u8g2.drawHLine(x + 4, 54, W - 8);
    if (s_nav.screen != UiScreen::overview && s_nav.screen != UiScreen::diagnostics) return;
    u8g2.drawStr(x + 76, 63,
                 s_nav.screen == UiScreen::diagnostics ? "DIAG"
                 : s_nav.automatic                     ? "AUTO"
                                                       : "HOLD");
    if (s_nav.screen == UiScreen::diagnostics) {
        char index[8];
        snprintf(index, sizeof(index), "%u/%u", (unsigned)s_nav.detail + 1,
                 (unsigned)UiNavigation::diagnostic_count);
        u8g2.drawStr(x + 110, 63, index);
    } else {
        for (uint8_t dot = 0; dot < PAGE_COUNT; ++dot) {
            const int16_t dx = x + 102 + dot * 7;
            if (dot + 1 == page)
                u8g2.drawBox(dx, 59, 4, 3);
            else
                u8g2.drawFrame(dx, 59, 4, 3);
        }
    }
}

static void footer(int16_t x, const char* text) {
    // Reserve the right side for AUTO/HOLD/DIAG and page indication.
    char short_text[15];
    snprintf(short_text, sizeof(short_text), "%.14s", text);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 4, 63, short_text);
}

// A big number followed by a "deg C" suffix. Returns nothing; kept here so
// both the AC and the room page read identically.
static void big_celsius(int16_t x, int16_t bx, int16_t baseline, int value) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", value);

    u8g2.setFont(u8g2_font_helvB18_tn);
    u8g2.drawStr(x + bx, baseline, buf);
    int16_t w = (int16_t)u8g2.getStrWidth(buf);

    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(x + bx + w + 4, baseline, "C");
    u8g2.drawCircle(x + bx + w + 6, baseline - 13, 1, U8G2_DRAW_ALL);
}

// The sensor failed: say so in plain words instead of showing a stale number.
static void no_sensor(int16_t x) {
    u8g2.drawRFrame(x + 6, 19, 23, 27, 4);
    u8g2.setFont(u8g2_font_7x14B_tf);
    u8g2.drawStr(x + 14, 38, "!");
    u8g2.drawStr(x + 36, 33, "NO DATA");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 36, 46, s_info.sensor_seen ? "CHECK SENSOR" : "NOT READ");
    footer(x, s_info.sensor_seen ? "DHT11 FAILED" : "WAIT DHT11");
}

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------
static void page_aircon(int16_t x) {
    header(x, "AIRCON", 1);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 6, 22, "SETPOINT");
    big_celsius(x, 6, 49, (int)s_info.ac.temp);

    bool on = s_info.ac.power != AC_POWER_OFF;
    if (on) {
        u8g2.drawRBox(x + 84, 18, 38, 22, 4);
        u8g2.setDrawColor(0);
    } else {
        u8g2.drawRFrame(x + 84, 18, 38, 22, 4);
    }
    u8g2.setFont(u8g2_font_7x14B_tf);
    const char* pw = on ? "ON" : "OFF";
    u8g2.drawStr(x + 84 + (38 - (int16_t)u8g2.getStrWidth(pw)) / 2, 34, pw);
    u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_5x7_tf);
    const char* mode = mode_name(s_info.ac.mode);
    u8g2.drawStr(x + 103 - (int16_t)u8g2.getStrWidth(mode) / 2, 50, mode);
    char row[26];
    snprintf(row, sizeof(row), "FAN %s", fan_name(s_info.ac.fan));
    footer(x, row);
}

static void page_room(int16_t x) {
    header(x, "ROOM", 2);

    if (!s_info.env_ok) {
        no_sensor(x);
        return;
    }

    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 6, 22, "ROOM TEMP");
    big_celsius(x, 6, 49, s_info.room_c);
    u8g2.drawVLine(x + 79, 18, 32);
    u8g2.drawStr(x + 87, 23, "RH");
    u8g2.setFont(u8g2_font_7x14B_tf);
    char rh[8];
    snprintf(rh, sizeof(rh), "%d%%", s_info.humidity);
    u8g2.drawStr(x + 85, 40, rh);
    // This is a humidity gauge, not an invented comfort classification.
    const int humidity = s_info.humidity < 0 ? 0 : s_info.humidity > 100 ? 100 : s_info.humidity;
    u8g2.drawFrame(x + 85, 46, 36, 4);
    u8g2.drawBox(x + 86, 47, (uint8_t)(34 * humidity / 100), 2);
    char row[28];
    if (s_info.ac.power != AC_POWER_OFF) {
        // The useful question is "how far from the setpoint am I".
        snprintf(row, sizeof(row), "SET %u  d%+d", (unsigned)s_info.ac.temp,
                 s_info.room_c - (int)s_info.ac.temp);
    } else {
        snprintf(row, sizeof(row), "SET %u   --", (unsigned)s_info.ac.temp);
    }
    footer(x, row);
}

static bool has_ip(const char* ip) {
    return ip && ip[0] && strcmp(ip, "0.0.0.0") != 0;
}

static void device_ip_row(int16_t x, uint8_t y) {
    char row[26]; // DEVICE IP and a full IPv4 address fit in 125 pixels at 5x7.
    const char* ip = s_info.wifi_connected && has_ip(s_info.ip) ? s_info.ip : "--";
    snprintf(row, sizeof(row), "DEVICE IP %.15s", ip);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 2, y, row);
}

static void page_link(int16_t x) {
    header(x, "LINK", 3);

    u8g2.setFont(u8g2_font_5x7_tf);
    char row[32];

    snprintf(row, sizeof(row), "NETWORK  %s", s_info.net_state ? s_info.net_state : "?");
    u8g2.drawStr(x + 4, 23, row);

    device_ip_row(x, 35);

    // The heartbeat is the interesting one: WiFi can be fine while the bot
    // service that makes the decisions is gone.
    snprintf(row, sizeof(row), "HEARTBEAT %s", s_info.service_alive ? "OK" : "LOST");
    u8g2.drawStr(x + 4, 48, row);

    uint32_t s = s_info.uptime_s;
    snprintf(row, sizeof(row), "up %lud %02lu:%02lu", (unsigned long)(s / 86400UL),
             (unsigned long)((s / 3600UL) % 24UL), (unsigned long)((s / 60UL) % 60UL));
    footer(x, row);
}

// Which build is this? The one question the unit otherwise cannot answer: the
// LINK page shows live state and NVS holds the remembered AC state, but neither
// names the firmware. Values come from version.h (git revision injected at build
// time), so a reflashed board is identifiable by looking at it -- no cable.
static void page_fw(int16_t x) {
    header(x, "FIRMWARE", 4);
    u8g2.setFont(u8g2_font_5x7_tf);

    char row[32];
    snprintf(row, sizeof(row), "%s / OLED UI3", FW_TAG);
    u8g2.drawStr(x + 4, 23, row);
    u8g2.drawStr(x + 4, 35, FW_GIT_HASH);

    snprintf(row, sizeof(row), "built %s", __DATE__);
    u8g2.drawStr(x + 4, 48, row);

    snprintf(row, sizeof(row), "%s", __TIME__);
    footer(x, row);
}

// ---------------------------------------------------------------------------
// Change detection: redraw on data change, not every loop().
// ---------------------------------------------------------------------------
static void diagnostic_row(uint8_t y, const char* text) {
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(4, y, text);
}

static void age_row(uint8_t y, const char* label, uint32_t then) {
    char row[32];
    snprintf(row, sizeof(row), "%s %lus", label,
             (unsigned long)((uint32_t)(s_info.snapshot_ms - then) / 1000));
    diagnostic_row(y, row);
}

// Leave room for both ends: SSIDs often differ by suffix, and a broker's
// domain can matter as much as its first label. The 5x7 row fits 24 columns.
static void network_name_row(uint8_t y, const char* name) {
    if (!name || !*name) name = "--";
    const size_t length = strlen(name);
    if (length <= 24) {
        diagnostic_row(y, name);
        return;
    }
    char row[25];
    snprintf(row, sizeof(row), "%.13s...%.8s", name, name + length - 8);
    diagnostic_row(y, row);
}

static void ssid_row(uint8_t y, const char* ssid) {
    if (!ssid) ssid = "";
    for (const char* p = ssid; *p; ++p) {
        if ((uint8_t)*p >= 32 && (uint8_t)*p <= 126) continue;
        // drawStr uses single-byte glyphs. Identify a non-ASCII network by
        // its actual SSID bytes rather than drawing UTF-8 as unrelated glyphs.
        static const char digits[] = "0123456789ABCDEF";
        char hex[sizeof("HEX: ") + 2 * 32] = "HEX: ";
        char* out = hex + sizeof("HEX: ") - 1;
        for (size_t i = 0; i < 32 && ssid[i]; ++i) {
            const uint8_t byte = (uint8_t)ssid[i];
            *out++ = digits[byte >> 4];
            *out++ = digits[byte & 15];
        }
        *out = '\0';
        network_name_row(y, hex);
        return;
    }
    network_name_row(y, ssid);
}

static void wifi_diagnostic() {
    const bool online = s_info.wifi_connected;
    diagnostic_row(21, online ? "WIFI UP  LIVE SSID" : "WIFI DOWN  SAVED SSID");
    ssid_row(31, online ? s_info.connected_ssid : s_info.saved_ssid);
    char row[32];
    if (online && s_info.rssi_dbm) {
        snprintf(row, sizeof(row), "RSSI %ld dBm", (long)s_info.rssi_dbm);
        diagnostic_row(41, row);
    } else {
        diagnostic_row(41, "RSSI --");
    }
    device_ip_row(0, 51);
    snprintf(row, sizeof(row), "UP %lus", (unsigned long)s_info.uptime_s);
    footer(0, row);
}

// PubSubClient::state(): negative values are client/transport failures;
// positive values are the broker's CONNACK return codes.
static const char* mqtt_error_name(int code) {
    switch (code) {
    case -4:
        return "TIMEOUT";
    case -3:
        return "LINK LOST";
    case -2:
        return "CONNECT FAIL";
    case -1:
        return "DISCONNECTED";
    case 1:
        return "BAD PROTOCOL";
    case 2:
        return "BAD CLIENT ID";
    case 3:
        return "UNAVAILABLE";
    case 4:
        return "CREDENTIALS";
    case 5:
        return "UNAUTHORIZED";
    default:
        return "?";
    }
}

static void mqtt_diagnostic() {
    diagnostic_row(21, "BROKER");
    network_name_row(31, s_info.mqtt_host);
    char port[6] = "--";
    if (s_info.mqtt_port) snprintf(port, sizeof(port), "%u", (unsigned)s_info.mqtt_port);
    char row[40];
    snprintf(row, sizeof(row), "MQTT %s  PORT %s", s_info.mqtt_connected ? "UP" : "DOWN", port);
    diagnostic_row(41, row);
    if (s_info.mqtt_last_error) {
        snprintf(row, sizeof(row), "LAST ERR %d %s", s_info.mqtt_last_error,
                 mqtt_error_name(s_info.mqtt_last_error));
        diagnostic_row(51, row);
    } else {
        diagnostic_row(51, "LAST ERR NONE");
    }
    footer(0, "READ ONLY");
}

static void render_diagnostic() {
    static const char* const titles[] = {"WIFI",   "MQTT",     "HEARTBEAT",
                                         "SENSOR", "FAILSAFE", "BOOT/FW"};
    static_assert(sizeof(titles) / sizeof(titles[0]) == UiNavigation::diagnostic_count,
                  "Navigation must reach every diagnostic");
    header(0, titles[s_nav.detail], 0);
    char row[40];
    switch (s_nav.detail) {
    case 0:
        wifi_diagnostic();
        break;
    case 1:
        mqtt_diagnostic();
        break;
    case 2:
        diagnostic_row(23, !s_info.heartbeat_seen ? "NOT RECEIVED"
                           : s_info.service_alive ? "ALIVE"
                                                  : "EXPIRED");
        if (s_info.heartbeat_seen)
            age_row(35, "LAST", s_info.heartbeat_last_ms);
        else
            diagnostic_row(35, "LAST --");
        snprintf(row, sizeof(row), "TIMEOUT %lus", (unsigned long)(SERVICE_HB_TIMEOUT_MS / 1000));
        diagnostic_row(48, row);
        footer(0, "ARRIVAL AGE");
        break;
    case 3:
        diagnostic_row(23, !s_info.sensor_seen ? "NOT READ"
                           : s_info.env_ok     ? "READ OK"
                                               : "READ FAILED");
        if (s_info.sensor_seen)
            age_row(35, "ATTEMPT", s_info.sensor_last_ms);
        else
            diagnostic_row(35, "ATTEMPT --");
        if (s_info.sensor_good_seen)
            age_row(48, "LAST GOOD", s_info.sensor_good_ms);
        else
            diagnostic_row(48, "LAST GOOD --");
        footer(0, "DHT11");
        break;
    case 4:
        if (s_info.local_control) {
            diagnostic_row(23, "LOCAL CONTROL");
            diagnostic_row(35, "SERVICE OFF PAUSED");
            diagnostic_row(48, "REMOTE MANUAL ONLY");
            footer(0, "WATCHDOG ON");
            break;
        }
        diagnostic_row(23, s_info.failsafe         ? "TRIPPED"
                           : s_info.failsafe_armed ? "ARMED"
                                                   : "UNARMED");
        diagnostic_row(35, !s_info.failsafe_armed                          ? "NO CONTACT"
                           : s_info.mqtt_connected && s_info.service_alive ? "CONTACT OK"
                                                                           : "CONTACT LOST");
        if (s_info.failsafe_armed)
            age_row(48, "LAST", s_info.last_contact_ms);
        else
            diagnostic_row(48, "LAST --");
        snprintf(row, sizeof(row), "OFF %lus", (unsigned long)(LINK_LOST_OFF_MS / 1000));
        footer(0, row);
        break;
    case 5:
        snprintf(row, sizeof(row), "%u %s", s_info.boot_count,
                 s_info.boot_reason ? s_info.boot_reason : "?");
        diagnostic_row(23, row);
        diagnostic_row(35, FW_GIT_HASH);
        diagnostic_row(48, __DATE__);
        footer(0, __TIME__);
        break;
    }
}

static void menu_rows(const char* const* items, uint8_t count) {
    const uint8_t start = s_nav.selection < 2 ? 0 : s_nav.selection - 1;
    for (uint8_t line = 0; line < 3 && start + line < count; ++line) {
        char row[26];
        snprintf(row, sizeof(row), "%c %.22s", s_nav.selection == start + line ? '>' : ' ',
                 items[start + line]);
        diagnostic_row(24 + 12 * line, row);
    }
    footer(0, "OK SELECT");
}

static void render_menu() {
    char row[40];
    switch (s_nav.screen) {
    case UiScreen::menu: {
        header(0, "MENU", 0);
        static const char* const items[] = {"Control", "Network", "Diagnostics", "Resume remote",
                                            "Factory reset"};
        menu_rows(items, 5);
        break;
    }
    case UiScreen::control: {
        header(0, "CONTROL", 0);
        static const char* const items[] = {"Power", "Temperature", "Mode", "Fan", "Back"};
        menu_rows(items, 5);
        break;
    }
    case UiScreen::network: {
        header(0, "NETWORK", 0);
        const char* items[] = {
            "AP info", s_info.portal_active || s_info.portal_starting ? "Close AP" : "Open AP",
            "Reconnect", "Back"};
        menu_rows(items, 4);
        if (s_info.notice && s_info.notice[0]) footer(0, s_info.notice);
        break;
    }
    case UiScreen::ap_info:
        header(0, "AP INFO", 0);
        diagnostic_row(21, WIFI_PORTAL_AP_NAME);
        diagnostic_row(31, "PW " WIFI_PORTAL_AP_PASS);
        diagnostic_row(41, "http://192.168.4.1");
        if (s_info.portal_starting)
            snprintf(row, sizeof(row), "AP STARTING");
        else if (s_info.portal_active && s_info.portal_persistent)
            snprintf(row, sizeof(row), "AP OPEN: MANUAL");
        else if (s_info.portal_active)
            snprintf(row, sizeof(row), "AP OPEN %us", s_info.portal_seconds);
        else
            snprintf(row, sizeof(row), "AP CLOSED");
        diagnostic_row(51, row);
        diagnostic_row(63, s_info.portal_active || s_info.portal_starting ? "OK BACK  HOLD CLOSE"
                                                                          : "OK BACK  HOLD BACK");
        break;
    case UiScreen::edit: {
        static const char* const fields[] = {"POWER", "TEMPERATURE", "MODE", "FAN"};
        header(0, fields[s_nav.selection], 0);
        if (s_nav.selection == 0)
            snprintf(row, sizeof(row), "%s", s_nav.draft.power ? "ON" : "OFF");
        else if (s_nav.selection == 1)
            snprintf(row, sizeof(row), "%u C", (unsigned)s_nav.draft.temp);
        else
            snprintf(row, sizeof(row), "%s",
                     s_nav.selection == 2 ? mode_name(s_nav.draft.mode)
                                          : fan_name(s_nav.draft.fan));
        diagnostic_row(31, row);
        diagnostic_row(47, "LEFT -       RIGHT +");
        diagnostic_row(63, "OK SAVE  HOLD CANCEL");
        break;
    }
    default:
        header(0,
               s_nav.screen == UiScreen::confirm_local    ? "TAKE LOCAL?"
               : s_nav.screen == UiScreen::confirm_remote ? "REMOTE?"
                                                          : "FACTORY RESET?",
               0);
        diagnostic_row(23, s_nav.screen == UiScreen::confirm_factory ? "ERASE ALL SETTINGS"
                           : s_nav.screen == UiScreen::confirm_local ? "PAUSE SERVICE GUARD"
                                                                     : "NEEDS WIFI/MQTT/HB");
        diagnostic_row(35, s_nav.confirm_yes ? "  CANCEL" : "> CANCEL");
        diagnostic_row(48, s_nav.confirm_yes ? "> CONFIRM" : "  CONFIRM");
        diagnostic_row(63, "ARROWS CHOOSE  OK GO");
        break;
    }
}

static void mix_hash(uint32_t& h, uint32_t v) {
    h = (h ^ v) * 16777619u;
}

static void mix_string(uint32_t& h, const char* text) {
    for (const char* p = text; p && *p; ++p)
        mix_hash(h, (uint8_t)*p);
    mix_hash(h, 0); // distinguish adjacent fields with the same concatenated text
}

static uint32_t fingerprint(const DisplayInfo& i) {
    uint32_t h = 2166136261u;
    mix_hash(h, i.ac.power);
    mix_hash(h, i.ac.mode);
    mix_hash(h, i.ac.temp);
    mix_hash(h, i.ac.fan);
    mix_hash(h, i.env_ok ? 1u : 0u);
    mix_hash(h, (uint32_t)i.room_c);
    mix_hash(h, (uint32_t)i.humidity);
    mix_hash(h, i.service_alive ? 1u : 0u);
    mix_hash(h, i.failsafe ? 1u : 0u);
    mix_hash(h, i.uptime_s / 60u); // minute resolution: no 1 Hz churn
    mix_hash(h, i.wifi_connected);
    mix_hash(h, i.mqtt_connected);
    mix_hash(h, (uint32_t)i.rssi_dbm);
    mix_hash(h, i.mqtt_port);
    mix_hash(h, (uint32_t)i.mqtt_last_error);
    mix_string(h, i.saved_ssid);
    mix_string(h, i.connected_ssid);
    mix_string(h, i.mqtt_host);
    mix_hash(h, i.heartbeat_seen);
    mix_hash(h, i.heartbeat_last_ms);
    mix_hash(h, i.sensor_seen);
    mix_hash(h, i.sensor_last_ms);
    mix_hash(h, i.sensor_good_seen);
    mix_hash(h, i.sensor_good_ms);
    mix_hash(h, i.failsafe_armed);
    mix_hash(h, i.last_contact_ms);
    mix_hash(h, i.boot_count);
    mix_hash(h, i.local_control);
    mix_hash(h, i.portal_active);
    mix_hash(h, i.portal_starting);
    mix_hash(h, i.portal_persistent);
    mix_hash(h, i.portal_seconds);
    if (s_nav.screen == UiScreen::diagnostics) mix_hash(h, i.snapshot_ms / 1000u);
    mix_string(h, i.notice);
    mix_string(h, i.boot_reason);
    mix_string(h, i.net_state);
    mix_string(h, i.ip);
    return h;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
// I2C bring-up
// ---------------------------------------------------------------------------
//: A *soft* reset -- esptool's RTS pulse, the reset button, an OTA reboot --
//: can land in the middle of an OLED transfer and leave the slave pulling a
//: line low; every later transaction then times out and the board looks dead
//: after a reflash. Clock the bus out by hand *before* Wire owns the pins:
//: nine SCL pulses walk a slave through a stuck bit, then a STOP returns the
//: bus to idle. Costs ~100 us on a healthy bus.
static void i2c_bus_recover() {
    pinMode(PIN_OLED_SDA, INPUT_PULLUP);
    pinMode(PIN_OLED_SCL, INPUT_PULLUP);
    delayMicroseconds(20);
    if (digitalRead(PIN_OLED_SDA) == HIGH && digitalRead(PIN_OLED_SCL) == HIGH) {
        return; // idle, leave it be
    }

    pinMode(PIN_OLED_SCL, OUTPUT_OPEN_DRAIN);
    for (int i = 0; i < 9; ++i) {
        digitalWrite(PIN_OLED_SCL, LOW);
        delayMicroseconds(5);
        digitalWrite(PIN_OLED_SCL, HIGH);
        delayMicroseconds(5);
    }

    // STOP: SDA rises while SCL is high.
    pinMode(PIN_OLED_SDA, OUTPUT_OPEN_DRAIN);
    digitalWrite(PIN_OLED_SDA, LOW);
    delayMicroseconds(5);
    digitalWrite(PIN_OLED_SCL, HIGH);
    delayMicroseconds(5);
    digitalWrite(PIN_OLED_SDA, HIGH);
    delayMicroseconds(5);

    pinMode(PIN_OLED_SDA, INPUT_PULLUP);
    pinMode(PIN_OLED_SCL, INPUT_PULLUP);
    Serial.println("[oled] i2c bus was stuck -> clocked it out");
}

//: Is anything answering at the usual addresses? The display is optional: a
//: loose cable, an unpowered module or no module at all must not stop the
//: gateway, so a silent bus disables the screen rather than letting u8g2 burn
//: seconds of timeouts on every frame.
static bool oled_probe() {
    const uint8_t candidates[2] = {0x3C, 0x3D};
    for (uint8_t a : candidates) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
            s_addr = a;
            return true;
        }
    }
    return false;
}

void display_begin() {
    i2c_bus_recover();
    Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
    Wire.setTimeOut(OLED_I2C_TIMEOUT_MS);

    if (!oled_probe()) {
        Serial.println("[oled] no display answering -> running headless");
        return;
    }
    Serial.printf("[oled] using 0x%02X\n", s_addr);

    u8g2.setI2CAddress(s_addr << 1); // U8g2 wants the 8-bit address
    u8g2.begin();
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.clearBuffer();
    u8g2.drawStr(0, 12, "AC Gateway booting");
    u8g2.sendBuffer();

    s_ok = true;
    s_nav.reset(millis());
}

void display_lines(const char* l1, const char* l2, const char* l3, const char* l4) {
    if (!s_ok) return;

    // Manual mode: boot chatter and the self-test own the screen until the
    // pager is handed data again.
    s_manual = true;
    u8g2.clearBuffer();
    u8g2.drawBox(0, 0, W, HEADER_H);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(4, 9, l1);
    u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(4, 29, l2);
    u8g2.drawHLine(4, 35, W - 8);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(4, 47, l3);
    u8g2.drawStr(4, 60, l4);
    u8g2.sendBuffer();
}

void display_show_ac(const AcState& s, const char* net_state, const char* ip) {
    DisplayInfo info;
    info.ac = s;
    info.net_state = net_state;
    info.ip = ip;
    info.wifi_connected = has_ip(ip);
    display_show_info(info);
}

void display_show_info(const DisplayInfo& info) {
    s_info = info;
    const UiScreen previous_screen = s_nav.screen;
    s_nav.set_context(info.ac, info.local_control, info.portal_active || info.portal_starting,
                      info.wifi_connected);
    if (previous_screen != s_nav.screen) s_dirty = true;
    if (s_manual) {
        s_dirty = true;
        s_anim = 0;
        s_nav.restart_timer(millis());
    }
    s_manual = false;

    uint32_t fp = fingerprint(info);
    if (fp != s_fp) {
        s_fp = fp;
        s_dirty = true;
    }
}

void display_navigate(UiEvent event) {
    if (!s_ok || s_manual) return;
    s_nav.handle(event, millis());
    s_anim = 0;
    s_dirty = true;
}

UiAction display_take_action(AcState& requested) {
    return s_nav.take_action(requested);
}

void display_request_factory_confirmation() {
    s_nav.request_factory_confirmation(millis());
    s_anim = 0;
    s_dirty = true;
}

void display_request_ap_info() {
    s_nav.request_ap_info(millis());
    s_anim = 0;
    s_dirty = true;
}

// Prevent outgoing footer text or decorations bleeding into the incoming page.
static void render_page(uint8_t page, int16_t x) {
    const int16_t left = x < 0 ? 0 : x;
    const int16_t right = x + W > W ? W : x + W;
    if (left >= right) return;
    u8g2.setClipWindow(left, 0, right, H);
    s_pages[page](x);
    u8g2.setMaxClipWindow();
}

void display_tick() {
    if (!s_ok || s_manual) return;

    uint32_t now = millis();

    // Time to move on?
    const uint8_t previous = s_nav.page;
    if (s_anim == 0 && s_nav.tick(now)) {
        s_from = previous;
        s_anim = DISPLAY_ANIM_FRAMES;
    }

    if (s_anim == 0 && !s_dirty) return;
    if ((uint32_t)(now - s_lastFrame) < DISPLAY_FRAME_MS) return;
    s_lastFrame = now;

    if (s_anim > 0) {
        s_anim--;
        uint16_t done = (uint16_t)(DISPLAY_ANIM_FRAMES - s_anim);
        int16_t off = (int16_t)((uint32_t)done * W / DISPLAY_ANIM_FRAMES);

        u8g2.clearBuffer();
        render_page(s_from, (int16_t)(-off));
        render_page(s_nav.page, (int16_t)(W - off));
        u8g2.sendBuffer();
        if (s_anim == 0) s_dirty = false;
        return;
    }

    s_dirty = false;
    u8g2.clearBuffer();
    if (s_nav.screen == UiScreen::diagnostics)
        render_diagnostic();
    else if (s_nav.screen == UiScreen::overview)
        render_page(s_nav.page, 0);
    else
        render_menu();
    if (s_info.notice && s_info.notice[0] &&
        (s_nav.screen == UiScreen::menu || s_nav.screen == UiScreen::network ||
         s_nav.screen == UiScreen::control || s_nav.screen == UiScreen::ap_info ||
         s_nav.screen == UiScreen::overview)) {
        const bool overview = s_nav.screen == UiScreen::overview;
        char notice[25];
        snprintf(notice, sizeof(notice), "%.*s", overview ? 14 : 24, s_info.notice);
        u8g2.setDrawColor(0);
        // The overview's right footer owns AUTO/HOLD and the page markers.
        u8g2.drawBox(0, 55, overview ? 76 : W, 9);
        u8g2.setDrawColor(1);
        diagnostic_row(63, notice);
    }
    u8g2.sendBuffer();
}

uint8_t display_address() {
    return s_addr;
}

void display_test_patterns() {
    if (!s_ok) return;
    s_manual = true;

    // 1) all pixels on
    u8g2.clearBuffer();
    u8g2.drawBox(0, 0, 128, 64);
    u8g2.sendBuffer();
    delay(700);

    // 2) all off
    u8g2.clearBuffer();
    u8g2.sendBuffer();
    delay(400);

    // 3) border + diagonals + label
    u8g2.clearBuffer();
    u8g2.drawFrame(0, 0, 128, 64);
    u8g2.drawLine(0, 0, 127, 63);
    u8g2.drawLine(127, 0, 0, 63);
    u8g2.drawStr(2, 12, "OLED OK");
    u8g2.sendBuffer();
    delay(700);

    // 4) text sample (checks font rendering / no garbling)
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(0, 12, "SELFTEST");
    u8g2.drawStr(0, 26, "1234567890");
    u8g2.drawStr(0, 40, "PWR COOL 24C");
    u8g2.drawStr(0, 54, "ABCDEFGHIJ");
    u8g2.sendBuffer();
    delay(500);
}
