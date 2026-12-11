#pragma once
#include "failsafe.h"

enum class ControlSource { remote, local, protection };

bool control_command_allowed(bool local_control, ControlSource source);
bool control_mode_transition_allowed(bool current_local, bool target_local, bool healthy);
FailsafeStatus control_reset_contact(bool local_control, bool healthy, uint32_t now_ms);
FailsafeAction control_failsafe_action(const FailsafeStatus& status, bool healthy, uint32_t now_ms,
                                       uint32_t timeout_ms, bool local_control);
