#pragma once
#include "ac_state.h"
#include "control_policy.h"

enum class ControlCommitResult { rejected, unchanged, persisted, volatile_state };

// Only the platform adapter knows NVS/UART/MQTT. Keeping their ordering here lets
// local keys and remote commands share exactly the same accepted-state path.
struct AcControlEffects {
    virtual ~AcControlEffects() = default;
    virtual bool save(const AcState& state) = 0;
    virtual void send(const AcState& state) = 0;
    virtual void publish(const AcState& state) = 0;
};

ControlCommitResult ac_control_commit(AcState& current, AcState requested, bool local_control,
                                      ControlSource source, AcControlEffects& effects);
