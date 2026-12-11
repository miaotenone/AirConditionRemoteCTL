#include "display.h"
#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <stdio.h>
#include <string.h>
#include "pins.h"
#include "config.h"
#include "version.h"
#include "home_font.h"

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
static const uint8_t NETWORK_PAGE = 2; // index in s_pages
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
    static const char* const t[] = {"自动", "制冷", "除湿", "送风", "制热"};
    return (m <= AC_MODE_HEAT) ? t[m] : "?";
}

static const char* fan_name(uint8_t f) {
    static const char* const t[] = {"自动风", "低风", "中风", "高风"};
    return (f <= AC_FAN_HIGH) ? t[f] : "?";
}

// A common chrome keeps status and navigation in the same place on every page.
// Protection takes priority over the connection badge, never over control logic.
static void home_text(int16_t x, uint8_t baseline, const char* text) {
    u8g2.setFont(home_font);
    u8g2.drawUTF8(x, baseline, text);
}

static const char* status_badge() {
    return s_info.local_control   ? "LOCAL"
           : s_info.failsafe      ? "SAFE OFF"
           : s_info.service_alive ? "SVC OK"
                                  : "NO HB";
}

static void title_bar(int16_t x, const char* title, bool chinese) {
    u8g2.setDrawColor(1);
    u8g2.drawBox(x, 0, W, chinese ? 13 : HEADER_H);
    u8g2.setDrawColor(0);
    if (chinese) home_text(x + 4, 11, title);
    u8g2.setFont(u8g2_font_5x7_tf);
    if (!chinese) u8g2.drawStr(x + 4, 9, title);
    if (chinese && s_info.local_control) {
        home_text(x + (s_info.remote_pending ? 88 : 100), 11,
                  s_info.remote_pending ? "待交还" : "本地");
    } else {
        const char* badge = status_badge();
        u8g2.drawStr(x + W - 4 - (int16_t)u8g2.getStrWidth(badge), 9, badge);
    }
    u8g2.setDrawColor(1);
}

static void header(int16_t x, const char* title, uint8_t page) {
    if (page == 0) { // Diagnostic pages keep their own footer and detail index.
        title_bar(x, title, false);
        u8g2.drawHLine(x + 4, 54, W - 8);
        u8g2.setFont(u8g2_font_5x7_tf);
        u8g2.drawStr(x + 76, 63, "DIAG");
        char index[8];
        snprintf(index, sizeof(index), "%u/%u", (unsigned)s_nav.detail + 1,
                 (unsigned)UiNavigation::diagnostic_count);
        u8g2.drawStr(x + 110, 63, index);
        return;
    }
    u8g2.drawBox(x, 0, W, 13);
    u8g2.setDrawColor(0);
    home_text(x + 4, 11, title);
    // The network slide already shows each link in its body.
    const char* badge = nullptr;
    if (s_info.local_control)
        badge = s_info.remote_pending ? "等待交还" : "本地控制";
    else if (s_info.failsafe)
        badge = "保护关机";
    else if (page != NETWORK_PAGE + 1)
        badge = !s_info.wifi_connected   ? "无线未连"
                : !s_info.mqtt_connected ? "服务待连"
                : s_info.service_alive   ? nullptr
                : s_info.heartbeat_seen  ? "心跳超时"
                                         : "未收心跳";
    if (badge) home_text(x + 76, 11, badge);
    u8g2.setDrawColor(1);
}

static void footer(int16_t x, const char* text) {
    // Reserve the right side for the diagnostic detail index.
    char short_text[15];
    snprintf(short_text, sizeof(short_text), "%.14s", text);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 4, 63, short_text);
}

// A big setpoint followed by a Celsius suffix.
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

// Some validation messages have several variants for the same input field.
// Match their stable prefixes so the small notice area can name the field.
static const char* overview_notice(const char* notice) {
    if (!notice || !*notice) return nullptr;
    static const struct {
        const char* prefix;
        const char* label;
        bool local_feedback = false; // main.cpp clears these after six seconds
    } messages[] = {
        {"NVS FAILED: NOT SAVED", "状态未保存", true},
        {"NVS FAILED: MODE KEPT", "控制权切换失败", true},
        {"NVS FAILED: LOCAL", "读取设置失败", true},
        {"NEED WIFI/MQTT/HB", "远程尚未就绪", true},
        {"LOCAL: SERVICE PAUSED", "失联保护暂停", true},
        {"REMOTE CONTROL", "已恢复远程", true},
        {"IR BRAND SAVING", "正在保存厂商", true},
        {"IR BRAND SAVED", "厂商已保存", true},
        {"IR BRAND NOT SAVED", "厂商保存失败", true},
        {"Setup AP open", "热点已开启"},
        {"Setup AP closed", "热点已关闭"},
        {"Setup AP failed", "热点启动失败"},
        {"Portal allocation failed", "热点内存不足"},
        {"Network worker allocation failed", "网络启动失败"},
        {"Factory reset; restarting", "已重置将重启"},
        {"Factory reset failed", "重置失败"},
        {"Testing WiFi", "正在测试网络"},
        {"WiFi tested and saved", "网络已保存"},
        {"WiFi authentication timed out", "认证超时"},
        {"WiFi handshake timed out", "握手超时"},
        {"WiFi authentication failed", "认证失败"},
        {"WiFi not found", "未找到网络"},
        {"WiFi failed", "连接失败"},
        {"Settings saved", "设置已保存"},
        {"Configuration write failed", "设置保存失败"},
        {"Configuration worker not ready", "设置尚未就绪"},
        {"Configuration contains NUL", "设置字符无效"},
        {"Stored configuration field too long", "设置字段过长"},
        {"Invalid request identifier", "请求编号无效"},
        {"SSID must", "网络名无效"},
        {"WiFi password", "无线密码无效"},
        {"64-byte WiFi password", "无线密码无效"},
        {"MQTT host", "服务地址无效"},
        {"MQTT user", "用户名无效"},
        {"MQTT password", "服务密码无效"},
        {"MQTT port", "端口无效"},
        {"Topic prefix", "主题前缀无效"},
        {"Device name", "设备名无效"},
        {"Brand must", "厂商代码无效"},
    };
    const bool network_page = s_nav.page == NETWORK_PAGE;
    for (const auto& entry : messages) {
        if (strncmp(notice, entry.prefix, strlen(entry.prefix)) == 0)
            return network_page || entry.local_feedback ? entry.label : nullptr;
    }
    return network_page ? "有新通知" : nullptr;
}

static void overview_footer() {
    u8g2.drawHLine(2, 52, W - 4);
    const char* notice = overview_notice(s_info.notice);
    if (notice) {
        home_text(2, 63, notice);
        if (s_nav.automatic) {
            for (int i = 0; i < 4; ++i)
                u8g2.drawBox(90 + 2 * i, 55 + i, 2, 8 - 2 * i);
        } else {
            u8g2.drawBox(90, 55, 2, 8);
            u8g2.drawBox(95, 55, 2, 8);
        }
    } else {
        home_text(2, 63, s_nav.automatic ? "OK 暂停" : "OK 继续");
    }
    for (uint8_t dot = 0; dot < PAGE_COUNT; ++dot) {
        const int dx = 102 + dot * 7;
        if (dot == s_nav.page)
            u8g2.drawBox(dx, 58, 4, 4);
        else
            u8g2.drawFrame(dx, 58, 4, 4);
    }
}

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------

static void remote_requirements(int16_t x, uint8_t y) {
    home_text(x, y, "需");
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(x + 16, y, "WiFi/MQTT/HB");
}

// main.cpp expires local feedback after six seconds. The network worker keeps
// its last message indefinitely, so it must not replace dashboard navigation.
static bool local_notice_line(int16_t x, uint8_t y) {
    const char* notice = s_info.notice;
    if (!notice || !*notice) return false;
    if (strcmp(notice, "NEED WIFI/MQTT/HB") == 0) {
        remote_requirements(x, y);
        return true;
    }
    if (strcmp(notice, "NVS FAILED: NOT SAVED") == 0) {
        u8g2.setFont(u8g2_font_5x7_tf);
        u8g2.drawStr(x, y, notice);
        return true;
    }
    static const struct {
        const char* message;
        const char* label;
    } feedback[] = {
        {"NVS FAILED: MODE KEPT", "保存失败 控制权未变"},
        {"NVS FAILED: LOCAL", "读取失败 本地控制"},
        {"LOCAL: SERVICE PAUSED", "已接管 失联保护暂停"},
        {"REMOTE CONTROL", "已恢复远程"},
        {"IR BRAND SAVED", "厂商已保存"},
        {"IR BRAND NOT SAVED", "厂商保存失败"},
    };
    for (const auto& entry : feedback) {
        if (strcmp(notice, entry.message) == 0) {
            home_text(x, y, entry.label);
            return true;
        }
    }
    return false;
}

static void notice_line(int16_t x, uint8_t y) {
    if (local_notice_line(x, y)) return;
    const char* notice = s_info.notice;
    char line[25];
    if (strlen(notice) > 24)
        snprintf(line, sizeof(line), "%.21s...", notice);
    else
        snprintf(line, sizeof(line), "%s", notice);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x, y, line);
}

// A digit occupies 18 x 25 pixels. Each three-pixel stroke tapers at the ends
// so adjacent segments stay distinct on the physical monochrome display.
static void thermostat_digit(uint8_t x, uint8_t y, uint8_t segments) {
    // Clockwise from the top, followed by the middle bar.
    static const struct {
        uint8_t x, y;
        bool vertical;
    } strokes[] = {{2, 0, false}, {15, 2, true}, {15, 13, true}, {2, 22, false},
                   {0, 13, true}, {0, 2, true},  {2, 11, false}};
    for (const auto& stroke : strokes) {
        if (segments & 1) {
            const int sx = x + stroke.x, sy = y + stroke.y;
            if (stroke.vertical) {
                u8g2.drawBox(sx, sy + 1, 3, 8);
                u8g2.drawVLine(sx + 1, sy, 10);
            } else {
                u8g2.drawBox(sx + 1, sy, 12, 3);
                u8g2.drawHLine(sx, sy + 1, 14);
            }
        }
        segments >>= 1;
    }
}

static void thermostat_setpoint(uint8_t x, uint8_t y) {
    static const uint8_t digits[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    const unsigned value = s_info.ac.temp;
    // An invalid shadow cannot be mistaken for a valid two-digit setting.
    const bool valid = value >= AC_TEMP_MIN && value <= AC_TEMP_MAX;
    thermostat_digit(x, y, valid ? digits[value / 10] : 0x40);
    thermostat_digit(x + 21, y, valid ? digits[value % 10] : 0x40);
    u8g2.drawCircle(x + 43, y + 3, 2, U8G2_DRAW_ALL);
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(x + 47, y + 9, "C");
}

static void thermostat_header(const char* label) {
    home_text(2, 11, label);
    const int owner_x = s_info.local_control && !s_info.remote_pending ? 102 : 62;
    if (s_info.remote_pending) {
        home_text(91, 11, "待交还");
    } else if (!s_info.local_control) {
        const bool healthy = s_info.mqtt_connected && s_info.service_alive;
        const char* status = s_info.failsafe          ? "保护"
                             : !s_info.wifi_connected ? "离线"
                             : healthy                ? "在线"
                                                      : "待服务";
        home_text(91, 11, status);
    }
    home_text(owner_x, 11, s_info.local_control ? "本地" : "远程");
    const int power_x = owner_x - 28;
    if (s_info.ac.power)
        u8g2.drawDisc(power_x - 5, 6, 2, U8G2_DRAW_ALL);
    else
        u8g2.drawCircle(power_x - 5, 6, 2, U8G2_DRAW_ALL);
    home_text(power_x, 11, s_info.ac.power ? "已开" : "已关");
}

static void dashboard_reading(uint8_t y, const char* label, int value, char unit) {
    home_text(70, y, label);
    char reading[12] = "--";
    if (s_info.env_ok) {
        if (value < -999)
            snprintf(reading, sizeof(reading), "<-999%c", unit);
        else if (value > 9999)
            snprintf(reading, sizeof(reading), ">9999%c", unit);
        else
            snprintf(reading, sizeof(reading), "%d%c", value, unit);
    }
    u8g2.setFont(strlen(reading) > 5 ? u8g2_font_5x7_tf : u8g2_font_6x12_tf);
    u8g2.drawStr(W - 2 - u8g2.getStrWidth(reading), y, reading);
}

static void dashboard() {
    const bool portal = s_info.portal_active || s_info.portal_starting;
    thermostat_header("设温");
    thermostat_setpoint(4, 14);
    if (portal) {
        u8g2.drawFrame(44, 25, 26, 14);
        home_text(45, 36, "热点");
    }
    dashboard_reading(24, "室温", s_info.room_c, 'C');
    dashboard_reading(38, "湿度", s_info.humidity, '%');
    if (!local_notice_line(2, 50)) {
        home_text(2, 50, "OK进入");
        home_text(portal ? 54 : 78, 50, portal ? "长按工具配网" : "长按工具");
    }

    static const char* const tabs[] = {"轮播", "调试", "控制"};
    for (uint8_t i = 0; i < 3; ++i) {
        const int x = 1 + 43 * i;
        if (i == s_nav.home_selection) {
            u8g2.drawRBox(x, 52, 40, 12, 3);
            u8g2.setDrawColor(0);
        }
        home_text(x + 8, 62, tabs[i]);
        u8g2.setDrawColor(1);
    }
}

static void thermostat_control() {
    thermostat_header(mode_name(s_info.ac.mode));
    const int y = 14;
    thermostat_setpoint(38, y);
    u8g2.drawBox(8, y + 12, 11, 2);
    u8g2.drawBox(108, y + 12, 11, 2);
    u8g2.drawBox(113, y + 7, 2, 12);
    if (!local_notice_line(2, 50)) home_text(19, 50, "长按左/右换模式");
    home_text(2, 62, "OK 开关");
    home_text(62, 62, "长按OK交还");
}

static void page_aircon(int16_t x) {
    header(x, "空调", 1);
    home_text(x + 4, 25, "设温");
    big_celsius(x, 4, 49, s_info.ac.temp);
    u8g2.drawVLine(x + 66, 17, 31);
    home_text(x + 77, 24, s_info.ac.power == AC_POWER_OFF ? "已关" : "已开");
    home_text(x + 77, 37, mode_name(s_info.ac.mode));
    home_text(x + 77, 50, fan_name(s_info.ac.fan));
}

static void confirmation() {
    const bool remote = s_nav.screen == UiScreen::confirm_remote;
    const bool factory = s_nav.screen == UiScreen::confirm_factory;
    title_bar(0, remote ? "恢复远程?" : factory ? "恢复出厂?" : "本地接管?", true);
    if (remote)
        remote_requirements(4, 28);
    else
        home_text(4, 28, factory ? "清除所有设置" : "将暂停服务失联保护");
    u8g2.drawBox(s_nav.confirm_yes ? 66 : 4, 33, 58, 16);
    u8g2.setDrawColor(s_nav.confirm_yes ? 1 : 0);
    home_text(21, 46, "取消");
    u8g2.setDrawColor(s_nav.confirm_yes ? 0 : 1);
    home_text(83, 46, "确认");
    u8g2.setDrawColor(1);
    home_text(4, 62, "左右选择  OK 确认");
}

static void page_room(int16_t x) {
    header(x, "环境", 2);
    if (!s_info.env_ok) {
        home_text(x + 4, 37, s_info.sensor_seen ? "传感器读取失败" : "等待首次采样");
        return;
    }
    char value[20];
    home_text(x + 4, 25, "室温");
    u8g2.setFont(u8g2_font_7x14B_tf);
    snprintf(value, sizeof(value), "%d C", s_info.room_c);
    u8g2.drawStr(x + 33, 25, value);
    home_text(x + 4, 38, "湿度");
    u8g2.setFont(u8g2_font_7x14B_tf);
    snprintf(value, sizeof(value), "%d%%", s_info.humidity);
    u8g2.drawStr(x + 33, 38, value);
    if (s_info.ac.power == AC_POWER_OFF) return;
    home_text(x + 4, 50, "比设温");
    u8g2.setFont(u8g2_font_6x12_tf);
    snprintf(value, sizeof(value), "%+lld C", (long long)s_info.room_c - s_info.ac.temp);
    u8g2.drawStr(x + 44, 50, value);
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
    header(x, "网络", NETWORK_PAGE + 1);
    home_text(x + 4, 25,
              !s_info.wifi_connected  ? "无线未连"
              : s_info.mqtt_connected ? "MQTT 已连"
                                      : "MQTT 未连");
    home_text(x + 76, 25,
              s_info.service_alive    ? "心跳正常"
              : s_info.heartbeat_seen ? "心跳超时"
                                      : "未收心跳");
    home_text(x + 4, 38, "本机 IP");
    u8g2.setFont(u8g2_font_5x7_tf);
    char ip[16] = "--";
    if (s_info.wifi_connected && has_ip(s_info.ip)) snprintf(ip, sizeof(ip), "%.15s", s_info.ip);
    u8g2.drawStr(x + 48, 38, ip);

    const uint32_t seconds = s_info.uptime_s;
    char days[6], clock[6];
    snprintf(days, sizeof(days), "%lu", (unsigned long)(seconds / 86400UL));
    snprintf(clock, sizeof(clock), "%02lu:%02lu", (unsigned long)(seconds / 3600UL % 24),
             (unsigned long)(seconds / 60UL % 60));
    home_text(x + 4, 50, "已运行");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 44, 50, days);
    int16_t unit_x = x + 44 + u8g2.getStrWidth(days);
    home_text(unit_x, 50, "天");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(unit_x + 15, 50, clock);
}

// Which build is this? The one question the unit otherwise cannot answer: the
// LINK page shows live state and NVS holds the remembered AC state, but neither
// names the firmware. Values come from version.h (git revision injected at build
// time), so a reflashed board is identifiable by looking at it -- no cable.
static void page_fw(int16_t x) {
    header(x, "固件", 4);
    home_text(x + 4, 25, "版本");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 32, 25, FW_TAG " / OLED UI8");
    home_text(x + 4, 38, "修订");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(x + 32, 38, FW_GIT_HASH);
    home_text(x + 4, 50, "构建");
    u8g2.setFont(u8g2_font_5x7_tf);
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char date[11] = "----/--/--";
    for (unsigned month = 0; month < 12; ++month) {
        if (strncmp(__DATE__, months + 3 * month, 3) == 0) {
            snprintf(date, sizeof(date), "%.4s-%02u-%c%c", &__DATE__[7], month + 1,
                     __DATE__[4] == ' ' ? '0' : __DATE__[4], __DATE__[5]);
            break;
        }
    }
    u8g2.drawStr(x + 32, 50, date);
    u8g2.drawStr(x + 86, 50, __TIME__);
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
        const uint8_t y = 25 + 12 * line;
        if (s_nav.selection == start + line) {
            u8g2.setFont(u8g2_font_6x12_tf);
            u8g2.drawStr(3, y, ">");
        }
        home_text(14, y, items[start + line]);
    }
    if (s_nav.screen == UiScreen::menu && s_info.brand_pending)
        home_text(4, 62, "正在保存厂商");
    else if (s_nav.screen == UiScreen::menu && s_nav.selection == UiNavigation::brand_tool) {
        if (!local_notice_line(4, 62)) home_text(4, 62, "OK 选择");
    } else if (s_info.notice && *s_info.notice)
        notice_line(4, 62);
    else
        home_text(4, 62, "OK 选择");
}

static void render_menu() {
    static const char* const fields[] = {"电源", "温度", "模式", "风速", "返回"};
    switch (s_nav.screen) {
    case UiScreen::menu: {
        title_bar(0, "工具", true);
        static const char* const items[] = {"空调设置", "网络设置", "调试",
                                            "红外厂商", "恢复远程", "恢复出厂"};
        static_assert(sizeof(items) / sizeof(items[0]) == UiNavigation::tool_count);
        menu_rows(items, UiNavigation::tool_count);
        break;
    }
    case UiScreen::control: {
        title_bar(0, "空调设置", true);
        menu_rows(fields, 5);
        break;
    }
    case UiScreen::network: {
        title_bar(0, "网络设置", true);
        const char* items[] = {
            "热点信息", s_info.portal_active || s_info.portal_starting ? "关闭热点" : "开启热点",
            "重新连接", "返回"};
        menu_rows(items, 4);
        break;
    }
    case UiScreen::ap_info: {
        title_bar(0, "热点信息", true);
        diagnostic_row(21, WIFI_PORTAL_AP_NAME);
        diagnostic_row(30, "PW " WIFI_PORTAL_AP_PASS);
        diagnostic_row(39, "http://192.168.4.1");
        if (s_info.portal_starting)
            home_text(4, 50, "正在开启");
        else if (s_info.portal_active && s_info.portal_persistent)
            home_text(4, 50, "手动开启");
        else if (s_info.portal_active) {
            home_text(4, 50, "已开启");
            char time[16];
            snprintf(time, sizeof(time), "%us", s_info.portal_seconds);
            u8g2.setFont(u8g2_font_5x7_tf);
            u8g2.drawStr(48, 50, time);
        } else
            home_text(4, 50, "已关闭");
        if (s_info.notice && *s_info.notice)
            notice_line(4, 62);
        else
            home_text(4, 62, "短按/长按 OK 返回");
        break;
    }
    case UiScreen::brand: {
        title_bar(0, "红外厂商", true);
        const char* name = s_nav.brand_name();
        home_text(4, 32, name ? name : "自定义");
        char code[5];
        snprintf(code, sizeof(code), "0x%02X", (unsigned)s_nav.brand_draft);
        u8g2.setFont(u8g2_font_7x14B_tf);
        u8g2.drawStr(80, 32, code);
        home_text(4, 48, s_info.brand_pending ? "正在保存厂商" : "左右选择码组");
        home_text(4, 62, s_info.brand_pending ? "长按取消" : "OK 保存 长按取消");
        break;
    }
    case UiScreen::edit: {
        title_bar(0, fields[s_nav.selection], true);
        if (s_nav.selection == 0)
            home_text(4, 32, s_nav.draft.power ? "已开" : "已关");
        else if (s_nav.selection == 1) {
            char value[8];
            snprintf(value, sizeof(value), "%u C", (unsigned)s_nav.draft.temp);
            u8g2.setFont(u8g2_font_7x14B_tf);
            u8g2.drawStr(4, 32, value);
        } else
            home_text(4, 32,
                      s_nav.selection == 2 ? mode_name(s_nav.draft.mode)
                                           : fan_name(s_nav.draft.fan));
        home_text(4, 48, "左- 右+");
        home_text(4, 62, "OK 保存 长按取消");
        break;
    }
    default:
        confirmation();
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
    mix_hash(h, i.remote_pending);
    mix_hash(h, i.brand);
    mix_hash(h, i.brand_pending);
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
                      info.wifi_connected, info.brand, info.brand_pending,
                      info.remote_pending || info.ownership_unknown);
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

bool display_handles_long_arrows() {
    return s_ok && !s_manual && s_nav.screen == UiScreen::home_control;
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

void display_brand_choice(uint8_t& expected, uint8_t& desired) {
    expected = s_nav.brand_original;
    desired = s_nav.brand_draft;
}

void display_request_factory_confirmation() {
    s_nav.request_factory_confirmation(millis());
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

    u8g2.clearBuffer();
    if (s_anim > 0) {
        s_anim--;
        uint16_t done = (uint16_t)(DISPLAY_ANIM_FRAMES - s_anim);
        int16_t off = (int16_t)((uint32_t)done * W / DISPLAY_ANIM_FRAMES);

        render_page(s_from, (int16_t)(-off));
        render_page(s_nav.page, (int16_t)(W - off));
        if (s_anim == 0) s_dirty = false;
    } else {
        s_dirty = false;
        if (s_nav.screen == UiScreen::dashboard)
            dashboard();
        else if (s_nav.screen == UiScreen::diagnostics)
            render_diagnostic();
        else if (s_nav.screen == UiScreen::home_control)
            thermostat_control();
        else if (s_nav.screen == UiScreen::overview)
            render_page(s_nav.page, 0);
        else
            render_menu();
    }
    if (s_nav.screen == UiScreen::overview) overview_footer();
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
