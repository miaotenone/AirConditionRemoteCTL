#include <cstdio>
#include <cstdlib>
#include <Preferences.h>
#include "state_store.h"

static void require(bool value, const char* message) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
int main() {
    bool local = true;
    require(state_store_load_local(local) && !local, "fresh device defaults to remote");
    require(state_store_save_local(true), "takeover persisted successfully");
    local = false;
    require(state_store_load_local(local) && local, "ordinary reboot retains local ownership");
    nvs_read_ok = false;
    require(!state_store_load_local(local), "key read failure cannot silently enable remote");
    nvs_read_ok = true;
    nvs_data["ctl_local"] = {1, 0};
    require(!state_store_load_local(local), "wrong ownership key type is rejected");
    nvs_data["ctl_local"] = {2};
    require(!state_store_load_local(local), "invalid ownership encoding is rejected");
    nvs_data["ctl_local"] = {1};
    nvs_write_ok = false;
    require(!state_store_save_local(false), "failed resume write is not acknowledged");
    require(state_store_load_local(local) && local, "failed resume retains persisted local");
    nvs_open_ok = false;
    require(!state_store_load_local(local) && !state_store_save_local(false),
            "open failures surfaced");
    nvs_open_ok = nvs_write_ok = true;
    AcState state{1, 4, 29, 3}, loaded;
    require(state_store_save(state) && state_store_load(loaded), "state save load succeeds");
    require(loaded.power == 1 && loaded.mode == 4 && loaded.temp == 29 && loaded.fan == 3,
            "all state fields survive restart");
    nvs_write_ok = false;
    require(!state_store_save(AcState{0, 1, 16, 0}), "failed state save is reported");
    require(state_store_load(loaded) && loaded.power == 1 && loaded.temp == 29,
            "failed atomic write cannot replace previous state");
    nvs_write_ok = true;
    state_store_clear();
    loaded.temp = 22;
    require(!state_store_load(loaded) && loaded.temp == 22,
            "clear leaves caller defaults unchanged");
    nvs_data["st_power"] = {1};
    nvs_data["st_mode"] = {2};
    nvs_data["st_temp"] = {26};
    nvs_data["st_fan"] = {1};
    require(state_store_load(loaded) && loaded.power == 1 && loaded.mode == 2 &&
                loaded.temp == 26 && loaded.fan == 1,
            "legacy shadow state is preserved on upgrade");
    std::puts("PASS: checked ownership persistence and atomic AC shadow storage");
}
