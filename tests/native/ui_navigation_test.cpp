#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "ui_navigation.h"
static void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
static void dashboard_tests() {
    UiNavigation nav;
    AcState current{0, AC_MODE_DRY, 24, AC_FAN_HIGH}, output;
    nav.reset(0);
    nav.set_context(current, false, true, false);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 0 && !nav.tick(5000),
            "startup stays on the dashboard with overview selected, including with an active AP");
    nav.handle(UiEvent::left, 5001);
    require(nav.home_selection == 2, "left wraps from overview to control");
    nav.handle(UiEvent::right, 5002);
    require(nav.home_selection == 0, "right wraps from control to overview");
    nav.handle(UiEvent::right, 5003);
    nav.handle(UiEvent::ok_short, 5004);
    require(nav.screen == UiScreen::diagnostics && nav.detail == 0 && !nav.tick(15000),
            "the second dashboard entry opens diagnostics at WiFi");
    nav.handle(UiEvent::left, 15001);
    require(nav.detail == 5, "diagnostics wraps backward to boot");
    nav.handle(UiEvent::ok_long, 15002);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 1,
            "leaving diagnostics keeps its dashboard highlight");
    nav.handle(UiEvent::ok_short, 15003);
    require(nav.screen == UiScreen::diagnostics && nav.detail == 0,
            "reopening diagnostics starts at WiFi");
    nav.handle(UiEvent::ok_short, 15004);
    require(nav.screen == UiScreen::menu && nav.selection == 0,
            "short OK in diagnostics opens tools");
    nav.handle(UiEvent::left, 15005);
    nav.handle(UiEvent::ok_short, 15006);
    require(nav.screen == UiScreen::confirm_factory && !nav.confirm_yes,
            "the last tool requests factory reset with cancel selected");
    nav.handle(UiEvent::ok_long, 15007);
    require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::none,
            "leaving factory confirmation returns to tools without a reset");
    nav.handle(UiEvent::ok_long, 15008);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 1,
            "leaving tools keeps the dashboard highlight");
    nav.reset(15009);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 0,
            "reset restores the first dashboard entry");
}

static void offline_network_tests() {
    UiNavigation nav;
    AcState current{0, AC_MODE_DRY, 24, AC_FAN_HIGH}, output;
    nav.reset(0);
    nav.set_context(current, false, false, false);
    nav.handle(UiEvent::ok_long, 1);
    require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::none,
            "long OK on the offline dashboard opens tools without starting an AP");
    nav.handle(UiEvent::right, 2);
    nav.handle(UiEvent::ok_short, 3);
    require(nav.screen == UiScreen::network, "network is the second tool while offline");
    nav.handle(UiEvent::ok_short, 4);
    require(nav.screen == UiScreen::ap_info && nav.take_action(output) == UiAction::none,
            "AP info can be viewed while the portal is closed");
    nav.handle(UiEvent::ok_short, 5);
    require(nav.screen == UiScreen::network && nav.take_action(output) == UiAction::none,
            "short OK leaves AP info without changing the portal");
    nav.handle(UiEvent::right, 6);
    nav.handle(UiEvent::ok_short, 7);
    require(nav.screen == UiScreen::ap_info && nav.take_action(output) == UiAction::open_portal,
            "the network toggle explicitly starts the AP");
    nav.set_context(current, false, true, false);
    nav.handle(UiEvent::ok_long, 8);
    require(nav.screen == UiScreen::network && nav.take_action(output) == UiAction::none,
            "long OK leaves AP info while keeping the active portal open");
    nav.handle(UiEvent::ok_short, 9);
    require(nav.take_action(output) == UiAction::close_portal,
            "the same network toggle explicitly closes the AP");
}

static void home_control_tests() {
    UiNavigation nav;
    AcState current{0, AC_MODE_DRY, 24, AC_FAN_HIGH}, output;
    nav.reset(0);
    nav.set_context(current, false, false, false);
    nav.handle(UiEvent::left, 0);
    nav.handle(UiEvent::ok_short, 1);
    require(nav.screen == UiScreen::confirm_home && !nav.confirm_yes &&
                nav.take_action(output) == UiAction::none,
            "dashboard control starts an offline takeover prompt without sending IR");
    nav.set_context(current, false, true, false);
    require(nav.screen == UiScreen::confirm_home, "automatic portal leaves home takeover visible");
    nav.handle(UiEvent::ok_short, 2);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 2 &&
                nav.take_action(output) == UiAction::none,
            "default cancel returns to the highlighted control entry");
    nav.handle(UiEvent::ok_short, 3);
    nav.handle(UiEvent::right, 4);
    nav.handle(UiEvent::right_long, 4);
    require(nav.screen == UiScreen::confirm_home && nav.confirm_yes &&
                nav.take_action(output) == UiAction::none,
            "a long arrow cannot confirm remote ownership takeover");
    nav.handle(UiEvent::ok_long, 5);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 2 &&
                nav.take_action(output) == UiAction::none,
            "long OK cancels takeover even with confirm highlighted");
    auto confirm_takeover = [&]() {
        nav.handle(UiEvent::ok_short, 6);
        nav.handle(UiEvent::right, 7);
        nav.handle(UiEvent::ok_short, 8);
        nav.set_context(current, false, false, false);
        require(nav.screen != UiScreen::home_control &&
                    nav.take_action(output) == UiAction::take_local &&
                    nav.take_action(output) == UiAction::none,
                "home takeover requests only the owner change");
    };
    confirm_takeover();
    nav.set_context(current, false, false, false);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 2,
            "failed ownership save returns to the highlighted control entry");
    confirm_takeover();
    nav.set_context(current, true, false, false);
    nav.set_context(current, true, true, false);
    require(nav.screen == UiScreen::home_control && !nav.tick(6000),
            "confirmed homepage controls stay on screen while offline");
    nav.handle(UiEvent::right, 6100);
    require(nav.take_action(output) == UiAction::submit_state && output.temp == 25 &&
                output.power == 0 && output.mode == current.mode && output.fan == current.fan,
            "one right click raises only the setpoint, including when powered off");
    nav.set_context(output, true, false, false);
    nav.handle(UiEvent::ok_short, 6200);
    require(nav.take_action(output) == UiAction::submit_state && output.power == 1 &&
                output.temp == 25 && output.mode == current.mode && output.fan == current.fan,
            "one OK click toggles only power using the latest accepted state");
    nav.set_context(output, true, false, false);
    nav.handle(UiEvent::left, 6300);
    require(nav.take_action(output) == UiAction::submit_state && output.temp == 24 &&
                output.power == 1 && nav.take_action(output) == UiAction::none,
            "one left click lowers the setpoint exactly once");
    for (auto key : {UiEvent::left, UiEvent::right}) {
        current.temp = key == UiEvent::left ? 16 : 30;
        nav.set_context(current, true, false, true);
        nav.handle(key, 6400);
        require(nav.take_action(output) == UiAction::none, "temperature stops at both limits");
    }
    AcState accepted{AC_POWER_ON, AC_MODE_AUTO, 16, AC_FAN_MED};
    auto change_mode = [&](UiEvent key, uint8_t expected) {
        nav.set_context(accepted, true, false);
        nav.handle(key, 6450);
        require(nav.take_action(output) == UiAction::submit_state && output.mode == expected &&
                    output.power == AC_POWER_ON && output.temp == 16 && output.fan == AC_FAN_MED,
                "mode selection changes only the mode of the latest accepted shadow");
        accepted = output;
    };
    for (auto mode : {AC_MODE_COOL, AC_MODE_DRY, AC_MODE_FAN, AC_MODE_HEAT, AC_MODE_AUTO})
        change_mode(UiEvent::right_long, mode);
    for (auto mode : {AC_MODE_HEAT, AC_MODE_FAN, AC_MODE_DRY, AC_MODE_COOL, AC_MODE_AUTO})
        change_mode(UiEvent::left_long, mode);
    nav.set_context(current, true, false);
    nav.handle(UiEvent::ok_long, 6500);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 2 &&
                nav.take_action(output) == UiAction::leave_control &&
                nav.take_action(output) == UiAction::none,
            "long OK keeps control highlighted and requests handoff once");
    nav.handle(UiEvent::ok_short, 6600);
    require(nav.screen == UiScreen::home_control && nav.take_action(output) == UiAction::none,
            "existing local ownership enters control directly");
    nav.handle(UiEvent::ok_short, 6700);
    require(nav.take_action(output) == UiAction::submit_state && output.power == 1,
            "short OK toggles power after re-entering local control");
    nav.set_context(current, false, false);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 2 &&
                nav.take_action(output) == UiAction::none,
            "loss of local ownership returns to the highlighted control entry");
}

static void button_tests() {
    ButtonState key;
    key.reset(false, 0);
    require(key.sample(true, 10, true) == ButtonPress::none, "raw press waits");
    require(key.sample(false, 20, true) == ButtonPress::none, "press bounce ignored");
    require(key.sample(true, 25, true) == ButtonPress::none, "new stable interval");
    require(key.sample(true, 54, true) == ButtonPress::none, "29ms not stable");
    require(key.sample(true, 55, true) == ButtonPress::none, "stable down no short yet");
    require(key.sample(false, 100, true) == ButtonPress::none, "release debounced");
    require(key.sample(true, 110, true) == ButtonPress::none, "release bounce");
    key.sample(false, 120, true);
    require(key.sample(false, 150, true) == ButtonPress::short_press, "one short on release");
    require(key.sample(false, 180, true) == ButtonPress::none, "no duplicate short");
    key.sample(true, 200, true);
    key.sample(true, 230, true);
    require(key.sample(true, 999, true) == ButtonPress::none, "long threshold not early");
    require(key.sample(true, 1000, true) == ButtonPress::long_press,
            "one long exactly 800 ms after the debounced press began");
    require(key.sample(true, 3000, true) == ButtonPress::none, "held long does not repeat");
    key.sample(false, 3010, true);
    require(key.sample(false, 3040, true) == ButtonPress::none, "long release suppresses short");
    for (uint32_t duration : {799u, 800u, 820u, 829u}) {
        key.reset(false, 0);
        key.sample(true, 50, true);
        key.sample(true, 80, true);
        key.sample(false, 50 + duration, true);
        const auto expected = duration < 800 ? ButtonPress::short_press : ButtonPress::long_press;
        require(key.sample(false, 80 + duration, true) == expected,
                "release on the long-press boundary must not toggle power");
    }
    key.reset(true, 0);
    require(key.sample(true, 5000, true) == ButtonPress::none, "startup held ignored");
    key.sample(false, 5010, true);
    require(key.sample(false, 5040, true) == ButtonPress::none, "startup release ignored");
    key.sample(true, 5100, false);
    key.sample(true, 5130, false);
    require(key.sample(true, 7000, false) == ButtonPress::none, "arrows have no hold repeat");
    key.sample(false, 7010, false);
    require(key.sample(false, 7040, false) == ButtonPress::short_press, "held arrow changes once");
    key.reset(false, UINT32_MAX - 100);
    key.sample(true, UINT32_MAX - 50, true);
    key.sample(true, UINT32_MAX - 20, true);
    require(key.sample(true, 779, true) == ButtonPress::long_press, "long survives millis wrap");
    key.reset(false, UINT32_MAX - 20);
    key.sample(true, UINT32_MAX - 10, true);
    key.sample(true, 19, true);
    key.sample(false, 100, true);
    require(key.sample(false, 130, true) == ButtonPress::short_press, "debounce survives wrap");
    key.reset(false, 0);
    key.sample(true, 10, true);
    key.sample(true, 40, true);
    key.sample(false, 850, true);
    require(key.sample(false, 880, true) == ButtonPress::long_press,
            "slow scan long release not short");
    key.reset(false, 0);
    key.sample(true, 10, true);
    key.sample(true, 40, true);
    key.sample(true, 600, false);
    require(key.sample(true, 810, true) == ButtonPress::none,
            "a hold interrupted by a change of screen cannot send a long press");
    key.sample(false, 820, true);
    require(key.sample(false, 850, true) == ButtonPress::short_press,
            "an interrupted hold keeps release navigation");
}

static void overview_and_tools_tests() {
    UiNavigation nav;
    nav.reset(0);
    nav.handle(UiEvent::ok_short, 100);
    require(nav.screen == UiScreen::overview && nav.page == 0 && nav.automatic,
            "the first dashboard entry starts overview playback at page zero");
    require(!nav.tick(5099), "auto interval complete before advance");
    require(nav.tick(5100) && nav.page == 1, "five second automatic advance");
    nav.handle(UiEvent::left, 5200);
    require(nav.page == 0 && !nav.automatic, "left fixes previous page");
    nav.handle(UiEvent::left, 5300);
    require(nav.page == 3, "left wraps");
    require(!nav.tick(50000) && nav.page == 3, "hold never advances");
    nav.handle(UiEvent::right, 50100);
    require(nav.page == 0, "right wraps");
    uint32_t now = 50100;
    for (int page = 0; page < 4; ++page) {
        nav.handle(UiEvent::ok_short, ++now);
        require(nav.screen == UiScreen::overview && nav.automatic && nav.page == page &&
                    !nav.tick(now + 4999),
                "short OK resumes on every overview page with a fresh five seconds");
        now += 5000;
        require(nav.tick(now) && nav.page == (page + 1) % 4, "automatic playback wraps forward");
        nav.handle(UiEvent::ok_short, ++now);
        now += 5000;
        require(nav.screen == UiScreen::overview && !nav.automatic && !nav.tick(now),
                "short OK pauses on every overview page");
    }
    nav.handle(UiEvent::ok_short, ++now);
    nav.handle(UiEvent::right, ++now);
    require(nav.page == 1 && !nav.automatic, "right advances one page and pauses playback");
    nav.handle(UiEvent::ok_long, ++now);
    require(nav.screen == UiScreen::dashboard && nav.home_selection == 0 && !nav.tick(now),
            "long OK leaves playback with overview highlighted on the dashboard");
    nav.handle(UiEvent::ok_long, ++now);
    require(nav.screen == UiScreen::menu && !nav.tick(100000), "tools never auto advance");
    AcState current{0, 1, 24, 0}, output;
    nav.set_context(current, false, false);
    nav.handle(UiEvent::ok_short, 100100);
    require(nav.screen == UiScreen::confirm_local && !nav.confirm_yes,
            "physical control requires takeover confirmation defaulting to cancel");
    nav.handle(UiEvent::ok_short, 100200);
    require(nav.take_action(output) == UiAction::none && nav.screen == UiScreen::menu,
            "default confirmation is non-destructive");
    nav.handle(UiEvent::ok_short, 100300);
    nav.handle(UiEvent::right, 100400);
    nav.handle(UiEvent::ok_short, 100500);
    nav.set_context(current, false, false);
    require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::take_local,
            "old context before main reads the tool takeover does not resolve the request");
    nav.set_context(current, true, false);
    require(nav.screen == UiScreen::control, "successful takeover opens controls");
    nav.handle(UiEvent::right, 100600); // temperature
    nav.handle(UiEvent::ok_short, 100700);
    nav.handle(UiEvent::right, 100800);
    require(nav.draft.temp == 25 && current.temp == 24 && nav.take_action(output) == UiAction::none,
            "editing changes only the candidate");
    nav.handle(UiEvent::ok_long, 100900);
    require(nav.screen == UiScreen::control && nav.take_action(output) == UiAction::none,
            "cancel emits no command");
    nav.handle(UiEvent::ok_short, 101000);
    for (int i = 0; i < 30; ++i)
        nav.handle(UiEvent::left, 101100 + i);
    require(nav.draft.temp == 16, "temperature cannot drop below 16");
    for (int i = 0; i < 30; ++i)
        nav.handle(UiEvent::right, 101200 + i);
    require(nav.draft.temp == 30, "temperature cannot exceed 30");
    nav.handle(UiEvent::ok_short, 101300);
    require(nav.take_action(output) == UiAction::submit_state && output.temp == 30 &&
                output.power == 0 && output.mode == 1,
            "one confirmation submits the complete candidate");
    require(nav.take_action(output) == UiAction::none, "intent consumed exactly once");
    nav.handle(UiEvent::ok_long, 101400); // menu
    require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::leave_control &&
                nav.take_action(output) == UiAction::none,
            "long OK in tool controls requests handoff once");
    nav.handle(UiEvent::right, 101500); // network
    nav.handle(UiEvent::ok_short, 101600);
    require(nav.screen == UiScreen::network, "the network tool opens network settings");
    nav.handle(UiEvent::right, 101700);
    nav.handle(UiEvent::right, 101750); // reconnect
    nav.handle(UiEvent::ok_short, 101800);
    require(nav.take_action(output) == UiAction::reconnect && nav.screen == UiScreen::network,
            "network reconnect requests a retry from the network page");
    nav.handle(UiEvent::ok_long, 102100);
    require(nav.screen == UiScreen::menu, "long OK in network goes up to tools");
    nav.handle(UiEvent::right, 102300);
    nav.handle(UiEvent::right, 102400);
    nav.handle(UiEvent::ok_short, 102500);
    require(nav.screen == UiScreen::diagnostics, "diagnostics retained in menu");
    nav.handle(UiEvent::left, 102600);
    require(nav.detail == 5 && nav.page == 1,
            "left from WiFi wraps to boot without changing overview");
    nav.handle(UiEvent::right, 102700);
    require(nav.detail == 0, "diagnostics wrap forward");
    nav.request_factory_confirmation(102800);
    nav.handle(UiEvent::ok_short, 102900);
    require(nav.take_action(output) == UiAction::none, "BOOT reset request defaults to cancel");
    nav.request_factory_confirmation(103000);
    nav.handle(UiEvent::right, 103100);
    nav.handle(UiEvent::ok_short, 103200);
    require(nav.take_action(output) == UiAction::factory_reset,
            "only explicit confirmation resets");
    nav.handle(UiEvent::ok_long, 103300);
    require(nav.screen == UiScreen::dashboard, "long OK exits tools to the dashboard");
    nav.handle(UiEvent::ok_short, 103300);
    require(nav.screen == UiScreen::overview && nav.page == 0 && nav.automatic,
            "reopening a paused overview starts automatic playback at page zero");
    require(!nav.tick(108299) && nav.tick(108300), "reopening overview restarts its timer");
    nav.reset(UINT32_MAX - 1000);
    nav.handle(UiEvent::ok_short, UINT32_MAX - 1000);
    require(!nav.tick(3998) && nav.tick(3999), "auto survives wrap");
}

static void brand_navigation_tests() {
    for (bool local : {false, true}) {
        UiNavigation nav;
        AcState state;
        uint32_t now = 0;
        auto press = [&](UiEvent event) { nav.handle(event, ++now); };
        nav.reset(now);
        nav.set_context(state, local, false, false, 0x0F, false);
        press(UiEvent::ok_long);
        for (int i = 0; i < 3; ++i)
            press(UiEvent::right);
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::brand && nav.brand_draft == 0x0F &&
                    nav.take_action(state) == UiAction::none,
                "both owners can inspect their custom IR code without an ownership change");
        press(UiEvent::left);
        require(nav.brand_draft == 0x03, "left skips the gap before a custom code");
        press(UiEvent::right);
        require(nav.brand_draft == 0x0F, "browsing back can restore the original custom code");
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::menu && nav.take_action(state) == UiAction::none,
                "OK on the unchanged custom code never queues a save");
        press(UiEvent::ok_short);
        press(UiEvent::right);
        require(nav.brand_draft == 0x10 && nav.take_action(state) == UiAction::none,
                "right previews the next supported group without sending anything");
        press(UiEvent::ok_long);
        require(nav.screen == UiScreen::menu && nav.take_action(state) == UiAction::none,
                "long OK discards a changed brand");
        press(UiEvent::ok_short);
        require(nav.brand_draft == 0x0F, "reopening after cancel uses the actual code");
        press(UiEvent::right);
        press(UiEvent::right);
        nav.set_context(state, local, false, false, 0xB0, false);
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::menu && nav.take_action(state) == UiAction::save_brand &&
                    nav.brand_original == 0x0F && nav.brand_draft == 0x11 &&
                    nav.take_action(state) == UiAction::none,
                "save carries the edit-time value and chosen subcode exactly once across refresh");
        nav.set_context(state, local, false, false, 0xB0, true);
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::menu && nav.take_action(state) == UiAction::none,
                "repeated OK while the save is pending cannot launch a second edit");
        nav.set_context(state, local, false, false, 0xB0, false);
        press(UiEvent::ok_short);
        press(UiEvent::right);
        require(nav.brand_draft == 0x00, "right wraps from the last brand to the first");
        press(UiEvent::left);
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::menu && nav.take_action(state) == UiAction::none,
                "left wraps back to the current brand and unchanged OK emits nothing");
    }
}

static void advanced_control_tests() {
    UiNavigation fields;
    AcState output;
    fields.reset(0);
    fields.set_context(AcState{0, 0, 24, 0}, true, false);
    fields.handle(UiEvent::ok_long, 1);
    fields.handle(UiEvent::ok_short, 2);
    fields.handle(UiEvent::ok_short, 3);
    fields.handle(UiEvent::right, 4);
    fields.handle(UiEvent::ok_short, 5);
    require(fields.take_action(output) == UiAction::submit_state && output.power == 1 &&
                output.mode == 0 && output.temp == 24 && output.fan == 0,
            "power toggle submits all unchanged companion fields");
    fields.set_context(output, true, false);
    fields.handle(UiEvent::right, 6);
    fields.handle(UiEvent::right, 7);
    fields.handle(UiEvent::ok_short, 8);
    fields.handle(UiEvent::left, 9);
    fields.handle(UiEvent::ok_short, 10);
    require(fields.take_action(output) == UiAction::submit_state && output.mode == 4 &&
                output.power == 1,
            "mode wraps backward and retains power");
    fields.set_context(output, true, false);
    fields.handle(UiEvent::right, 11);
    fields.handle(UiEvent::ok_short, 12);
    fields.handle(UiEvent::left, 13);
    fields.handle(UiEvent::ok_short, 14);
    require(fields.take_action(output) == UiAction::submit_state && output.fan == 3 &&
                output.mode == 4,
            "fan wraps backward independently of mode");
    fields.handle(UiEvent::ok_long, 15);
    require(fields.take_action(output) == UiAction::leave_control, "leaving the tools control");
    fields.handle(UiEvent::left, 16);
    fields.handle(UiEvent::left, 17);
    fields.handle(UiEvent::ok_short, 18);
    require(fields.screen == UiScreen::confirm_remote && !fields.confirm_yes,
            "remote handoff defaults to cancel");
    fields.handle(UiEvent::right, 19);
    fields.handle(UiEvent::ok_short, 20);
    require(fields.take_action(output) == UiAction::resume_remote,
            "only explicit handoff confirmation emits resume");
}

static void boot_interrupt_tests() {
    for (auto interrupted : {UiScreen::home_control, UiScreen::control, UiScreen::edit}) {
        UiNavigation nav;
        AcState state, output;
        nav.reset(0);
        nav.set_context(state, true, false);
        nav.handle(interrupted == UiScreen::home_control ? UiEvent::left : UiEvent::ok_long, 1);
        nav.handle(UiEvent::ok_short, 2);
        if (interrupted == UiScreen::edit) {
            nav.handle(UiEvent::ok_short, 3);
            nav.handle(UiEvent::right, 4);
        }
        require(nav.screen == interrupted, "BOOT interrupts the active control or edit page");
        nav.request_factory_confirmation(5);
        nav.request_factory_confirmation(6);
        require(nav.screen == UiScreen::confirm_factory && !nav.confirm_yes &&
                    nav.take_action(output) == UiAction::leave_control &&
                    nav.take_action(output) == UiAction::none,
                "BOOT abandons the active session once and defaults factory reset to cancel");
        nav.request_factory_confirmation(7);
        nav.handle(UiEvent::ok_short, 8);
        require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::none,
                "reopening and cancelling factory confirmation has no ownership or reset effect");
    }
    UiNavigation nav;
    AcState state, output;
    nav.reset(0);
    nav.set_context(state, true, false);
    nav.handle(UiEvent::left, 1);
    nav.handle(UiEvent::ok_short, 2);
    nav.handle(UiEvent::ok_long, 3);
    nav.request_factory_confirmation(3); // BOOT and navigation are scanned before take_action.
    require(nav.screen == UiScreen::confirm_factory && !nav.confirm_yes &&
                nav.take_action(output) == UiAction::leave_control &&
                nav.take_action(output) == UiAction::none,
            "BOOT preserves an already queued exit during the same scan");
}

static void local_ownership_ack_tests() {
    for (auto target : {UiScreen::home_control, UiScreen::control}) {
        UiNavigation nav;
        AcState state{AC_POWER_OFF, AC_MODE_COOL, 24, AC_FAN_HIGH}, output;
        uint32_t now = 0;
        const bool home = target == UiScreen::home_control;
        const auto parent = home ? UiScreen::dashboard : UiScreen::menu;
        auto press = [&](UiEvent event) { nav.handle(event, ++now); };
        auto feedback = [&](bool local, bool local_ack_required) {
            nav.set_context(state, local, false, false, BRAND_MIDEA1, false, local_ack_required);
        };
        nav.reset(now);
        // A pending handoff and an unreadable boot record both require a durable LOCAL ack.
        feedback(true, true);
        press(home ? UiEvent::left : UiEvent::ok_long);
        press(UiEvent::ok_short);
        require(nav.screen == parent && nav.take_action(output) == UiAction::take_local &&
                    nav.take_action(output) == UiAction::none,
                "entering with unconfirmed local ownership requests one durable LOCAL save");
        feedback(true, true); // Saving LOCAL failed, even though the effective owner is local.
        require(nav.screen == parent && nav.take_action(output) == UiAction::none,
                "an unacknowledged save keeps the control entry available without sending an edit");
        press(UiEvent::ok_short);
        feedback(true, true); // Incidental refresh before main consumes the request.
        require(nav.screen == parent && nav.take_action(output) == UiAction::take_local,
                "retry requests only a mode change even after an intervening display refresh");
        feedback(true, false);
        require(nav.screen == target && nav.take_action(output) == UiAction::none,
                "acknowledging durable local ownership opens the originally selected controls");
        if (!home) press(UiEvent::ok_short); // Open the power editor.
        press(UiEvent::ok_short);
        require(nav.take_action(output) == UiAction::submit_state,
                "the controls accept local input after ownership is acknowledged");

        press(UiEvent::ok_long);
        require(nav.take_action(output) == UiAction::leave_control, "leaving the active session");
        feedback(true, false);
        press(UiEvent::ok_short);
        require(nav.screen == target && nav.take_action(output) == UiAction::none,
                "known LOCAL enters either control directly without another ownership save");

        if (!home) press(UiEvent::ok_short); // Interrupt a tool edit as well as home control.
        feedback(true, true);
        require(nav.screen == parent && nav.take_action(output) == UiAction::none,
                "a pending ownership update closes controls without another handoff request");
        press(UiEvent::ok_short);
        require(nav.take_action(output) == UiAction::take_local,
                "another entry needs cancellation");
        feedback(false, false); // Remote handoff completed before the request was processed.
        require(nav.screen == parent && nav.take_action(output) == UiAction::none,
                "remote ownership cannot acknowledge a local control entry");
        press(UiEvent::ok_short);
        require(nav.screen == (home ? UiScreen::confirm_home : UiScreen::confirm_local) &&
                    !nav.confirm_yes,
                "entry from remote still needs explicit takeover confirmation");
        nav.request_factory_confirmation(++now);
        press(UiEvent::ok_short);
        require(nav.screen == UiScreen::menu && nav.take_action(output) == UiAction::none,
                "BOOT during takeover confirmation leaves neither a handoff nor a reset request");
        press(UiEvent::ok_short); // Tool takeover confirmation.
        press(UiEvent::right);
        press(UiEvent::ok_short);
        nav.request_factory_confirmation(++now);
        require(!nav.confirm_yes && nav.take_action(output) == UiAction::none,
                "BOOT cancels a queued takeover before main consumes it");
    }
}

int main() {
    button_tests();
    dashboard_tests();
    home_control_tests();
    overview_and_tools_tests();
    offline_network_tests();
    advanced_control_tests();
    boot_interrupt_tests();
    local_ownership_ack_tests();
    brand_navigation_tests();
    std::puts("PASS: buttons, dashboard, overview, diagnostics, ownership, tools and network");
}
