#include <cstdio>
#include <cstdlib>
#include <string>
#include "../../src/main.cpp"

static void require(bool value, const char* name) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        std::exit(1);
    }
}
static bool ir_ready = false, buttons_ready = false, store_ok = true;
static ControlOwnership persisted_owner = ControlOwnership::remote;
static bool boot_hold = false, worker_local = false;
static bool mode_open_ok = true;
static bool config_pending = false;
static const char* configured_broker = "broker.example";
static bool pop_config_race = false;
static uint32_t command_generation = 1;
static unsigned ir_count = 0, writes = 0, mode_writes = 0, resets = 0, portal_requests = 0;
static unsigned display_updates = 0;
static std::string effects;
static DisplayInfo shown;
static UiAction ui_action = UiAction::none;
static AcState ui_state;
static bool brand_request_available = true, brand_result_ready = false, brand_saved = false;
static uint8_t expected_brand, requested_brand, published_brand, frame_brand;
static uint8_t committed_brand = BRAND_GREE1;
static NetworkSnapshot network;
static bool NetworkSnapshot::* drop_after_loop_snapshot = nullptr;
static AcCommandHandler handler;
void boot_diag_begin() {}
void boot_diag_screen(const char*) {}
unsigned boot_diag_count() {
    return 1;
}
const char* boot_diag_reason() {
    return "SW";
}
bool boot_diag_power_cycled() {
    return false;
}
bool config_store_load(AppConfig& cfg) {
    cfg.wifi_ssid = "saved-network";
    cfg.mqtt_host = configured_broker;
    cfg.mqtt_port = 21883;
    return true;
}
bool state_store_load(AcState& state) {
    state = {1, 1, 24, 0};
    return true;
}
bool state_store_save(const AcState&) {
    ++writes;
    effects += "save ";
    return store_ok;
}
bool state_store_load_ownership(ControlOwnership& owner) {
    if (!mode_open_ok) return false;
    owner = persisted_owner;
    return true;
}
bool state_store_save_ownership(ControlOwnership owner) {
    ++mode_writes;
    if (!store_ok) return false;
    persisted_owner = owner;
    return true;
}
void display_begin() {}
void display_lines(const char*, const char*, const char*, const char*) {}
void display_show_info(const DisplayInfo& info) {
    ++display_updates;
    shown = info;
}
void display_tick() {}
void display_brand_choice(uint8_t& expected, uint8_t& desired) {
    expected = BRAND_MIDEA1;
    desired = BRAND_GREE1;
}
UiAction display_take_action(AcState& state) {
    state = ui_state;
    auto result = ui_action;
    ui_action = UiAction::none;
    return result;
}
void display_request_factory_confirmation() {
    effects += "confirm ";
}
void buttons_begin() {
    buttons_ready = true;
}
void buttons_loop() {}
void ir_module_begin() {
    ir_ready = true;
}
void ir_module_send(const uint8_t* frame, size_t) {
    frame_brand = frame[5];
    ++ir_count;
    effects += "ir ";
}
void dht_begin() {}
bool dht_read(int&, int&) {
    return false;
}
bool reset_button_hold_detected() {
    bool held = boot_hold;
    boot_hold = false;
    return held;
}
void web_config_run(AppConfig&) {
    require(false, "startup cannot enter blocking portal");
}
bool web_config_reset() {
    require(false, "physical BOOT must never directly erase");
    return false;
}
bool serial_console_poll(AppConfig&) {
    require(false, "serial network work must stay off main");
    return false;
}
void net_set_command_handler(AcCommandHandler cb) {
    handler = cb;
}
void net_begin(const AppConfig&) {
    require(ir_ready && buttons_ready, "keys and IR ready before any network startup");
}
void net_loop() {
    if (drop_after_loop_snapshot) {
        network.*drop_after_loop_snapshot = false;
        drop_after_loop_snapshot = nullptr;
    }
    if (!pop_config_race) return;
    pop_config_race = false;
    handler("{\"temp\":26}", 11, command_generation);
    // Worker commit after pop, before main consumes config and executes.
    ++command_generation;
    configured_broker = "replacement.example";
    network.mqtt_connected = false;
    network.mqtt_last_error = 0;
    config_pending = true;
}
bool net_command_current(uint32_t generation) {
    return !worker_local && !config_pending && generation == command_generation;
}
NetworkSnapshot net_snapshot() {
    return network;
}
void net_set_local_control(bool local) {
    if (local == worker_local) return;
    ++command_generation;
    network.mqtt_connected = false;
    worker_local = local;
}
void net_request_portal(bool) {
    ++portal_requests;
}
void net_request_reconnect() {}
bool net_request_brand(uint8_t expected, uint8_t desired) {
    expected_brand = expected;
    requested_brand = desired;
    return brand_request_available;
}
bool net_take_brand_result(bool& saved) {
    if (!brand_result_ready) return false;
    brand_result_ready = false;
    saved = brand_saved;
    return true;
}
void net_request_factory_reset() {
    ++resets;
}
bool net_take_config(AppConfig& cfg, NetworkSnapshot& snapshot) {
    if (!config_pending) return false;
    cfg.brand = committed_brand;
    cfg.mqtt_host = configured_broker;
    snapshot = network;
    config_pending = false;
    if (cfg.mqtt_host == "replacement.example") {
        // A second commit can arrive before main displays the first one.
        configured_broker = "third.example";
        network.mqtt_last_error = 5;
        config_pending = true;
    }
    return true;
}
bool net_connected() {
    return network.mqtt_connected;
}
bool net_service_alive() {
    return network.service_alive;
}
HeartbeatSnapshot net_heartbeat_snapshot() {
    return {false, 0};
}
void net_publish_state(const AppConfig& cfg, const AcState&, bool) {
    published_brand = cfg.brand;
    effects += "mqtt ";
}
void net_publish_env(const AppConfig&, int, int, bool) {}
bool net_publish_event(const AppConfig&, const char*, const AcState&) {
    effects += "event ";
    return true;
}
bool net_time_synced() {
    return false;
}

static void command(const char* payload) {
    handler(payload, std::strlen(payload), command_generation);
    loop();
}

static void act(UiAction action) {
    ui_action = action;
    loop();
}

static void test_control_exit() {
    network.wifi_connected = network.mqtt_connected = network.service_alive = true;
    act(UiAction::take_local);
    require(
        shown.local_control && shown.wifi_connected && !shown.mqtt_connected && shown.service_alive,
        "takeover notice reflects the fenced MQTT stream and the existing heartbeat immediately");
    network.mqtt_connected = true; // worker has established the local-mode subscription
    const auto local_generation = command_generation;
    const auto saved = mode_writes;
    const auto ac_writes = writes, frames = ir_count;
    const AcState ac = g_state;
    g_failsafe_report = true;
    effects.clear();
    ui_action = UiAction::leave_control;
    command("{\"temp\":16}");
    require(persisted_owner == ControlOwnership::remote && !worker_local && !shown.local_control &&
                !shown.remote_pending && mode_writes == saved + 1 &&
                command_generation == local_generation + 1,
            "healthy exit commits one remote handback and advances the worker epoch");
    require(!shown.mqtt_connected && shown.service_alive && shown.failsafe_armed,
            "handback notice shows MQTT reconnecting with protection armed by pre-handoff contact");
    require(writes == ac_writes && frames == ir_count && g_state.temp == ac.temp &&
                g_state.power == ac.power && g_state.mode == ac.mode && g_state.fan == ac.fan &&
                effects.find("event ") == std::string::npos && g_failsafe.armed &&
                !g_failsafe.tripped,
            "handback drops the pre-handoff command and report and starts a fresh contact guard");
    act(UiAction::leave_control);
    require(mode_writes == saved + 1 && command_generation == local_generation + 1,
            "repeated exit after handback skips storage and mode changes");
}

static void test_pending_handback() {
    for (auto missing : {&NetworkSnapshot::wifi_connected, &NetworkSnapshot::mqtt_connected,
                         &NetworkSnapshot::service_alive}) {
        network.wifi_connected = network.mqtt_connected = network.service_alive = true;
        act(UiAction::take_local);
        network.mqtt_connected = true;
        const auto epoch = command_generation;
        const auto saved = mode_writes, ac_writes = writes, frames = ir_count;
        drop_after_loop_snapshot = missing;
        act(UiAction::resume_remote);
        require(worker_local && persisted_owner == ControlOwnership::local &&
                    !shown.remote_pending && mode_writes == saved &&
                    shown.notice == std::string("NEED WIFI/MQTT/HB"),
                "manual resume rejects a link lost after the loop snapshot");
        network.*missing = true;
        drop_after_loop_snapshot = missing;
        act(UiAction::leave_control);
        require(persisted_owner == ControlOwnership::local_pending && worker_local &&
                    shown.local_control && shown.remote_pending && mode_writes == saved + 1 &&
                    command_generation == epoch && !shown.notice[0],
                "exit durably queues handback when contact is lost after the loop snapshot");
        network.*missing = true;
        drop_after_loop_snapshot = missing;
        loop();
        require(worker_local && persisted_owner == ControlOwnership::local_pending &&
                    mode_writes == saved + 1 && !shown.notice[0],
                "a pending handback ignores stale contact without a new write or denial notice");
        act(UiAction::leave_control);
        command("{\"temp\":16}");
        require(mode_writes == saved + 1, "waiting and duplicate exits do not rewrite flash");
        network.*missing = true;
        command("{\"temp\":16}");
        require(persisted_owner == ControlOwnership::remote && !worker_local &&
                    !shown.remote_pending && mode_writes == saved + 2 &&
                    command_generation == epoch + 1 && writes == ac_writes && ir_count == frames,
                "first healthy loop returns control once and discards old commands without AC I/O");
        network.*missing = false;
        loop();
        network.*missing = true;
        loop();
        require(mode_writes == saved + 2 && command_generation == epoch + 1,
                "later reconnections leave the completed handback alone");
    }
}

static void test_reentry_and_storage_failures() {
    act(UiAction::take_local);
    network.mqtt_connected = true;
    network.service_alive = false;
    const auto epoch = command_generation;
    const auto saved = mode_writes;
    store_ok = false;
    act(UiAction::leave_control);
    require(worker_local && shown.remote_pending && persisted_owner == ControlOwnership::local &&
                shown.notice == std::string("NVS FAILED: MODE KEPT") && mode_writes == saved + 1,
            "failed recording of exit keeps local and reports the storage failure");
    act(UiAction::leave_control);
    loop();
    require(mode_writes == saved + 1, "failed exit persistence is throttled");
    store_ok = true;
    test_now_ms += 6000;
    loop();
    require(persisted_owner == ControlOwnership::local_pending && shown.remote_pending &&
                mode_writes == saved + 2,
            "an exit that could not be saved is retried while still offline");

    store_ok = false;
    network.service_alive = true;
    const auto updates = display_updates;
    act(UiAction::take_local);
    require(shown.local_control && shown.remote_pending && display_updates > updates &&
                shown.notice == std::string("NVS FAILED: MODE KEPT") && mode_writes == saved + 3 &&
                persisted_owner == ControlOwnership::local_pending && command_generation == epoch,
            "failed reentry reports the still-pending local mode before any automatic handback");
    store_ok = true;
    act(UiAction::take_local);
    require(shown.local_control && !shown.remote_pending &&
                persisted_owner == ControlOwnership::local && mode_writes == saved + 4 &&
                command_generation == epoch,
            "reentry wins against healthy contact and durably cancels the request");
    const auto after_cancel = display_updates;
    act(UiAction::take_local);
    require(display_updates > after_cancel && mode_writes == saved + 4,
            "already-local takeover acknowledges the UI immediately without another write");
    test_now_ms += 6000;
    loop();
    require(worker_local && mode_writes == saved + 4, "cancelled handback stays local");

    network.service_alive = false;
    act(UiAction::leave_control);
    network.service_alive = true;
    store_ok = false;
    const auto before_retry = mode_writes;
    loop();
    require(shown.local_control && shown.remote_pending &&
                persisted_owner == ControlOwnership::local_pending &&
                shown.notice == std::string("NVS FAILED: MODE KEPT") &&
                mode_writes == before_retry + 1,
            "failed automatic handback keeps the durable request and shows failure");
    store_ok = true;
    loop();
    require(mode_writes == before_retry + 1 && worker_local,
            "automatic handback retries are throttled");
    test_now_ms += 6000;
    loop();
    require(!worker_local && !shown.remote_pending && mode_writes == before_retry + 2 &&
                command_generation == epoch + 1,
            "automatic handback retries after storage recovers");

    act(UiAction::take_local);
    network.mqtt_connected = true;
    store_ok = false;
    act(UiAction::resume_remote);
    require(worker_local && !shown.remote_pending,
            "failed manual resume leaves no automatic request");
    store_ok = true;
    act(UiAction::leave_control);
    require(!worker_local && !shown.remote_pending,
            "a new healthy exit is attempted immediately after an unrelated manual failure");
}

int main(int argc, char** argv) {
    if (argc > 1) {
        mode_open_ok = std::strcmp(argv[1], "local-boot") == 0;
        persisted_owner = mode_open_ok ? ControlOwnership::local : ControlOwnership::remote;
        setup();
        require(worker_local && shown.local_control && !shown.remote_pending && ir_count == 0,
                "reboot or unreadable ownership stays local without IR");
        require(shown.ownership_unknown == !mode_open_ok,
                "display distinguishes unreadable ownership from confirmed LOCAL at boot");
        network.wifi_connected = network.mqtt_connected = network.service_alive = true;
        loop();
        require(worker_local && !mode_writes,
                "ordinary local and storage faults never auto-release");
        if (mode_open_ok) {
            drop_after_loop_snapshot = &NetworkSnapshot::service_alive;
            act(UiAction::leave_control);
            require(persisted_owner == ControlOwnership::local_pending && mode_writes == 1,
                    "heartbeat expiry during exit leaves a durable request for reboot");
            network = {};
            setup();
            require(worker_local && shown.remote_pending && mode_writes == 1 && !ir_count,
                    "boot restores pending handback without IR or flash writes");
            network.wifi_connected = network.mqtt_connected = true;
            loop();
            require(worker_local && mode_writes == 1, "restored request waits for a heartbeat");
            network.service_alive = true;
            loop();
            require(!worker_local && !shown.remote_pending && mode_writes == 2 && !ir_count,
                    "restored request hands back on first healthy contact");
        } else {
            mode_open_ok = true;
            store_ok = false;
            act(UiAction::take_local);
            require(worker_local && shown.ownership_unknown && mode_writes == 1,
                    "a failed confirmation leaves ownership unknown");
            store_ok = true;
            act(UiAction::take_local);
            require(
                worker_local && !shown.remote_pending && !shown.ownership_unknown &&
                    persisted_owner == ControlOwnership::local && mode_writes == 2 && !ir_count,
                "explicit takeover after a failed boot read establishes durable local ownership");
        }
        std::puts("PASS: retained LOCAL and storage-fault startup");
        return 0;
    }
    setup();
    require(ir_count == 0 && !worker_local, "boot restores shadow without sending IR");
    require(shown.brand == BRAND_MIDEA1, "OLED initially shows the configured IR brand");
    brand_request_available = false;
    ui_action = UiAction::save_brand;
    loop();
    require(!shown.brand_pending && std::string(shown.notice) == "IR BRAND NOT SAVED",
            "a rejected brand request reports failure");
    brand_request_available = true;
    for (const bool save_succeeds : {false, true}) {
        ui_action = UiAction::save_brand;
        loop();
        require(shown.brand_pending && shown.brand == BRAND_MIDEA1 && ir_count == 0 &&
                    expected_brand == BRAND_MIDEA1 && requested_brand == BRAND_GREE1,
                "request carries the original and chosen code; no optimistic brand or IR");
        brand_result_ready = true;
        config_pending = brand_saved = save_succeeds;
        loop();
        require(
            !shown.brand_pending && !worker_local && writes == 0 && mode_writes == 0 &&
                ir_count == 0 && shown.brand == published_brand &&
                shown.brand == (brand_saved ? BRAND_GREE1 : BRAND_MIDEA1) &&
                shown.notice == std::string(brand_saved ? "IR BRAND SAVED" : "IR BRAND NOT SAVED"),
            "worker result updates OLED and published brand without changing AC or control owner");
    }
    require(std::string(shown.saved_ssid) == "saved-network" &&
                std::string(shown.mqtt_host) == "broker.example" && shown.mqtt_port == 21883,
            "offline startup shows the saved network and configured broker");
    ui_action = UiAction::open_portal;
    loop();
    require(portal_requests == 1 && mode_writes == 0 && !worker_local,
            "opening AP is not takeover");
    network.portal_active = network.portal_persistent = true;
    network.wifi_connected = true;
    std::strcpy(network.connected_ssid, "candidate-network");
    std::strcpy(network.sta_ip, "192.0.2.29");
    network.rssi_dbm = -63;
    network.mqtt_last_error = -2;
    std::strcpy(network.mqtt_endpoint, "backup.lan");
    network.mqtt_endpoint_port = 1884;
    test_now_ms += 1001; // main refreshes the OLED snapshot once per second
    loop();
    require(shown.portal_active && shown.portal_persistent,
            "manual portal lifetime reaches display through main snapshot");
    require(std::string(shown.mqtt_host) == "backup.lan" && shown.mqtt_port == 1884,
            "hotspot diagnostics show the selected broker with its own port");
    require(std::string(shown.connected_ssid) == "candidate-network" &&
                std::string(shown.saved_ssid) == "saved-network" && shown.rssi_dbm == -63 &&
                std::string(shown.ip) == "192.0.2.29" && shown.mqtt_last_error == -2,
            "diagnostics distinguishes the live station from committed configuration");
    network = {};
    loop(); // The OLED can redraw on a button press before its next data refresh.
    require(shown.wifi_connected && shown.rssi_dbm == -63 &&
                std::string(shown.connected_ssid) == "candidate-network" &&
                std::string(shown.ip) == "192.0.2.29",
            "navigation between display refreshes retains a coherent station reading");
    store_ok = false;
    ui_action = UiAction::take_local;
    loop();
    require(!worker_local && persisted_owner == ControlOwnership::remote && !shown.local_control &&
                !shown.remote_pending,
            "failed persistence cannot acknowledge takeover");
    store_ok = true;
    ui_action = UiAction::take_local;
    command("{\"power\":0,\"temp\":16}");
    require(worker_local && persisted_owner == ControlOwnership::local && shown.local_control &&
                ir_count == 0 && shown.ac.temp == 24 && shown.ac.power == 1,
            "confirmed takeover discards a remote command buffered in the same loop");
    const unsigned old_ir = ir_count;
    command("{\"power\":0,\"temp\":16}");
    require(ir_count == old_ir && g_state.power == 1 && g_state.temp == 24,
            "local rejects remote state mutation");
    g_failsafe = {true, true, 0};
    g_failsafe_report = true;
    test_now_ms += 1000000;
    loop();
    require(ir_count == old_ir && g_state.power == 1,
            "local survives stale safety/recovery deadlines");
    effects.clear();
    committed_brand = BRAND_HAIER1;
    config_pending = true; // Portal saved a new code before this physical adjustment.
    ui_state = {1, 4, 28, 3};
    ui_action = UiAction::submit_state;
    loop();
    require(g_state.temp == 28 && g_state.mode == 4 && frame_brand == BRAND_HAIER1 &&
                effects.find("save ir mqtt ") != std::string::npos,
            "physical edit in the same loop as a portal commit uses the newly saved brand");
    ui_action = UiAction::resume_remote;
    loop();
    require(worker_local && persisted_owner == ControlOwnership::local, "offline resume denied");
    network.wifi_connected = network.mqtt_connected = network.service_alive = true;
    loop();
    require(worker_local && persisted_owner == ControlOwnership::local,
            "manual resume denial leaves no pending request");
    effects.clear();
    ui_action = UiAction::resume_remote;
    command("{\"power\":0}");
    require(!worker_local && persisted_owner == ControlOwnership::remote && g_state.power == 1 &&
                effects.find("event ") == std::string::npos,
            "resume drops stale commands and reports");
    require(g_failsafe.armed && !g_failsafe.tripped, "resume resets contact guard");
    network.mqtt_connected = true; // the worker can now deliver commands on the new subscription
    command("{\"power\":1,\"temp\":28}");
    require(ir_count == old_ir + 2 && frame_brand == BRAND_HAIER1,
            "the next remote request also uses the committed brand");
    const unsigned saved = writes, transmitted = ir_count;
    effects.clear();
    command("{\"unknown\":7}");
    require(writes == saved && ir_count == transmitted &&
                effects.find("mqtt ") != std::string::npos,
            "unknown-only command echoes without IR or flash");
    command("{\"brand\":16}");
    require(g_cfg.brand == BRAND_HAIER1 && published_brand == BRAND_HAIER1 && writes == saved &&
                ir_count == transmitted,
            "a brand-only MQTT command cannot reconfigure or transmit");
    network.service_alive = false;
    const uint32_t contact = g_failsafe.last_contact_ms;
    test_now_ms = contact + LINK_LOST_OFF_MS - 1;
    loop();
    require(ir_count == transmitted, "remote protection waits for the full deadline");
    test_now_ms = contact + LINK_LOST_OFF_MS;
    command("{\"power\":1}");
    require(ir_count == transmitted + 2 && frame_brand == BRAND_HAIER1 && g_state.power == 0 &&
                g_failsafe.tripped,
            "protection turns off after an accepted remote command at the deadline");
    loop();
    require(ir_count == transmitted + 2, "outage cannot repeat the safety frame");
    command("{\"power\":1}");
    require(ir_count == transmitted + 3 && g_state.power == 1 && g_failsafe.tripped,
            "a later remote command can turn the AC back on during a heartbeat outage");
    committed_brand = BRAND_GREE1;
    config_pending = true;
    loop();
    require(g_cfg.brand == BRAND_GREE1, "committed portal config reaches control thread");
    g_cfg.brand = 0x10;
    const auto before_race = ir_count;
    const auto before_temp = g_state.temp;
    network.mqtt_last_error = -2;
    pop_config_race = true;
    loop();
    require(g_cfg.brand == BRAND_GREE1 && ir_count == before_race && g_state.temp == before_temp,
            "popped old-topic command cannot execute after a brand-changing commit");
    require(std::string(shown.mqtt_host) == "replacement.example" && !shown.mqtt_connected &&
                shown.mqtt_last_error == 0,
            "new broker is not paired with an earlier or later broker's status or error");
    loop();
    require(std::string(shown.mqtt_host) == "third.example" && shown.mqtt_last_error == 5,
            "next broker and its own connection error reach the display together");
    boot_hold = true;
    effects.clear();
    loop();
    require(resets == 0 && effects.find("confirm ") != std::string::npos,
            "BOOT requests confirmation only");
    ui_action = UiAction::factory_reset;
    loop();
    require(resets == 1, "confirmed factory reset is queued to owner");
    test_control_exit();
    test_pending_handback();
    test_reentry_and_storage_failures();
    std::puts("PASS: offline startup, local arbitration, runtime portal and command compatibility");
}
