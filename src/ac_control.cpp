#include "ac_control.h"

ControlCommitResult ac_control_commit(AcState& current, AcState requested, bool local_control,
                                      ControlSource source, AcControlEffects& effects) {
    if (!control_command_allowed(local_control, source)) return ControlCommitResult::rejected;
    ac_state_clamp(requested);
    if (source == ControlSource::local && current.power == requested.power &&
        current.mode == requested.mode && current.temp == requested.temp &&
        current.fan == requested.fan)
        return ControlCommitResult::unchanged;

    current = requested;
    const bool saved = effects.save(current);
    // A failed NVS write must not prevent an OFF frame or leave a stale UI.
    effects.send(current);
    effects.publish(current);
    return saved ? ControlCommitResult::persisted : ControlCommitResult::volatile_state;
}
