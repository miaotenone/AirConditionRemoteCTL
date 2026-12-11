#include <cstdio>
#include <cstdlib>
#include "ui_navigation.h"
static void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
int main() {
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
    require(key.sample(true, 1029, true) == ButtonPress::none, "long threshold not early");
    require(key.sample(true, 1030, true) == ButtonPress::long_press, "one long at threshold");
    require(key.sample(true, 3000, true) == ButtonPress::none, "held long does not repeat");
    key.sample(false, 3010, true);
    require(key.sample(false, 3040, true) == ButtonPress::none, "long release suppresses short");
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
    UiNavigation nav;
    nav.reset(100);
    require(!nav.tick(5099), "auto interval complete before advance");
    require(nav.tick(5100) && nav.page == 1, "five second automatic advance");
    nav.handle(UiEvent::left, 5200);
    require(nav.page == 0 && !nav.automatic, "left fixes previous page");
    nav.handle(UiEvent::left, 5300);
    require(nav.page == 3, "left wraps");
    require(!nav.tick(50000) && nav.page == 3, "hold never advances");
    nav.handle(UiEvent::right, 50100);
    require(nav.page == 0, "right wraps");
    nav.handle(UiEvent::ok_short, 50200);
    require(nav.automatic && !nav.tick(55199), "resume starts a fresh five seconds");
    nav.handle(UiEvent::ok_long, 55200);
    require(nav.screen == UiScreen::menu && !nav.tick(100000), "menu never auto advances");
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
    require(nav.take_action(output) == UiAction::take_local,
            "confirmed takeover emits intent without pretending persistence succeeded");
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
    nav.handle(UiEvent::right, 101500);   // network
    nav.handle(UiEvent::ok_short, 101600);
    require(nav.screen == UiScreen::network, "network settings available offline");
    nav.handle(UiEvent::right, 101700); // open AP
    nav.handle(UiEvent::ok_short, 101800);
    require(nav.take_action(output) == UiAction::open_portal && nav.screen == UiScreen::ap_info,
            "opening AP emits a non-destructive request");
    nav.set_context(current, true, true);
    nav.handle(UiEvent::ok_long, 101900);
    require(nav.take_action(output) == UiAction::close_portal && nav.screen == UiScreen::overview,
            "active AP hold closes and returns to overview");
    nav.handle(UiEvent::ok_long, 102100);
    nav.handle(UiEvent::right, 102300);
    nav.handle(UiEvent::right, 102400);
    nav.handle(UiEvent::ok_short, 102500);
    require(nav.screen == UiScreen::diagnostics, "diagnostics retained in menu");
    nav.handle(UiEvent::left, 102600);
    require(nav.detail == 5 && nav.page == 0,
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
    require(nav.screen == UiScreen::overview && nav.automatic, "exit restores original mode");
    require(!nav.tick(108299) && nav.tick(108300), "exit resets overview timer");
    nav.reset(UINT32_MAX - 1000);
    require(!nav.tick(3998) && nav.tick(3999), "auto survives wrap");
    UiNavigation fields;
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
    fields.handle(UiEvent::left, 16);
    fields.handle(UiEvent::left, 17);
    fields.handle(UiEvent::ok_short, 18);
    require(fields.screen == UiScreen::confirm_remote && !fields.confirm_yes,
            "remote handoff defaults to cancel");
    fields.handle(UiEvent::right, 19);
    fields.handle(UiEvent::ok_short, 20);
    require(fields.take_action(output) == UiAction::resume_remote,
            "only explicit handoff confirmation emits resume");
    std::puts("PASS: button debounce, long press, startup guard, navigation and wrap");
}
