#pragma once
#include <stdint.h>
#include "ac_state.h"

enum class ButtonPress { none, short_press, long_press };
enum class UiEvent { left, right, ok_short, ok_long, left_long, right_long };
enum class UiScreen {
    overview,
    home_control,
    menu,
    control,
    edit,
    network,
    ap_info,
    diagnostics,
    confirm_home,
    confirm_local,
    confirm_remote,
    confirm_factory,
    dashboard,
    brand
};
enum class UiAction {
    none,
    take_local,
    resume_remote,
    submit_state,
    open_portal,
    close_portal,
    reconnect,
    factory_reset,
    save_brand,
    leave_control
};

// No Arduino or control dependencies: all time and sampled levels are explicit.
class ButtonState {
  public:
    void reset(bool pressed, uint32_t now_ms);
    ButtonPress sample(bool pressed, uint32_t now_ms, bool allow_long);

  private:
    bool raw_ = false, stable_ = false, ready_ = true;
    bool active_ = false, long_allowed_ = false, long_sent_ = false;
    uint32_t raw_since_ = 0, down_since_ = 0;
};

struct UiNavigation {
    static constexpr uint8_t diagnostic_count = 6;
    static constexpr uint8_t tool_count = 6;
    static constexpr uint8_t brand_tool = 3;
    uint8_t home_selection = 0; // Overview, diagnostics, home control.
    uint8_t page = 0, detail = 0;
    uint8_t selection = 0;
    bool automatic = true, confirm_yes = false;
    UiScreen screen = UiScreen::dashboard;
    AcState draft;
    uint8_t brand_original = BRAND_MIDEA1, brand_draft = BRAND_MIDEA1;
    const char* brand_name() const; // nullptr for a custom code
    void reset(uint32_t now_ms);
    void handle(UiEvent event, uint32_t now_ms);
    bool tick(uint32_t now_ms);
    void restart_timer(uint32_t now_ms);
    // A pending handoff or unreadable ownership record requires main to confirm a LOCAL save.
    void set_context(const AcState& state, bool local_control, bool portal_active,
                     bool wifi_connected = true, uint8_t brand = BRAND_MIDEA1,
                     bool brand_pending = false, bool local_ack_required = false);
    UiAction take_action(AcState& state);
    void request_factory_confirmation(uint32_t now_ms);

  private:
    uint32_t last_switch_ = 0;
    AcState context_, submitted_;
    bool local_ = false, local_ack_required_ = false, portal_ = false;
    uint8_t brand_ = BRAND_MIDEA1;
    bool brand_pending_ = false;
    bool awaiting_takeover_ = false;
    UiAction pending_ = UiAction::none;
    void open(UiScreen target);
    void leave_page(UiScreen target);
    void enter_control(UiScreen target, bool confirmed = false);
};
