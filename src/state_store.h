#pragma once
#include "ac_state.h"

// The AC state this gateway believes it has set (design 18.12 #2).
//
// An air conditioner cannot be read: the IR link is one-way, so this state is a
// *memory*, and a memory that dies with the power means a reboot leaves the
// gateway believing the AC is off while it is still humming away. The card then
// lies, and the next "temperature" press sends a full frame with power=0 --
// which really does switch the unit off. Persisting the state in NVS is what
// makes a reboot stop being a lie.
//
// Shares the "acctl" NVS namespace with the stored config, so the boot-time 'r'
// escape hatch (web_config_reset -> config_store_clear) wipes both together.

// Returns false when nothing has been remembered yet (first boot, or after a
// reset); `state` is then left untouched.
bool state_store_load(AcState& state);

// Atomically remember the four fields; false means persistence failed.
bool state_store_save(const AcState& state);

// The original ctl_local byte used 0/1. Store the deferred handback in that
// same byte so a reboot sees ownership and intent from one committed write.
enum class ControlOwnership : uint8_t { remote = 0, local = 1, local_pending = 2 };
// A missing key means remote. Read errors and unknown values leave owner untouched.
bool state_store_load_ownership(ControlOwnership& owner);
bool state_store_save_ownership(ControlOwnership owner);

// Forget the remembered state (factory reset of the app settings).
void state_store_clear();
