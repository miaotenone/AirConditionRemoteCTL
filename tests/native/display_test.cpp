#include <cstdio>
#include <cstdlib>
#include <climits>
#include "ir_brands.h"
#include "../../src/display.cpp"
#include "../../src/buttons.cpp"

static void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static bool has_text(const char* text) {
    for (const auto& item : u8g2.text)
        if (item.text == text) return true;
    return false;
}

static void require_overview_footer(const char* label) {
    auto labels = 0;
    for (const auto& item : u8g2.text) {
        if (item.y >= 55) {
            ++labels;
            require(item.text == label && item.x + item.width < 90,
                    "the footer has room for the complete gesture or notice");
        } else {
            require(item.text != label, "the footer message is not repeated in the slide body");
        }
    }
    require(labels == 1, "the carousel has a single footer message");
}

static void require_layout() {
    for (const auto& item : u8g2.text) {
        require(item.x >= 0 && item.x + item.width <= 128, "diagnostic text fits width");
        require(item.y > 0 && item.y <= 64, "diagnostic baseline fits height");
    }
}

static void dashboard_tabs(int selected) {
    const char* labels[] = {"轮播", "调试", "控制"};
    int previous_end = 0;
    for (int index = 0; index < 3; ++index) {
        auto tab = std::find_if(u8g2.text.begin(), u8g2.text.end(), [&](const TextDraw& item) {
            return item.text == labels[index] && item.y >= 58;
        });
        require(tab != u8g2.text.end(), "dashboard always shows three labeled tabs");
        require(tab->x >= previous_end && tab->color == (index == selected ? 0 : 1),
                "dashboard tabs are horizontal and only the selection is reversed");
        const bool background =
            std::any_of(u8g2.rectangles.begin(), u8g2.rectangles.end(), [&](const RectDraw& r) {
                return r.filled && r.x <= tab->x && r.x + r.width >= tab->x + tab->width &&
                       r.y <= tab->y - tab->height + 1 && r.y + r.height > tab->y;
            });
        require(background == (index == selected),
                "only the selected label has a filled background");
        previous_end = tab->x + tab->width;
    }
}

// Sample the middle of each stroke, clockwise from the top, then the center.
// Check the rendered number even though the digits are drawn without a font.
static bool filled_at(int x, int y) {
    return std::any_of(u8g2.rectangles.begin(), u8g2.rectangles.end(), [&](const RectDraw& r) {
        return r.filled && x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
    });
}

static void require_setpoint(int x, int y, unsigned temperature) {
    static const char* const digits[] = {"1111110", "0110000", "1101101", "1111001", "0110011",
                                         "1011011", "1011111", "1110000", "1111111", "1111011"};
    const int strokes[][2] = {{8, 1}, {16, 6}, {16, 18}, {8, 23}, {1, 18}, {1, 6}, {8, 12}};
    for (unsigned digit : {temperature / 10, temperature % 10}) {
        for (int i = 0; i < 7; ++i)
            require(filled_at(x + strokes[i][0], y + strokes[i][1]) == (digits[digit][i] == '1'),
                    "large segmented digits show the current setpoint");
        x += 21;
    }
    require(has_text("C"), "setpoint includes the Celsius unit");
}

static void dashboard_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.ac.temp = 24;
    auto draw = [&]() {
        display_show_info(info);
        test_now_ms += 40;
        display_tick();
        require_layout();
    };
    draw();
    dashboard_tabs(0);
    require_setpoint(4, 14, 24);
    require(has_text("设温") && has_text("室温") && has_text("湿度") && has_text("远程") &&
                has_text("已关") && has_text("OK进入") && has_text("长按工具"),
            "home distinguishes setpoint, room readings, power, owner and tools gesture");
    require(std::count_if(u8g2.text.begin(), u8g2.text.end(),
                          [](const TextDraw& t) { return t.text == "--"; }) == 2,
            "both unmeasured readings have placeholders");
    require(has_text("离线"), "home indicates WiFi is offline in plain Chinese");
    info.wifi_connected = true;
    draw();
    require(has_text("待服务"), "linked WiFi alone does not indicate a healthy remote service");
    info.mqtt_connected = info.service_alive = true;
    draw();
    require(has_text("在线"), "healthy remote service is visible without diagnostic shorthand");
    info.ac.power = AC_POWER_ON;
    info.env_ok = true;
    info.room_c = -40;
    info.humidity = 100;
    info.portal_active = true;
    info.failsafe = true;
    display_navigate(UiEvent::right);
    draw();
    dashboard_tabs(1);
    require(has_text("-40C") && has_text("100%") && has_text("已开") && has_text("热点") &&
                has_text("保护"),
            "home keeps live measurements and protection visible");
    require(std::any_of(u8g2.rectangles.begin(), u8g2.rectangles.end(),
                        [](const RectDraw& r) {
                            return !r.filled && r.x >= 43 && r.x + r.width <= 70 && r.width >= 26;
                        }),
            "AP badge is visibly separated from the adjacent humidity label");
    info.notice = "Setup AP open";
    test_now_ms += 60000;
    draw();
    require(has_text("OK进入") && has_text("长按工具配网") && has_text("热点"),
            "a persistent portal notice never hides the home navigation or setup path");
    info.notice = "NVS FAILED: MODE KEPT";
    display_navigate(UiEvent::right);
    draw();
    dashboard_tabs(2);
    require(has_text("保存失败 控制权未变"),
            "home keeps a rejected takeover visible with the tabs");
    info.notice = "NVS FAILED: NOT SAVED";
    draw();
    require(has_text(info.notice), "a short local state save failure still reaches the dashboard");
    info.portal_active = false;
    info.env_ok = false;
    info.notice = "WiFi authentication failed; old config kept";
    draw();
    require(has_text("OK进入") && has_text("长按工具") && !has_text("热点") && !has_text("-40C") &&
                !has_text("100%"),
            "home clears expired AP and stale measurements");
    info.notice = "NVS FAILED: LOCAL";
    draw();
    require(has_text("读取失败 本地控制"),
            "unreadable saved ownership is identified as a read fault");
    info.notice = "";
    info.env_ok = true;
    info.room_c = INT_MIN;
    info.humidity = INT_MAX;
    draw();
    require(has_text("<-999C") && has_text(">9999%"),
            "oversize readings stay in the sensor column");
    for (const auto& item : u8g2.text) {
        if (item.text == "<-999C" || item.text == ">9999%")
            require(item.x >= 94 && item.x + item.width <= 127, "sensor values fit after labels");
    }
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    draw();
    require(has_text("室温") && has_text("-2147483648 C") && has_text("湿度") &&
                has_text("2147483647%") && has_text("-2147483672 C"),
            "room slide keeps the complete readings when the normal columns are too narrow");
}

static void network_detail_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    char live[] = "live-west";
    info.wifi_connected = true;
    info.connected_ssid = live;
    info.saved_ssid = "saved-east";
    info.rssi_dbm = -71;
    info.ip = "255.255.255.255";
    info.uptime_s = 12345;
    info.mqtt_host = "192.168.123.234";
    info.mqtt_port = 1883;
    info.mqtt_last_error = -2;
    auto draw = [&]() {
        display_show_info(info);
        test_now_ms += 40;
        display_tick();
        require_layout();
    };
    draw();
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::right);
    draw();
    require(has_text("网络") && has_text("本机 IP") && has_text("255.255.255.255") &&
                has_text("MQTT 未连") && has_text("未收心跳") && has_text("已运行") &&
                has_text("0") && has_text("天") && has_text("03:25"),
            "network slide separates the address, transport, heartbeat and uptime");
    info.heartbeat_seen = true;
    draw();
    require(has_text("心跳超时"), "an expired heartbeat is distinct from an unseen one");
    info.mqtt_connected = info.service_alive = true;
    info.uptime_s = UINT32_MAX;
    draw();
    require(has_text("MQTT 已连") && has_text("心跳正常") && !has_text("服务在线") &&
                has_text("49710") && has_text("06:28"),
            "network slide shows each healthy link once");
    info.uptime_s = 12345;
    info.ip = "0.0.0.0";
    draw();
    require(has_text("--"), "a connected station still waiting for DHCP has no device address");
    info.ip = "255.255.255.255";
    info.wifi_connected = false;
    draw();
    require(has_text("无线未连") && has_text("--") && !has_text("255.255.255.255"),
            "overview clears the device address on disconnect");
    info.mqtt_connected = info.service_alive = false;
    info.wifi_connected = true;
    draw();
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text("WIFI UP  LIVE SSID") && has_text("live-west") && !has_text("saved-east") &&
                has_text("RSSI -71 dBm") && has_text("DEVICE IP 255.255.255.255") &&
                has_text("UP 12345s"),
            "WiFi detail separates the connected network and live readings from saved settings");
    strcpy(live, "live-east");
    draw();
    require(has_text("live-east"), "held WiFi page notices changed contents of the same buffer");
    info.rssi_dbm = 0;
    draw();
    require(has_text("RSSI --"), "missing RSSI does not imply a zero dBm reading");
    info.rssi_dbm = -71;
    info.wifi_connected = false;
    draw();
    require(has_text("WIFI DOWN  SAVED SSID") && has_text("saved-east") && !has_text("live-east") &&
                has_text("RSSI --") && has_text("DEVICE IP --"),
            "offline page identifies saved SSID and never shows stale live readings");
    info.saved_ssid = "0123456789abcdefghijklmnopqrstuv"; // 32-byte SSID
    draw();
    require(has_text("0123456789abc...opqrstuv"), "long SSID shows both ends and an ellipsis");
    info.saved_ssid = "\xe7\xbd\x91"; // UTF-8 SSID beyond the OLED font
    draw();
    require(has_text("HEX: E7BD91"), "unsupported SSID glyphs have a readable byte representation");
    info.saved_ssid = nullptr;
    draw();
    require(has_text("--"), "no saved SSID has an explicit placeholder");

    info.wifi_connected = true;
    display_navigate(UiEvent::right);
    draw();
    require(has_text("MQTT DOWN  PORT 1883") && has_text("BROKER") && has_text("192.168.123.234") &&
                has_text("LAST ERR -2 CONNECT FAIL"),
            "MQTT detail identifies broker and failed connection without blaming credentials");
    const std::string host = "east." + std::string(47, 'x') + ".example.io"; // 63-byte host
    info.mqtt_host = host.c_str();
    draw();
    require(has_text("east.xxxxxxxx...ample.io"), "long broker has a visible abbreviation");
    info.mqtt_port = 65535;
    draw();
    require(has_text("MQTT DOWN  PORT 65535"),
            "full port remains visible for a maximum broker name");
    info.mqtt_connected = true;
    draw();
    require(has_text("MQTT UP  PORT 65535") && has_text("LAST ERR -2 CONNECT FAIL"),
            "current status and historical error stay distinct after reconnect");
    const struct {
        int code;
        const char* label;
    } errors[] = {{-4, "LAST ERR -4 TIMEOUT"},
                  {-3, "LAST ERR -3 LINK LOST"},
                  {-1, "LAST ERR -1 DISCONNECTED"},
                  {1, "LAST ERR 1 BAD PROTOCOL"},
                  {2, "LAST ERR 2 BAD CLIENT ID"},
                  {3, "LAST ERR 3 UNAVAILABLE"},
                  {4, "LAST ERR 4 CREDENTIALS"},
                  {5, "LAST ERR 5 UNAUTHORIZED"},
                  {99, "LAST ERR 99 ?"},
                  {0, "LAST ERR NONE"}};
    for (const auto& error : errors) {
        info.mqtt_last_error = error.code;
        draw();
        require(has_text(error.label), "held MQTT detail reports the latest code and meaning");
    }
    info.mqtt_host = "";
    info.mqtt_port = 0;
    info.mqtt_connected = false;
    info.connected_ssid = "";
    draw();
    require(has_text("--") && has_text("MQTT DOWN  PORT --"), "missing endpoint has placeholders");
}

static void home_render_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.ac.temp = 19;
    info.ac.mode = AC_MODE_HEAT;
    info.ac.fan = AC_FAN_HIGH;
    auto draw = [&]() {
        display_show_info(info);
        test_now_ms += 40;
        display_tick();
        require_layout();
    };
    draw();
    dashboard_tabs(0);
    display_navigate(UiEvent::left);
    display_navigate(UiEvent::ok_short);
    draw();
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    AcState requested;
    require(display_take_action(requested) == UiAction::take_local, "takeover is requested");
    info.notice = "NVS FAILED: MODE KEPT";
    draw();
    dashboard_tabs(2);
    require(has_text("保存失败 控制权未变") && has_text("远程"), "failed takeover returns to home");
    info.notice = "";
    display_navigate(UiEvent::ok_short);
    for (bool confirm : {false, true}) {
        if (confirm) display_navigate(UiEvent::right);
        draw();
        require(has_text("本地接管?") && has_text("将暂停服务失联保护") && has_text("取消") &&
                    has_text("确认"),
                "takeover explains which protection will pause and shows both choices");
        for (const auto& item : u8g2.text) {
            if (item.text == "取消") require(item.color == (confirm ? 1 : 0), "cancel highlight");
            if (item.text == "确认") require(item.color == (confirm ? 0 : 1), "confirm highlight");
        }
    }
    display_navigate(UiEvent::ok_short);
    require(display_take_action(requested) == UiAction::take_local, "confirmed home takeover");
    info.local_control = true;
    draw();
    require(has_text("已关") && has_text("制热") && has_text("长按左/右换模式"),
            "control shows the current operating mode and how to change it");
    require_setpoint(38, 14, 19);
    info.notice = "Setup AP open";
    draw();
    require(has_text("长按左/右换模式"), "a persistent network notice cannot hide mode selection");
    for (int value = 16; value <= 30; ++value) {
        info.ac.temp = value;
        draw();
        require_setpoint(38, 14, value);
    }
    const char* const modes[] = {"自动", "制冷", "除湿", "送风", "制热"};
    for (unsigned mode = 0; mode < 5; ++mode) {
        info.ac.mode = mode;
        draw();
        require(has_text(modes[mode]), "control refreshes the operating mode from the shadow");
    }
    info.ac.power = AC_POWER_ON;
    info.ac.temp = 30;
    info.notice = "NVS FAILED: NOT SAVED";
    draw();
    require_setpoint(38, 14, 30);
    require(has_text("本地") && has_text("已开") && has_text("制热") && has_text(info.notice),
            "local control refreshes the shadow and shows a failed save");
    require(filled_at(13, 26) && filled_at(113, 26) && filled_at(113, 22) && !filled_at(13, 22) &&
                has_text("OK 开关") && has_text("长按OK交还"),
            "save failure leaves every control gesture readable");
    display_navigate(UiEvent::ok_long);
    draw();
    dashboard_tabs(2);
    require(has_text("本地") && !has_text("待交还"), "dashboard reflects actual local ownership");
    info.remote_pending = true;
    draw();
    require(has_text("本地") && has_text("待交还") && has_text(info.notice),
            "an offline exit stays visibly pending even during a storage notice");
    display_navigate(UiEvent::ok_long);
    draw();
    require(has_text("工具") && has_text("待交还"), "the tools menu shows a deferred handback");
    display_navigate(UiEvent::ok_long);
    info.notice = "REMOTE CONTROL";
    info.local_control = info.remote_pending = false;
    info.wifi_connected = info.mqtt_connected = info.service_alive = true;
    draw();
    require(has_text("远程") && has_text("在线") && !has_text("待交还"),
            "successful automatic handback clears the waiting indicator");
}

static void navigation_tests() {
    DisplayInfo info;
    info.ac.temp = 24;
    info.ip = "255.255.255.255";
    info.net_state = "OK";
    info.wifi_connected = true;
    info.mqtt_connected = true;
    info.boot_count = UINT_MAX;
    info.boot_reason = "POWERON";
    s_nav.reset(millis());
    s_anim = 0;
    display_show_info(info);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 40;
    display_tick();
    require(has_text("OK 暂停") && !has_text("OK 控制"), "first slide explains pausing");
    require(has_text("空调") && has_text("已关") && has_text("24") && has_text("设温") &&
                has_text("未收心跳"),
            "air conditioner slide shows setpoint, power and remote health");
    for (int page = 0; page < 4; ++page) {
        display_navigate(UiEvent::ok_short);
        test_now_ms += 40;
        display_tick();
        require_overview_footer("OK 继续");
        display_navigate(UiEvent::ok_short);
        test_now_ms += 40;
        display_tick();
        require_overview_footer("OK 暂停");
        if (page == 3) {
            require(has_text("固件") && has_text(FW_TAG " / OLED UI8") && has_text(FW_GIT_HASH) &&
                        has_text("构建") && has_text(__TIME__),
                    "firmware identifies its release, interface, revision and build time");
            const bool dated =
                std::any_of(u8g2.text.begin(), u8g2.text.end(), [](const TextDraw& t) {
                    return t.text.size() == 10 && t.text.compare(0, 4, __DATE__ + 7) == 0 &&
                           t.text[4] == '-' && t.text[7] == '-';
                });
            require(dated || (has_text("----/--/--") && __DATE__[0] == '?'),
                    "build date is numeric or explicitly unavailable");
        }
        display_navigate(UiEvent::right);
        display_navigate(UiEvent::ok_short); // arrows pin the new slide, then resume it
    }
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("OK 继续") && has_text("环境"), "arrow fixes selected page");
    require(has_text("等待首次采样") && !has_text("传感器读取失败"),
            "sensor not yet sampled is not reported broken");
    info.env_ok = true;
    info.room_c = 27;
    info.humidity = 40;
    display_show_info(info);
    test_now_ms += 6000;
    display_tick();
    require(has_text("环境") && has_text("27 C") && has_text("40%"),
            "held page still refreshes live data");
    info.sensor_seen = true;
    info.env_ok = false;
    display_show_info(info);
    test_now_ms += 40;
    display_tick();
    require(has_text("传感器读取失败") && !has_text("等待首次采样") && !has_text("27 C"),
            "a failed reading clears the stale measurement and identifies the fault");
    info.sensor_seen = false;
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 40;
    display_tick();
    require(has_text("DIAG") && has_text("WIFI") && has_text("1/6"), "home opens WiFi detail");
    require_layout();
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("MQTT") && has_text("2/6"), "broker detail follows WiFi");
    require_layout();
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("NOT RECEIVED"), "unseen heartbeat not zero age");
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("NOT READ") && has_text("LAST GOOD --"), "unread sensor unknown");
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("UNARMED") && has_text("NO CONTACT"), "unarmed protection unknown age");
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text(FW_GIT_HASH) && has_text(__TIME__) && has_text("6/6"),
            "last diagnostic identifies firmware");
    require_layout();
    display_navigate(UiEvent::ok_short);
    test_now_ms += 40;
    display_tick();
    require(has_text("工具") && has_text("网络设置"), "short OK opens tools in diagnostics");
    display_navigate(UiEvent::ok_long);
    test_now_ms += 40;
    display_tick();
    dashboard_tabs(1);
    display_navigate(UiEvent::left);
    display_navigate(UiEvent::ok_short);
    // Each entry starts on the first slide. Pin ROOM, then restart its timer.
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 4999;
    display_tick();
    require(has_text("环境") && has_text("OK 暂停"), "resume waits whole interval");
    test_now_ms += 41;
    display_tick();
    require(s_anim > 0, "resume retains slide animation");
    display_navigate(UiEvent::left);
    test_now_ms += 40;
    display_tick();
    require(s_anim == 0 && has_text("环境") && has_text("OK 继续"), "key cancels slide");
    info.failsafe = true;
    info.failsafe_armed = true;
    info.heartbeat_seen = true;
    info.heartbeat_last_ms = UINT32_MAX - 1999;
    info.sensor_seen = true;
    info.sensor_last_ms = UINT32_MAX - 2999;
    info.sensor_good_seen = true;
    info.sensor_good_ms = UINT32_MAX - 4999;
    info.env_ok = false;
    info.last_contact_ms = UINT32_MAX - 3999;
    info.snapshot_ms = 1000;
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    for (int detail = 0; detail < 6; ++detail) {
        s_nav.detail = detail;
        s_dirty = true;
        test_now_ms += 40;
        display_tick();
        require_layout();
        require(has_text("SAFE OFF"), "every diagnostic keeps protection badge");
        if (detail == 2) require(has_text("LAST 3s"), "heartbeat age across wrap");
        if (detail == 3) {
            require(has_text("READ FAILED") && has_text("ATTEMPT 4s") && has_text("LAST GOOD 6s"),
                    "failed sensor shows attempt and last good ages, not stale values");
            info.snapshot_ms = 2000;
            display_show_info(info);
            test_now_ms += 40;
            display_tick();
            require(has_text("ATTEMPT 5s"), "diagnostic age refreshes on held detail");
        }
        if (detail == 4)
            require(has_text("TRIPPED") && has_text("LAST 6s"), "protection age and state");
    }
    const uint8_t old_page = s_nav.page;
    display_lines("AirCon Gateway", "starting...", "boot #12", "rst SW");
    display_navigate(UiEvent::right);
    test_now_ms += 10000;
    display_tick();
    require(has_text("boot #12") && s_nav.page == old_page, "manual screen ignores navigation");
    display_show_info(info);
    test_now_ms += 40;
    display_tick();
    require(!has_text("boot #12") && has_text("DIAG"), "handoff redraws even unchanged snapshot");
    s_ok = false;
    const uint8_t old_detail = s_nav.detail;
    display_navigate(UiEvent::right);
    require(s_nav.detail == old_detail, "headless navigation is harmless");
    s_ok = true;
    s_nav.screen = UiScreen::diagnostics;
    for (int healthy : {0, 1}) {
        info.service_alive = healthy;
        info.failsafe = false;
        info.env_ok = healthy;
        info.wifi_connected = healthy;
        info.mqtt_connected = healthy;
        info.snapshot_ms = UINT32_MAX;
        info.heartbeat_last_ms = info.sensor_last_ms = info.sensor_good_ms = 0;
        info.last_contact_ms = 0;
        info.uptime_s = UINT32_MAX / 1000;
        display_show_info(info);
        for (int detail = 0; detail < 6; ++detail) {
            s_nav.detail = detail;
            s_dirty = true;
            test_now_ms += 40;
            display_tick();
            require_layout();
            if (detail == 2)
                require(has_text(healthy ? "ALIVE" : "EXPIRED"),
                        "heartbeat alive and expired states");
            if (detail == 3)
                require(has_text(healthy ? "READ OK" : "READ FAILED"),
                        "sensor success and failure states");
            if (detail == 4)
                require(has_text("ARMED") && has_text(healthy ? "CONTACT OK" : "CONTACT LOST"),
                        "armed contact state stays observational");
        }
    }
}

static void buttons_tests() {
    for (int& level : test_gpio_level)
        level = HIGH;
    s_ok = true;
    s_nav.reset(millis());
    DisplayInfo info;
    info.wifi_connected = true;
    info.ac.temp = 24;
    display_show_info(info);
    buttons_begin();
    for (int pin : {PIN_BUTTON_LEFT, PIN_BUTTON_OK, PIN_BUTTON_RIGHT})
        require(test_gpio_mode[pin] == INPUT_PULLUP, "all navigation inputs pulled up");
    for (int i = 0; i < 100; ++i) {
        test_now_ms += 10;
        buttons_loop();
    }
    require(s_nav.screen == UiScreen::dashboard && s_nav.home_selection == 0,
            "unconnected buttons emit no events");
    auto sample = [](int pin, int level, uint32_t delta) {
        test_gpio_level[pin] = level;
        test_now_ms += delta;
        buttons_loop();
    };
    auto release = [&](int pin) {
        sample(pin, HIGH, 10);
        sample(pin, HIGH, 30);
    };
    auto click = [&](int pin) {
        sample(pin, LOW, 10);
        sample(pin, LOW, 30);
        release(pin);
    };
    sample(PIN_BUTTON_RIGHT, LOW, 10);
    sample(PIN_BUTTON_RIGHT, LOW, 900);
    require(s_nav.home_selection == 0, "holding a dashboard arrow waits for release");
    release(PIN_BUTTON_RIGHT);
    test_now_ms += 40;
    display_tick();
    dashboard_tabs(1);
    click(PIN_BUTTON_LEFT);
    test_now_ms += 40;
    display_tick();
    dashboard_tabs(0);
    click(PIN_BUTTON_OK);
    click(PIN_BUTTON_OK);
    require(s_nav.screen == UiScreen::overview && !s_nav.automatic,
            "GPIO short OK on first slide pauses the carousel");
    click(PIN_BUTTON_RIGHT);
    click(PIN_BUTTON_OK);
    require(s_nav.screen == UiScreen::overview && s_nav.page == 1 && s_nav.automatic,
            "GPIO short OK on the room page resumes the carousel");
    sample(PIN_BUTTON_OK, LOW, 10);
    sample(PIN_BUTTON_OK, LOW, 30);
    sample(PIN_BUTTON_OK, LOW, 800);
    test_now_ms += 40;
    display_tick();
    dashboard_tabs(0);
    sample(PIN_BUTTON_OK, HIGH, 10);
    sample(PIN_BUTTON_OK, HIGH, 30);
    require(s_nav.screen == UiScreen::dashboard, "long release never enters the selected tab");
    click(PIN_BUTTON_RIGHT);
    click(PIN_BUTTON_OK);
    click(PIN_BUTTON_RIGHT);
    test_now_ms += 40;
    display_tick();
    require(has_text("MQTT"), "GPIO right moves from WiFi diagnostics to MQTT");
    test_gpio_level[PIN_BUTTON_OK] = LOW;
    buttons_begin();
    sample(PIN_BUTTON_OK, LOW, 2000);
    sample(PIN_BUTTON_OK, HIGH, 10);
    sample(PIN_BUTTON_OK, HIGH, 30);
    require(s_nav.screen == UiScreen::diagnostics,
            "held during initialization not a phantom event");
    const uint8_t detail = s_nav.detail;
    test_gpio_level[PIN_BUTTON_LEFT] = LOW;
    sample(PIN_BUTTON_RIGHT, LOW, 10);
    sample(PIN_BUTTON_RIGHT, LOW, 900);
    sample(PIN_BUTTON_LEFT, HIGH, 10);
    sample(PIN_BUTTON_RIGHT, HIGH, 10);
    test_now_ms += 30;
    buttons_loop();
    require(s_nav.detail == detail, "multi-key chord ignored until all released");
    test_now_ms += 30;
    buttons_loop();
    test_gpio_level[PIN_BUTTON_LEFT] = LOW;
    sample(PIN_BUTTON_RIGHT, LOW, 10);
    test_gpio_level[PIN_BUTTON_LEFT] = HIGH;
    sample(PIN_BUTTON_RIGHT, HIGH, 10);
    sample(PIN_BUTTON_LEFT, LOW, 2);
    sample(PIN_BUTTON_LEFT, LOW, 30);
    sample(PIN_BUTTON_LEFT, HIGH, 8);
    sample(PIN_BUTTON_LEFT, HIGH, 30);
    require(s_nav.detail == detail, "chord release bounce cannot rearm navigation");
    // Stable release interval can also cross the 32-bit clock wrap.
    test_now_ms = UINT32_MAX - 20;
    test_gpio_level[PIN_BUTTON_LEFT] = LOW;
    sample(PIN_BUTTON_RIGHT, LOW, 0);
    test_gpio_level[PIN_BUTTON_LEFT] = HIGH;
    sample(PIN_BUTTON_RIGHT, HIGH, 10);
    test_now_ms += 29;
    buttons_loop();
    require(s_nav.detail == detail, "chord stays inert across clock wrap");
    test_now_ms += 1;
    buttons_loop();
    click(PIN_BUTTON_RIGHT);
    require(s_nav.detail == 2, "normal input resumes after chord");
    display_lines("AirCon Gateway", "starting...", "boot #12", "rst SW");
    click(PIN_BUTTON_RIGHT);
    test_now_ms += 40;
    display_tick();
    require(has_text("boot #12"), "physical key cannot steal manual screen");
    require(s_info.ac.temp == 24 && s_info.ac.power == info.ac.power,
            "input changes no AC snapshot values");

    s_nav.reset(millis());
    info.local_control = true;
    info.ac = {AC_POWER_OFF, AC_MODE_AUTO, 27, AC_FAN_HIGH};
    display_show_info(info);
    click(PIN_BUTTON_LEFT);
    click(PIN_BUTTON_OK);
    require(s_nav.screen == UiScreen::home_control, "GPIO keys enter the local home control");
    AcState requested;
    for (int pin : {PIN_BUTTON_LEFT, PIN_BUTTON_RIGHT}) {
        sample(pin, LOW, 10);
        sample(pin, LOW, 799);
        require(display_take_action(requested) == UiAction::none, "799 ms does not change mode");
        sample(pin, LOW, 1);
        const auto expected = pin == PIN_BUTTON_LEFT ? AC_MODE_HEAT : AC_MODE_AUTO;
        require(display_take_action(requested) == UiAction::submit_state &&
                    requested.mode == expected && requested.power == AC_POWER_OFF &&
                    requested.temp == 27 && requested.fan == AC_FAN_HIGH,
                "at 800 ms a held arrow wraps mode and submits the complete shadow");
        info.ac = requested;
        display_show_info(info);
        sample(pin, LOW, 1800);
        require(display_take_action(requested) == UiAction::none, "a held arrow never repeats");
        release(pin);
        require(display_take_action(requested) == UiAction::none, "long release skips temperature");
    }

    sample(PIN_BUTTON_RIGHT, LOW, 10);
    sample(PIN_BUTTON_RIGHT, LOW, 30);
    sample(PIN_BUTTON_RIGHT, HIGH, 769);
    sample(PIN_BUTTON_RIGHT, HIGH, 30);
    require(display_take_action(requested) == UiAction::submit_state && requested.temp == 28 &&
                requested.mode == AC_MODE_AUTO,
            "releasing at 799 ms still adjusts temperature once");

    test_gpio_level[PIN_BUTTON_LEFT] = LOW;
    buttons_begin();
    sample(PIN_BUTTON_LEFT, LOW, 1000);
    release(PIN_BUTTON_LEFT);
    require(display_take_action(requested) == UiAction::none, "startup-held arrow is ignored");
    sample(PIN_BUTTON_LEFT, LOW, 10);
    sample(PIN_BUTTON_LEFT, LOW, 30);
    sample(PIN_BUTTON_RIGHT, LOW, 760);
    release(PIN_BUTTON_RIGHT);
    sample(PIN_BUTTON_LEFT, LOW, 1000);
    release(PIN_BUTTON_LEFT);
    require(display_take_action(requested) == UiAction::none, "a chord cannot submit a mode");

    display_lines("AirCon Gateway", "starting...", "boot #12", "rst SW");
    sample(PIN_BUTTON_LEFT, LOW, 10);
    sample(PIN_BUTTON_LEFT, LOW, 900);
    display_show_info(info);
    sample(PIN_BUTTON_LEFT, LOW, 10);
    require(display_take_action(requested) == UiAction::none,
            "returning from a manual screen cannot turn an existing hold into a mode change");
    release(PIN_BUTTON_LEFT);
    require(display_take_action(requested) == UiAction::submit_state && requested.temp == 26 &&
                requested.mode == AC_MODE_AUTO,
            "an arrow pressed on the manual screen keeps its original release behavior");

    auto hold_ok = [&]() {
        sample(PIN_BUTTON_OK, LOW, 10);
        sample(PIN_BUTTON_OK, LOW, 800);
        release(PIN_BUTTON_OK);
    };
    hold_ok();
    require(s_nav.screen == UiScreen::dashboard && s_nav.home_selection == 2 &&
                display_take_action(requested) == UiAction::leave_control &&
                display_take_action(requested) == UiAction::none,
            "holding and releasing OK leaves home control with a single handoff request");
    info.remote_pending = true;
    display_show_info(info);
    hold_ok();
    click(PIN_BUTTON_OK);
    display_show_info(info); // main may refresh before it consumes the physical key action.
    require(s_nav.screen == UiScreen::menu &&
                display_take_action(requested) == UiAction::take_local,
            "the old display snapshot keeps tool controls closed with cancellation still queued");
    info.remote_pending = false;
    display_show_info(info);
    require(s_nav.screen == UiScreen::control,
            "post-save display feedback opens the control selected with the physical key");
    sample(PIN_BUTTON_LEFT, LOW, 10);
    sample(PIN_BUTTON_LEFT, LOW, 900);
    require(s_nav.screen == UiScreen::control && s_nav.selection == 0 &&
                display_take_action(requested) == UiAction::none,
            "holding an arrow in the tools control menu waits for release");
    release(PIN_BUTTON_LEFT);
    require(s_nav.screen == UiScreen::control && s_nav.selection == 4 &&
                display_take_action(requested) == UiAction::none,
            "the tools control menu navigates once on arrow release");
    click(PIN_BUTTON_OK);
    require(s_nav.screen == UiScreen::menu &&
                display_take_action(requested) == UiAction::leave_control &&
                display_take_action(requested) == UiAction::none,
            "selecting Back with the physical OK key requests handoff once");
}

static void offline_menu_tests() {
    s_nav.reset(millis());
    s_manual = false;
    DisplayInfo info;
    info.local_control = true;
    info.portal_active = true;
    info.portal_seconds = 180;
    display_show_info(info);
    auto draw = []() {
        test_now_ms += 40;
        display_tick();
        require_layout();
    };
    draw();
    require(has_text("本地"), "local ownership visible without WiFi");
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::ok_long);
    AcState requested;
    display_take_action(requested);
    draw();
    require(has_text("工具") && has_text("空调设置") && has_text("网络设置") && has_text("调试"),
            "offline tools show all three common entries");
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    draw();
    require(has_text("25 C") && has_text("OK 保存 长按取消"), "edit preview and exit are explicit");
    require(display_take_action(requested) == UiAction::none && s_info.ac.temp == 24,
            "preview cannot mutate state");
    display_navigate(UiEvent::ok_long);
    require(display_take_action(requested) == UiAction::none, "cancel cannot submit");
    display_navigate(UiEvent::ok_long);
    require(display_take_action(requested) == UiAction::leave_control,
            "leaving settings while offline requests a deferred handback");
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text("热点信息") && has_text("关闭热点") && has_text("重新连接"),
            "network menu exposes credentials and the AP switch separately");
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text(WIFI_PORTAL_AP_NAME) && has_text("PW " WIFI_PORTAL_AP_PASS) &&
                has_text("http://192.168.4.1"),
            "AP info matches actual setup credentials");
    for (unsigned seconds : {179u, 30u, 0u}) {
        info.portal_seconds = seconds;
        info.portal_active = seconds != 0;
        display_show_info(info);
        test_now_ms += 6000;
        draw();
        require(has_text(WIFI_PORTAL_AP_NAME) && has_text("PW " WIFI_PORTAL_AP_PASS) &&
                    has_text("http://192.168.4.1"),
                "countdown never overwrites AP credentials");
    }
    display_request_factory_confirmation();
    draw();
    require(has_text("恢复出厂?") && has_text("取消") && has_text("清除所有设置"),
            "reset is clearly destructive and defaults to cancel");
    display_navigate(UiEvent::ok_short);
    require(display_take_action(requested) == UiAction::none,
            "default reset remains non-destructive");
    info.notice = "NEED WIFI/MQTT/HB";
    display_show_info(info);
    draw();
    require(has_text("需") && has_text("WiFi/MQTT/HB"),
            "denied mode changes remain visible on the menu");
    info.notice = "Factory reset failed";
    display_show_info(info);
    draw();
    require(has_text("Factory reset failed"), "tools still reports a failed factory reset");

    s_nav.reset(millis());
    info.notice = "";
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::ok_long);
    display_take_action(requested);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    require(display_take_action(requested) == UiAction::submit_state,
            "saving an edit returns a control submission");
    info.notice = "NVS FAILED: NOT SAVED";
    display_show_info(info);
    draw();
    require(has_text("空调设置") && has_text("NVS FAILED: NOT SAVED"),
            "failed local save stays visible on the post-save control screen");
    display_navigate(UiEvent::ok_long);
    require(display_take_action(requested) == UiAction::leave_control,
            "a previous AC save error does not consume the exit action");
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::ok_short);
    info.notice = "Setup AP failed to start";
    display_show_info(info);
    draw();
    require(has_text("Setup AP failed to start"), "AP opening failure is visible on AP info");
    require(has_text(WIFI_PORTAL_AP_NAME) && has_text("PW " WIFI_PORTAL_AP_PASS) &&
                has_text("http://192.168.4.1"),
            "AP error never overwrites credentials or URL");

    // A transient boot read error can conceal a previously saved handback request.
    for (bool home : {true, false}) {
        s_nav.reset(millis());
        info.ownership_unknown = true;
        info.remote_pending = false;
        info.notice = "NVS FAILED: LOCAL";
        display_show_info(info);
        display_navigate(home ? UiEvent::left : UiEvent::ok_long);
        display_navigate(UiEvent::ok_short);
        require(display_take_action(requested) == UiAction::take_local,
                "reentry explicitly replaces an unreadable ownership record");
        display_show_info(info);
        require(s_nav.screen == (home ? UiScreen::dashboard : UiScreen::menu),
                "a failed ownership repair leaves the control entry available for retry");
        display_navigate(UiEvent::ok_short);
        require(display_take_action(requested) == UiAction::take_local, "retry reaches main");
        info.ownership_unknown = false;
        display_show_info(info);
        require(s_nav.screen == (home ? UiScreen::home_control : UiScreen::control),
                "a successful local save opens the selected controls");
    }
}

static void brand_tool_tests() {
    s_nav.reset(millis());
    DisplayInfo info;
    info.notice = "Setup AP open";
    auto draw = [&]() {
        display_show_info(info);
        test_now_ms += 40;
        display_tick();
        require_layout();
    };
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    for (int i = 0; i < 3; ++i)
        display_navigate(UiEvent::right);
    draw();
    require(has_text("红外厂商") && has_text("OK 选择"),
            "IR brand is selectable in tools even with a persistent network notice");
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text("美的") && has_text("0x10"), "brand editor opens on the configured code");
    display_navigate(UiEvent::ok_long);
    info.brand = 0x00;
    draw();
    display_navigate(UiEvent::ok_short);
    AcState unused;
    for (const auto& group : ir_brand_groups) {
        for (unsigned code = group.first; code <= group.last; ++code) {
            char hex[5];
            std::snprintf(hex, sizeof(hex), "0x%02X", code);
            draw();
            require(has_text(group.name) && has_text(hex) && has_text("OK 保存 长按取消") &&
                        display_take_action(unused) == UiAction::none,
                    "every documented code shows its brand, unique hex value and save gesture");
            display_navigate(UiEvent::right);
        }
    }
    display_navigate(UiEvent::ok_long);
    info.brand = 0xFE;
    draw();
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text("自定义") && has_text("0xFE"), "unlisted stored codes remain recognizable");
    display_navigate(UiEvent::right);
    info.brand = 0x30; // A portal edit arrives while the physical edit is open.
    draw();
    display_navigate(UiEvent::ok_short);
    uint8_t expected, desired;
    require(display_take_action(unused) == UiAction::save_brand, "changed brand requests a save");
    display_brand_choice(expected, desired);
    require(expected == 0xFE && desired == 0x00,
            "public API returns the original and desired code");
    info.brand_pending = true;
    draw();
    require(has_text("正在保存厂商") && has_text("红外厂商"), "pending save is visible on tools");
    info.brand_pending = false;
    info.notice = "IR BRAND NOT SAVED";
    draw();
    require(has_text("厂商保存失败") && has_text("红外厂商"), "failed brand save appears on tools");
    display_navigate(UiEvent::ok_short);
    draw();
    require(has_text("TCL") && has_text("0x30"), "failed edit reopens at the latest actual value");
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    require(display_take_action(unused) == UiAction::save_brand, "a failed save can be retried");
    info.brand = 0x40;
    info.notice = "IR BRAND SAVED";
    draw();
    require(has_text("厂商已保存") && has_text("红外厂商"),
            "confirmed brand save appears on tools");
}

static void overview_notice_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.notice = "NVS FAILED: NOT SAVED";
    display_show_info(info);
    display_navigate(UiEvent::ok_short);
    for (bool automatic : {false, true}) {
        for (uint8_t page = 0; page < 4; ++page) {
            s_nav.page = page;
            s_nav.automatic = automatic;
            s_nav.restart_timer(millis());
            s_dirty = true;
            test_now_ms += 40;
            display_tick();
            unsigned dots = 0, selected = 0;
            for (const auto& item : u8g2.rectangles) {
                if (item.y == 58 && item.width == 4 && item.height == 4) {
                    ++dots;
                    if (item.filled && item.x == 102 + page * 7) ++selected;
                }
            }
            require(dots == 4 && selected == 1, "overview notice preserves all page indicators");
            require(filled_at(90, 55) && filled_at(93, 58) == automatic &&
                        filled_at(95, 55) != automatic,
                    "overview notice preserves the play triangle or pause bars");
            require_overview_footer("状态未保存");
            require_layout();
        }
    }
    for (const auto& example : {std::pair<const char*, const char*>{"Setup AP open", "热点已开启"},
                                {"Setup AP failed to start", "热点启动失败"},
                                {"WiFi authentication timed out; old config kept", "认证超时"},
                                {"Settings saved", "设置已保存"},
                                {"MQTT port must be 1..65535", "端口无效"}}) {
        info.notice = example.first;
        display_show_info(info);
        for (int page = 0; page < 4; ++page) {
            display_navigate(UiEvent::right);
            test_now_ms += 6000;
            display_tick();
            require_overview_footer(page == 2 ? example.second : "OK 继续");
            require_layout();
        }
    }
    display_navigate(UiEvent::right); // firmware -> air conditioner -> room
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 5000;
    display_tick();
    require(s_anim > 0 && has_text("端口无效") && filled_at(93, 58),
            "network notice appears as the network slide enters");
    for (int frame = 0; frame < 5; ++frame) {
        test_now_ms += 40;
        display_tick();
    }
    test_now_ms += 5000;
    display_tick();
    require_overview_footer("OK 暂停");
    display_navigate(UiEvent::left); // cancel the transition
}

static void offline_network_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.wifi_connected = false;
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    AcState requested;
    require(s_nav.screen == UiScreen::menu && display_take_action(requested) == UiAction::none,
            "offline tools entry leaves the AP untouched");
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 40;
    display_tick();
    require(has_text("开启热点"), "network menu offers to open a closed portal");
    info.portal_active = info.portal_persistent = true;
    display_show_info(info);
    for (UiEvent back : {UiEvent::ok_short, UiEvent::ok_long}) {
        display_navigate(UiEvent::ok_short);
        test_now_ms += 40;
        display_tick();
        require(has_text("手动开启") && has_text("短按/长按 OK 返回"),
                "manual AP mode and both back gestures are displayed");
        require_layout();
        display_navigate(back);
        require(display_take_action(requested) == UiAction::none &&
                    s_nav.screen == UiScreen::network,
                "leaving AP credentials never closes the portal");
    }
    s_nav.reset(millis());
    info.wifi_connected = true;
    info.mqtt_connected = false;
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    require(s_nav.screen == UiScreen::menu && display_take_action(requested) == UiAction::none,
            "broker-only outage keeps the normal long-OK menu");
}

int main() {
    s_info.ip = "255.255.255.255";
    s_info.net_state = "MQTT?";
    s_info.ac.temp = 30;
    for (int failsafe : {0, 1}) {
        s_info.failsafe = failsafe;
        for (int sensor : {0, 1}) {
            s_info.env_ok = sensor;
            s_info.room_c = -40;
            s_info.humidity = 100;
            for (auto page : s_pages) {
                u8g2.clearBuffer();
                page(0);
                for (const auto& item : u8g2.text) {
                    require(item.x >= 0 && item.x + item.width <= 128, "text fits width");
                    require(item.y > 0 && item.y <= 64, "text baseline fits height");
                }
                if (failsafe) require(has_text("保护关机"), "protection visible on every page");
            }
        }
    }
    s_info.service_alive = s_info.mqtt_connected = s_info.wifi_connected = true;
    for (auto page : s_pages) {
        s_info.local_control = false;
        s_info.failsafe = true;
        u8g2.clearBuffer();
        page(0);
        require(has_text("保护关机") && !has_text("服务在线"),
                "a healthy link never masks a tripped protection");
        s_info.local_control = true;
        u8g2.clearBuffer();
        page(0);
        require(has_text("本地控制") && !has_text("保护关机"),
                "local ownership has priority over remote service protection");
        s_info.local_control = s_info.failsafe = false;
        u8g2.clearBuffer();
        page(0);
        const auto header_labels = std::count_if(u8g2.text.begin(), u8g2.text.end(),
                                                 [](const TextDraw& t) { return t.y <= 12; });
        require(header_labels == 1 && has_text("心跳正常") == (page == page_link),
                "healthy remote service appears on the network slide only");
    }
    s_ok = true;
    s_manual = false;
    s_nav.reset(millis());
    s_anim = 3;
    s_lastFrame = 0;
    display_tick();
    require(u8g2.clips >= 2, "sliding pages have independent clipping");
    display_lines("AirCon Gateway", "starting...", "boot #12", "rst SW");
    require(has_text("boot #12") && has_text("rst SW"), "boot diagnostics preserved");
    require(s_manual, "manual screens keep pager ownership");
    dashboard_tests();
    navigation_tests();
    home_render_tests();
    network_detail_tests();
    buttons_tests();
    offline_menu_tests();
    overview_notice_tests();
    offline_network_tests();
    brand_tool_tests();
    std::puts("PASS: display layout, persistent safety badge, clipping and diagnostics");
}
