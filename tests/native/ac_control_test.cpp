#include <cstdio>
#include <cstdlib>
#include <string>
#include "ac_control.h"

static void require(bool value, const char* name) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        std::exit(1);
    }
}

struct Effects : AcControlEffects {
    std::string calls;
    bool writable = true;
    AcState saved, sent, published;
    bool save(const AcState& state) override {
        calls += "save ";
        saved = state;
        return writable;
    }
    void send(const AcState& state) override {
        calls += "ir ";
        sent = state;
    }
    void publish(const AcState& state) override {
        calls += "mqtt";
        published = state;
    }
};

int main() {
    AcState state;
    AcState next{1, 1, 25, 2};
    Effects effects;
    require(ac_control_commit(state, next, true, ControlSource::local, effects) ==
                ControlCommitResult::persisted,
            "offline local command is committed");
    require(effects.calls == "save ir mqtt" && state.power == 1 && state.temp == 25 &&
                effects.saved.fan == 2 && effects.sent.temp == 25 && effects.published.power == 1,
            "one command preserves state and effect order");
    effects.calls.clear();
    require(ac_control_commit(state, next, true, ControlSource::local, effects) ==
                    ControlCommitResult::unchanged &&
                effects.calls.empty(),
            "unchanged local confirmation does not wear flash or transmit");
    next.temp = 29;
    require(ac_control_commit(state, next, true, ControlSource::remote, effects) ==
                    ControlCommitResult::rejected &&
                effects.calls.empty() && state.temp == 25,
            "stale remote command has no effects during takeover");
    next.power = 0;
    require(ac_control_commit(state, next, true, ControlSource::protection, effects) ==
                    ControlCommitResult::rejected &&
                state.power == 1,
            "protection cannot undo takeover");
    next = state;
    require(ac_control_commit(state, next, false, ControlSource::remote, effects) ==
                    ControlCommitResult::persisted &&
                effects.calls == "save ir mqtt",
            "same-value MQTT command still sends immediate full state");
    effects.calls.clear();
    effects.writable = false;
    next = {0, 255, 255, 255};
    require(ac_control_commit(state, next, false, ControlSource::protection, effects) ==
                ControlCommitResult::volatile_state,
            "persistence failure is reported, not claimed saved");
    require(effects.calls == "save ir mqtt" && effects.sent.power == 0 && state.temp == 30 &&
                state.mode == 4 && state.fan == 3,
            "storage failure does not prevent safety off and values are clamped");
    std::puts("PASS: common command submission, persistence and IR ordering");
}
