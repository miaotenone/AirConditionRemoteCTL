#pragma once
#include <stdint.h>
#include "ac_state.h"

enum class ButtonPress { none, short_press, long_press };
enum class UiEvent { left, right, ok_short, ok_long };
enum class UiScreen {
    overview,
    menu,
    control,
    edit,
    network,
    ap_info,
    diagnostics,
    confirm_local,
    confirm_remote,
    confirm_factory
};
enum class UiAction {
    none,
    take_local,
    resume_remote,
    submit_state,
    open_portal,
    close_portal,
    reconnect,
    factory_reset
};

// No Arduino or control dependencies: all time and sampled levels are explicit.
class ButtonState {
  public:
    void reset(bool pressed, uint32_t now_ms);
    ButtonPress sample(bool pressed, uint32_t now_ms, bool allow_long);

  private:
    bool raw_ = false, stable_ = false, ready_ = true;
    bool active_ = false, long_sent_ = false;
    uint32_t raw_since_ = 0, down_since_ = 0;
};

struct UiNavigation {
    static constexpr uint8_t diagnostic_count = 6;
    uint8_t page = 0, detail = 0;
    uint8_t selection = 0;
    bool automatic = true, confirm_yes = false;
    UiScreen screen = UiScreen::overview;
    AcState draft;
    void reset(uint32_t now_ms);
    void handle(UiEvent event, uint32_t now_ms);
    bool tick(uint32_t now_ms);
    void restart_timer(uint32_t now_ms);
    void set_context(const AcState& state, bool local_control, bool portal_active,
                     bool wifi_connected = true);
    UiAction take_action(AcState& state);
    void request_factory_confirmation(uint32_t now_ms);
    void request_ap_info(uint32_t now_ms);

  private:
    uint32_t last_switch_ = 0;
    AcState context_, submitted_;
    bool local_ = false, portal_ = false, wifi_ = true;
    UiAction pending_ = UiAction::none;
    void open(UiScreen target);
};
