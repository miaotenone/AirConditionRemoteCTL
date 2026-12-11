#include <cstdio>
#include <cstdlib>
#include <climits>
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

static void require_layout() {
    for (const auto& item : u8g2.text) {
        require(item.x >= 0 && item.x + item.width <= 128, "diagnostic text fits width");
        require(item.y > 0 && item.y <= 64, "diagnostic baseline fits height");
    }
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
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::right);
    draw();
    require(has_text("LINK") && has_text("DEVICE IP 255.255.255.255") && has_text("HEARTBEAT LOST"),
            "overview identifies the device address and retains heartbeat status");
    info.wifi_connected = false;
    draw();
    require(has_text("DEVICE IP --"), "overview clears the device address on disconnect");
    info.wifi_connected = true;
    draw();
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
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
    test_now_ms += 40;
    display_tick();
    require(has_text("AUTO"), "auto mode visible");
    display_navigate(UiEvent::right);
    test_now_ms += 40;
    display_tick();
    require(has_text("HOLD") && has_text("ROOM"), "arrow fixes selected page");
    require(has_text("NOT READ") && !has_text("CHECK SENSOR"),
            "sensor not yet sampled is not reported broken");
    info.env_ok = true;
    info.room_c = 27;
    info.humidity = 40;
    display_show_info(info);
    test_now_ms += 6000;
    display_tick();
    require(has_text("ROOM") && has_text("27"), "held page still refreshes live data");
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    test_now_ms += 40;
    display_tick();
    require(has_text("DIAG") && has_text("WIFI") && has_text("1/6"), "menu opens WiFi detail");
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
    require(has_text("DIAG"), "short OK does not leave diagnostics");
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::ok_long);
    test_now_ms += 40;
    display_tick();
    require(has_text("ROOM") && has_text("HOLD"), "exit restores held overview");
    display_navigate(UiEvent::ok_short);
    test_now_ms += 4999;
    display_tick();
    require(has_text("ROOM") && has_text("AUTO"), "resume waits whole interval");
    test_now_ms += 41;
    display_tick();
    require(s_anim > 0, "resume retains slide animation");
    display_navigate(UiEvent::left);
    test_now_ms += 40;
    display_tick();
    require(s_anim == 0 && has_text("ROOM") && has_text("HOLD"), "key cancels slide");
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
    require(s_nav.automatic && s_nav.page == 0, "unconnected buttons emit no events");
    auto sample = [](int pin, int level, uint32_t delta) {
        test_gpio_level[pin] = level;
        test_now_ms += delta;
        buttons_loop();
    };
    auto click = [&](int pin) {
        sample(pin, LOW, 10);
        sample(pin, LOW, 30);
        sample(pin, HIGH, 10);
        sample(pin, HIGH, 30);
    };
    click(PIN_BUTTON_RIGHT);
    test_now_ms += 40;
    display_tick();
    require(has_text("ROOM") && has_text("HOLD"), "GPIO right displays next held page");
    click(PIN_BUTTON_LEFT);
    test_now_ms += 40;
    display_tick();
    require(has_text("AIRCON"), "GPIO left displays previous page");
    click(PIN_BUTTON_OK);
    require(s_nav.automatic, "GPIO OK short resumes auto");
    sample(PIN_BUTTON_OK, LOW, 10);
    sample(PIN_BUTTON_OK, LOW, 30);
    sample(PIN_BUTTON_OK, LOW, 800);
    test_now_ms += 40;
    display_tick();
    require(has_text("MENU"), "GPIO long opens menu");
    sample(PIN_BUTTON_OK, HIGH, 10);
    sample(PIN_BUTTON_OK, HIGH, 30);
    require(s_nav.screen == UiScreen::menu && s_nav.automatic, "long release never toggles mode");
    click(PIN_BUTTON_RIGHT);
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
    require(has_text("LOCAL"), "local ownership visible without WiFi");
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::ok_long);
    AcState requested;
    display_take_action(requested);
    draw();
    require(has_text("MENU") && has_text("> Control"), "menu keeps a visible selection");
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::right);
    draw();
    require(has_text("25 C") && has_text("OK SAVE  HOLD CANCEL"),
            "edit preview and exit are explicit");
    require(display_take_action(requested) == UiAction::none && s_info.ac.temp == 24,
            "preview cannot mutate state");
    display_navigate(UiEvent::ok_long);
    require(display_take_action(requested) == UiAction::none, "cancel cannot submit");
    display_navigate(UiEvent::ok_long);
    display_navigate(UiEvent::right);
    display_navigate(UiEvent::ok_short);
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
    require(has_text("FACTORY RESET?") && has_text("> CANCEL") && has_text("ERASE ALL SETTINGS"),
            "reset is clearly destructive and defaults to cancel");
    display_navigate(UiEvent::ok_short);
    require(display_take_action(requested) == UiAction::none,
            "default reset remains non-destructive");
    info.notice = "NEED WIFI/MQTT/HB";
    display_show_info(info);
    draw();
    require(has_text("NEED WIFI/MQTT/HB"), "denied mode changes remain visible on the menu");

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
    require(has_text("CONTROL") && has_text("NVS FAILED: NOT SAVED"),
            "failed local save stays visible on the post-save control screen");
    display_navigate(UiEvent::ok_long);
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
}

static void overview_notice_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.notice = "NVS FAILED: NOT SAVED";
    display_show_info(info);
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
                if (item.y == 59 && item.width == 4 && item.height == 3) {
                    ++dots;
                    if (item.filled && item.x == 102 + page * 7) ++selected;
                }
            }
            require(dots == 4 && selected == 1, "overview notice preserves all page indicators");
            require(has_text(automatic ? "AUTO" : "HOLD"),
                    "overview notice does not erase navigation mode");
            require(has_text("NVS FAILED: NO"), "overview error fits the left footer");
            require_layout();
        }
    }
}

static void offline_ap_shortcut_tests() {
    s_nav.reset(millis());
    s_anim = 0;
    DisplayInfo info;
    info.wifi_connected = false;
    display_show_info(info);
    display_navigate(UiEvent::ok_long);
    AcState requested;
    require(display_take_action(requested) == UiAction::open_portal,
            "offline overview hold requests manual AP instead of the menu");
    require(s_nav.screen == UiScreen::ap_info, "offline shortcut exposes AP credentials");
    info.portal_active = true;
    display_show_info(info);
    s_nav.screen = UiScreen::ap_info;
    info.portal_persistent = true;
    display_show_info(info);
    test_now_ms += 40;
    display_tick();
    require(has_text("AP OPEN: MANUAL"), "manual AP shows mode rather than a zero countdown");
    require(has_text("OK BACK  HOLD CLOSE"), "AP footer explains the long-press close gesture");
    require_layout();
    display_navigate(UiEvent::ok_long);
    require(display_take_action(requested) == UiAction::close_portal &&
                s_nav.screen == UiScreen::overview,
            "active AP info hold closes setup and returns to overview");
    require(!s_info.local_control, "AP shortcut never takes LOCAL ownership");
    // The normal network submenu remains reachable from AP info with short OK.
    display_navigate(UiEvent::ok_long);
    display_take_action(requested);
    display_navigate(UiEvent::ok_short);
    display_navigate(UiEvent::ok_long);
    require(s_nav.screen == UiScreen::menu, "offline shortcut retains access to control menu");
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
                if (failsafe) require(has_text("SAFE OFF"), "protection visible on every page");
            }
        }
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
    navigation_tests();
    network_detail_tests();
    buttons_tests();
    offline_menu_tests();
    overview_notice_tests();
    offline_ap_shortcut_tests();
    std::puts("PASS: display layout, persistent safety badge, clipping and diagnostics");
}
