#include "ui_navigation.h"

static constexpr uint32_t DEBOUNCE_MS = 30;
static constexpr uint32_t LONG_PRESS_MS = 800;
static constexpr uint32_t PAGE_MS = 5000;

void ButtonState::reset(bool pressed, uint32_t now_ms) {
    raw_ = stable_ = pressed;
    ready_ = !pressed;
    active_ = long_sent_ = false;
    raw_since_ = down_since_ = now_ms;
}

ButtonPress ButtonState::sample(bool pressed, uint32_t now_ms, bool allow_long) {
    if (pressed != raw_) {
        raw_ = pressed;
        raw_since_ = now_ms;
    }
    if (raw_ != stable_ && (uint32_t)(now_ms - raw_since_) >= DEBOUNCE_MS) {
        stable_ = raw_;
        if (stable_) {
            down_since_ = now_ms;
            active_ = ready_;
            long_sent_ = false;
        } else {
            ready_ = true;
            if (active_) {
                active_ = false;
                if (long_sent_) return ButtonPress::none;
                // If a slow loop missed the held threshold, still never turn
                // a long OK into a short OK. Stop timing at the raw release.
                if (allow_long && (uint32_t)(raw_since_ - down_since_) >= LONG_PRESS_MS)
                    return ButtonPress::long_press;
                return ButtonPress::short_press;
            }
        }
    }
    if (stable_ && raw_ && active_ && allow_long && !long_sent_ &&
        (uint32_t)(now_ms - down_since_) >= LONG_PRESS_MS) {
        long_sent_ = true;
        return ButtonPress::long_press;
    }
    return ButtonPress::none;
}

void UiNavigation::reset(uint32_t now_ms) {
    page = detail = 0;
    selection = 0;
    automatic = true;
    screen = UiScreen::overview;
    confirm_yes = false;
    pending_ = UiAction::none;
    restart_timer(now_ms);
}

void UiNavigation::restart_timer(uint32_t now_ms) {
    last_switch_ = now_ms;
}

void UiNavigation::open(UiScreen target) {
    screen = target;
    selection = 0;
    confirm_yes = false;
}

void UiNavigation::set_context(const AcState& state, bool local_control, bool portal_active,
                               bool wifi_connected) {
    context_ = state;
    // Do not pretend a mode request succeeded until the application persisted it.
    if (!local_ && local_control && screen == UiScreen::menu) open(UiScreen::control);
    local_ = local_control;
    portal_ = portal_active;
    wifi_ = wifi_connected;
}

UiAction UiNavigation::take_action(AcState& state) {
    const UiAction result = pending_;
    pending_ = UiAction::none;
    state = submitted_;
    return result;
}

void UiNavigation::request_factory_confirmation(uint32_t now_ms) {
    open(UiScreen::confirm_factory);
    restart_timer(now_ms);
}

void UiNavigation::request_ap_info(uint32_t now_ms) {
    // An automatically opened first-boot portal must not interrupt an edit.
    if (screen == UiScreen::overview) open(UiScreen::ap_info);
    restart_timer(now_ms);
}

void UiNavigation::handle(UiEvent event, uint32_t now_ms) {
    restart_timer(now_ms);
    if (event == UiEvent::ok_long) {
        if (screen == UiScreen::overview && !wifi_) {
            pending_ = UiAction::open_portal;
            open(UiScreen::ap_info);
        } else if (screen == UiScreen::ap_info && portal_) {
            pending_ = UiAction::close_portal;
            open(UiScreen::overview);
        } else if (screen == UiScreen::overview)
            open(UiScreen::menu);
        else if (screen == UiScreen::menu)
            open(UiScreen::overview);
        else if (screen == UiScreen::edit)
            screen = UiScreen::control;
        else if (screen == UiScreen::ap_info)
            screen = UiScreen::network;
        else
            open(UiScreen::menu);
        return;
    }
    const bool arrow = event == UiEvent::left || event == UiEvent::right;
    const int step = event == UiEvent::left ? -1 : 1;
    if (screen == UiScreen::overview) {
        if (arrow) {
            page = (uint8_t)((page + 4 + step) % 4);
            automatic = false;
        } else
            automatic = !automatic;
        return;
    }
    if (screen == UiScreen::diagnostics) {
        if (arrow) detail = (uint8_t)((detail + diagnostic_count + step) % diagnostic_count);
        return;
    }
    if (screen == UiScreen::ap_info) {
        if (!arrow) screen = UiScreen::network;
        return;
    }
    if (screen == UiScreen::confirm_local || screen == UiScreen::confirm_remote ||
        screen == UiScreen::confirm_factory) {
        if (arrow)
            confirm_yes = !confirm_yes;
        else {
            if (confirm_yes)
                pending_ = screen == UiScreen::confirm_local    ? UiAction::take_local
                           : screen == UiScreen::confirm_remote ? UiAction::resume_remote
                                                                : UiAction::factory_reset;
            open(UiScreen::menu);
        }
        return;
    }
    if (screen == UiScreen::edit) {
        if (!arrow) {
            submitted_ = draft;
            pending_ = UiAction::submit_state;
            screen = UiScreen::control;
        } else if (selection == 0)
            draft.power = draft.power ? 0 : 1;
        else if (selection == 1) {
            int temp = (int)draft.temp + step;
            draft.temp = (uint8_t)(temp < 16 ? 16 : temp > 30 ? 30 : temp);
        } else if (selection == 2)
            draft.mode = (uint8_t)((draft.mode + 5 + step) % 5);
        else if (selection == 3)
            draft.fan = (uint8_t)((draft.fan + 4 + step) % 4);
        return;
    }
    const uint8_t count = screen == UiScreen::network ? 4 : 5;
    if (arrow) {
        selection = (uint8_t)((selection + count + step) % count);
        return;
    }
    if (screen == UiScreen::menu) {
        switch (selection) {
        case 0:
            open(local_ ? UiScreen::control : UiScreen::confirm_local);
            break;
        case 1:
            open(UiScreen::network);
            break;
        case 2:
            open(UiScreen::diagnostics);
            break;
        case 3:
            open(UiScreen::confirm_remote);
            break;
        case 4:
            open(UiScreen::confirm_factory);
            break;
        }
    } else if (screen == UiScreen::control) {
        if (selection == 4)
            open(UiScreen::menu);
        else {
            draft = context_;
            screen = UiScreen::edit;
        }
    } else if (screen == UiScreen::network) {
        switch (selection) {
        case 0:
            screen = UiScreen::ap_info;
            break;
        case 1:
            pending_ = portal_ ? UiAction::close_portal : UiAction::open_portal;
            screen = UiScreen::ap_info;
            break;
        case 2:
            pending_ = UiAction::reconnect;
            break;
        case 3:
            open(UiScreen::menu);
            break;
        }
    }
}

bool UiNavigation::tick(uint32_t now_ms) {
    if (!automatic || screen != UiScreen::overview || (uint32_t)(now_ms - last_switch_) < PAGE_MS)
        return false;
    page = (uint8_t)((page + 1) % 4);
    restart_timer(now_ms);
    return true;
}
