#include "control_policy.h"

bool control_command_allowed(bool local_control, ControlSource source) {
    return source == ControlSource::local ? local_control : !local_control;
}

bool control_mode_transition_allowed(bool current_local, bool target_local, bool healthy) {
    return !current_local || target_local || healthy;
}

FailsafeStatus control_reset_contact(bool local_control, bool healthy, uint32_t now_ms) {
    return {!local_control && healthy, false, now_ms};
}

FailsafeAction control_failsafe_action(const FailsafeStatus& status, bool healthy, uint32_t now_ms,
                                       uint32_t timeout_ms, bool local_control) {
    return local_control ? FailsafeAction::none
                         : failsafe_action(status, healthy, now_ms, timeout_ms);
}
