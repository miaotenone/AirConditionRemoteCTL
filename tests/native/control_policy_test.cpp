#include <cstdio>
#include <cstdlib>
#include "control_policy.h"

static void require(bool value, const char* name) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        std::exit(1);
    }
}

int main() {
    require(control_command_allowed(false, ControlSource::remote), "remote accepts MQTT");
    require(!control_command_allowed(false, ControlSource::local), "local needs explicit takeover");
    require(control_command_allowed(false, ControlSource::protection), "remote retains protection");
    require(control_command_allowed(true, ControlSource::local), "local accepts physical control");
    require(!control_command_allowed(true, ControlSource::remote),
            "local rejects remote overwrite");
    require(!control_command_allowed(true, ControlSource::protection), "local rejects safety off");
    require(control_mode_transition_allowed(false, true, false), "offline takeover allowed");
    require(!control_mode_transition_allowed(true, false, false), "remote requires live contact");
    require(control_mode_transition_allowed(true, false, true), "healthy explicit return allowed");
    FailsafeStatus status{true, false, 100};
    require(control_failsafe_action(status, false, 300100, 300000, false) ==
                FailsafeAction::turn_off,
            "remote still turns off at five minutes");
    require(control_failsafe_action(status, false, 900100, 300000, true) == FailsafeAction::none,
            "local remains usable beyond off and reboot deadlines");
    require(control_failsafe_action(status, true, 900100, 300000, true) == FailsafeAction::none,
            "reconnection does not restore remote ownership");
    const auto local = control_reset_contact(true, false, 42);
    require(!local.armed && !local.tripped, "takeover clears stale SAFE OFF state");
    const auto remote = control_reset_contact(false, true, 500000);
    require(remote.armed && !remote.tripped && remote.last_contact_ms == 500000,
            "explicit return starts a fresh real contact deadline");
    std::puts("PASS: local ownership, remote gating and protection arbitration");
}
