#include "ui_navigation.h"
#include "ir_brands.h"

static constexpr uint32_t DEBOUNCE_MS = 30;
static constexpr uint32_t LONG_PRESS_MS = 800;
static constexpr uint32_t PAGE_MS = 5000;

static uint8_t step_temperature(uint8_t current, int step) {
    const int temp = current + step;
    return (uint8_t)(temp < 16 ? 16 : temp > 30 ? 30 : temp);
}

static uint8_t step_mode(uint8_t current, int step) {
    return (uint8_t)((current + 5 + step) % 5);
}

static bool in_control_session(UiScreen screen) {
    return screen == UiScreen::home_control || screen == UiScreen::control ||
           screen == UiScreen::edit;
}

void ButtonState::reset(bool pressed, uint32_t now_ms) {
    raw_ = stable_ = pressed;
    ready_ = !pressed;
    active_ = long_allowed_ = long_sent_ = false;
    raw_since_ = down_since_ = now_ms;
}

ButtonPress ButtonState::sample(bool pressed, uint32_t now_ms, bool allow_long) {
    if (pressed != raw_) {
        raw_ = pressed;
        raw_since_ = now_ms;
        if (pressed && !stable_) long_allowed_ = allow_long;
    }
    // Returning to home control mid-gesture must not promote a release-only arrow to a hold.
    if (!allow_long) long_allowed_ = false;
    if (raw_ != stable_ && (uint32_t)(now_ms - raw_since_) >= DEBOUNCE_MS) {
        stable_ = raw_;
        if (stable_) {
            down_since_ = raw_since_; // debounce validates the edge, including its timestamp
            active_ = ready_;
            long_sent_ = false;
        } else {
            ready_ = true;
            if (active_) {
                active_ = false;
                if (long_sent_) return ButtonPress::none;
                // A slow scan may miss the held threshold. Stop timing at the raw release.
                if (long_allowed_ && (uint32_t)(raw_since_ - down_since_) >= LONG_PRESS_MS)
                    return ButtonPress::long_press;
                return ButtonPress::short_press;
            }
        }
    }
    if (stable_ && raw_ && active_ && long_allowed_ && !long_sent_ &&
        (uint32_t)(now_ms - down_since_) >= LONG_PRESS_MS) {
        long_sent_ = true;
        return ButtonPress::long_press;
    }
    return ButtonPress::none;
}

void UiNavigation::reset(uint32_t now_ms) {
    home_selection = page = detail = 0;
    automatic = true;
    open(UiScreen::dashboard);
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
    awaiting_takeover_ = false;
    if (target == UiScreen::overview) {
        page = 0;
        automatic = true;
    } else if (target == UiScreen::diagnostics) {
        detail = 0;
    }
}

// User navigation away from a control session also requests an ownership handoff.
void UiNavigation::leave_page(UiScreen target) {
    if (in_control_session(screen))
        pending_ = UiAction::leave_control;
    else if (awaiting_takeover_ && pending_ == UiAction::take_local)
        pending_ = UiAction::none;
    open(target);
}

void UiNavigation::enter_control(UiScreen target, bool confirmed) {
    const bool home = target == UiScreen::home_control;
    if (!local_ && !confirmed) {
        open(home ? UiScreen::confirm_home : UiScreen::confirm_local);
    } else if (confirmed || local_ack_required_) {
        open(home ? UiScreen::dashboard : UiScreen::menu);
        pending_ = UiAction::take_local;
        awaiting_takeover_ = true;
    } else {
        open(target);
    }
}

void UiNavigation::set_context(const AcState& state, bool local_control, bool portal_active,
                               bool /*wifi_connected*/, uint8_t brand, bool brand_pending,
                               bool local_ack_required) {
    context_ = state;
    brand_ = brand;
    brand_pending_ = brand_pending;
    local_ = local_control;
    local_ack_required_ = local_ack_required;
    portal_ = portal_active;
    const bool can_edit = local_ && !local_ack_required_;
    if (awaiting_takeover_ && pending_ != UiAction::take_local) {
        // Only a refresh after main takes the request can acknowledge its save.
        awaiting_takeover_ = false;
        if (can_edit)
            open(screen == UiScreen::dashboard ? UiScreen::home_control : UiScreen::control);
    } else if (!can_edit && in_control_session(screen)) {
        open(screen == UiScreen::home_control ? UiScreen::dashboard : UiScreen::menu);
    }
}

const char* UiNavigation::brand_name() const {
    for (const auto& group : ir_brand_groups)
        if (brand_draft >= group.first && brand_draft <= group.last) return group.name;
    return nullptr;
}

UiAction UiNavigation::take_action(AcState& state) {
    const UiAction result = pending_;
    pending_ = UiAction::none;
    state = submitted_;
    return result;
}

void UiNavigation::request_factory_confirmation(uint32_t now_ms) {
    leave_page(UiScreen::confirm_factory);
    restart_timer(now_ms);
}

void UiNavigation::handle(UiEvent event, uint32_t now_ms) {
    const bool long_arrow = event == UiEvent::left_long || event == UiEvent::right_long;
    if (long_arrow && screen != UiScreen::home_control) return;
    restart_timer(now_ms);
    if (event == UiEvent::ok_long) {
        switch (screen) {
        case UiScreen::overview:
        case UiScreen::diagnostics:
        case UiScreen::home_control:
        case UiScreen::confirm_home:
        case UiScreen::menu:
            leave_page(UiScreen::dashboard);
            break;
        case UiScreen::edit:
            screen = UiScreen::control;
            break;
        case UiScreen::ap_info:
            screen = UiScreen::network;
            break;
        case UiScreen::brand:
            screen = UiScreen::menu;
            break;
        default:
            leave_page(UiScreen::menu);
            break;
        }
        return;
    }
    const bool arrow = event == UiEvent::left || event == UiEvent::right;
    const int step = event == UiEvent::left || event == UiEvent::left_long ? -1 : 1;
    if (screen == UiScreen::dashboard) {
        if (arrow)
            home_selection = (uint8_t)((home_selection + 3 + step) % 3);
        else if (home_selection == 0)
            open(UiScreen::overview);
        else if (home_selection == 1)
            open(UiScreen::diagnostics);
        else
            enter_control(UiScreen::home_control);
        return;
    }
    if (screen == UiScreen::overview) {
        if (arrow) {
            page = (uint8_t)((page + 4 + step) % 4);
            automatic = false;
        } else
            automatic = !automatic;
        return;
    }
    if (screen == UiScreen::home_control) {
        submitted_ = context_;
        if (long_arrow) {
            submitted_.mode = step_mode(context_.mode, step);
        } else if (arrow) {
            submitted_.temp = step_temperature(context_.temp, step);
            if (submitted_.temp == context_.temp) return;
        } else {
            submitted_.power = context_.power ? 0 : 1;
        }
        pending_ = UiAction::submit_state;
        return;
    }
    if (screen == UiScreen::diagnostics) {
        if (arrow)
            detail = (uint8_t)((detail + diagnostic_count + step) % diagnostic_count);
        else
            open(UiScreen::menu);
        return;
    }
    if (screen == UiScreen::ap_info) {
        if (!arrow) screen = UiScreen::network;
        return;
    }
    if (screen == UiScreen::brand) {
        if (brand_pending_) return;
        if (arrow) {
            // The original byte is also selectable when it lies in a catalog gap.
            do {
                brand_draft = (uint8_t)(brand_draft + step);
            } while (brand_draft != brand_original && !brand_name());
        } else {
            if (brand_draft != brand_original) pending_ = UiAction::save_brand;
            screen = UiScreen::menu;
        }
        return;
    }
    if (screen == UiScreen::confirm_local || screen == UiScreen::confirm_home ||
        screen == UiScreen::confirm_remote || screen == UiScreen::confirm_factory) {
        const bool from_home = screen == UiScreen::confirm_home;
        if (arrow)
            confirm_yes = !confirm_yes;
        else if (confirm_yes && (from_home || screen == UiScreen::confirm_local))
            enter_control(from_home ? UiScreen::home_control : UiScreen::control, true);
        else {
            if (confirm_yes)
                pending_ = screen == UiScreen::confirm_remote ? UiAction::resume_remote
                                                              : UiAction::factory_reset;
            open(from_home ? UiScreen::dashboard : UiScreen::menu);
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
        else if (selection == 1)
            draft.temp = step_temperature(draft.temp, step);
        else if (selection == 2)
            draft.mode = step_mode(draft.mode, step);
        else if (selection == 3)
            draft.fan = (uint8_t)((draft.fan + 4 + step) % 4);
        return;
    }
    const uint8_t count = screen == UiScreen::menu      ? tool_count
                          : screen == UiScreen::network ? 4
                                                        : 5;
    if (arrow) {
        selection = (uint8_t)((selection + count + step) % count);
        return;
    }
    if (screen == UiScreen::menu) {
        switch (selection) {
        case 0:
            enter_control(UiScreen::control);
            break;
        case 1:
            open(UiScreen::network);
            break;
        case 2:
            open(UiScreen::diagnostics);
            break;
        case brand_tool:
            if (!brand_pending_) {
                brand_original = brand_draft = brand_;
                screen = UiScreen::brand;
            }
            break;
        case 4:
            open(UiScreen::confirm_remote);
            break;
        case 5:
            open(UiScreen::confirm_factory);
            break;
        }
    } else if (screen == UiScreen::control) {
        if (selection == 4)
            leave_page(UiScreen::menu);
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
