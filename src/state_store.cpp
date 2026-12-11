#include "state_store.h"
#include <Arduino.h>
#include <Preferences.h>
#include <nvs.h>

namespace {
constexpr const char* NVS_NAMESPACE = "acctl";
constexpr const char* KEY_STATE = "st_state";
constexpr const char* KEY_LOCAL = "ctl_local";
} // namespace

bool state_store_load(AcState& state) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) return false;
    bool remembered = false;
    if (prefs.getBytesLength(KEY_STATE) == 4) {
        uint8_t bytes[4];
        remembered = prefs.getBytes(KEY_STATE, bytes, sizeof(bytes)) == sizeof(bytes);
        if (remembered) state = {bytes[0], bytes[1], bytes[2], bytes[3]};
    } else if (prefs.isKey("st_power")) {
        // Read the old four-key representation without changing it at boot.
        remembered = true;
        state.power = (uint8_t)prefs.getUChar("st_power", state.power);
        state.mode = (uint8_t)prefs.getUChar("st_mode", state.mode);
        state.temp = (uint8_t)prefs.getUChar("st_temp", state.temp);
        state.fan = (uint8_t)prefs.getUChar("st_fan", state.fan);
    }
    prefs.end();
    return remembered;
}

bool state_store_save(const AcState& state) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) return false;
    const uint8_t bytes[] = {state.power, state.mode, state.temp, state.fan};
    const bool saved = prefs.putBytes(KEY_STATE, bytes, sizeof(bytes)) == sizeof(bytes);
    prefs.end();
    Serial.println(saved ? "[state] remembered AC state" : "[state] NVS write failed");
    return saved;
}

bool state_store_load_ownership(ControlOwnership& owner) {
    // Preferences getters collapse read/type errors into the supplied default.
    // Only a genuinely absent key may mean factory-default REMOTE.
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return false;
    uint8_t value = 0;
    const auto result = nvs_get_u8(handle, KEY_LOCAL, &value);
    nvs_close(handle);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        owner = ControlOwnership::remote;
        return true;
    }
    if (result != ESP_OK || value > static_cast<uint8_t>(ControlOwnership::local_pending))
        return false;
    owner = static_cast<ControlOwnership>(value);
    return true;
}

bool state_store_save_ownership(ControlOwnership owner) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) return false;
    const bool saved = prefs.putUChar(KEY_LOCAL, static_cast<uint8_t>(owner)) == 1;
    prefs.end();
    return saved;
}

void state_store_clear() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) return;
    prefs.remove(KEY_STATE);
    prefs.remove("st_power");
    prefs.remove("st_mode");
    prefs.remove("st_temp");
    prefs.remove("st_fan");
    prefs.end();
    Serial.println("[state] forgot the remembered AC state");
}
