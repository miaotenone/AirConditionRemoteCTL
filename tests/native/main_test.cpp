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
static bool persisted_local = false, boot_hold = false, worker_local = false;
static bool mode_open_ok = true;
static bool config_pending = false;
static const char* configured_broker = "broker.example";
static bool pop_config_race = false;
static uint32_t command_generation = 1;
static unsigned ir_count = 0, writes = 0, mode_writes = 0, resets = 0, portal_requests = 0;
static std::string effects;
static DisplayInfo shown;
static UiAction ui_action = UiAction::none;
static AcState ui_state;
static NetworkSnapshot network;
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
bool state_store_load_local(bool& local) {
    if (!mode_open_ok) return false;
    local = persisted_local;
    return true;
}
bool state_store_save_local(bool local) {
    ++mode_writes;
    if (!store_ok) return false;
    persisted_local = local;
    return true;
}
void display_begin() {}
void display_lines(const char*, const char*, const char*, const char*) {}
void display_show_info(const DisplayInfo& info) {
    shown = info;
}
void display_tick() {}
UiAction display_take_action(AcState& state) {
    state = ui_state;
    auto result = ui_action;
    ui_action = UiAction::none;
    return result;
}
void display_request_factory_confirmation() {
    effects += "confirm ";
}
void display_request_ap_info() {}
void buttons_begin() {
    buttons_ready = true;
}
void buttons_loop() {}
void ir_module_begin() {
    ir_ready = true;
}
void ir_module_send(const uint8_t*, size_t) {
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
    worker_local = local;
}
void net_request_portal(bool) {
    ++portal_requests;
}
void net_request_reconnect() {}
void net_request_factory_reset() {
    ++resets;
}
bool net_take_config(AppConfig& cfg, NetworkSnapshot& snapshot) {
    if (!config_pending) return false;
    cfg.brand = BRAND_GREE1;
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
void net_publish_state(const AppConfig&, const AcState&, bool) {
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
int main(int argc, char** argv) {
    if (argc > 1) {
        persisted_local = std::strcmp(argv[1], "local-boot") == 0;
        mode_open_ok = persisted_local;
        setup();
        require(worker_local && shown.local_control && ir_count == 0,
                "reboot or unreadable ownership stays local without IR");
        std::puts("PASS: retained LOCAL and storage-fault startup");
        return 0;
    }
    setup();
    require(ir_count == 0 && !worker_local, "boot restores shadow without sending IR");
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
    test_now_ms += 1001; // main refreshes the OLED snapshot once per second
    loop();
    require(shown.portal_active && shown.portal_persistent,
            "manual portal lifetime reaches display through main snapshot");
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
    require(!worker_local && !persisted_local, "failed persistence cannot acknowledge takeover");
    store_ok = true;
    ui_action = UiAction::take_local;
    loop();
    require(worker_local && persisted_local && shown.local_control,
            "offline physical takeover persists");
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
    ui_state = {1, 4, 28, 3};
    ui_action = UiAction::submit_state;
    loop();
    require(g_state.temp == 28 && g_state.mode == 4 && effects.find("save ir mqtt ") == 0,
            "local edits use ordered shared commit");
    ui_action = UiAction::resume_remote;
    loop();
    require(worker_local && persisted_local, "offline resume denied");
    network.wifi_connected = network.mqtt_connected = network.service_alive = true;
    loop();
    require(worker_local && persisted_local, "reconnection never releases local ownership");
    effects.clear();
    ui_action = UiAction::resume_remote;
    command("{\"power\":0}");
    require(!worker_local && !persisted_local && g_state.power == 1 &&
                effects.find("event ") == std::string::npos,
            "resume drops stale commands and reports");
    require(g_failsafe.armed && !g_failsafe.tripped, "resume resets contact guard");
    command("{\"power\":1,\"temp\":28}");
    require(ir_count == old_ir + 2, "same-value remote request still sends IR");
    const unsigned saved = writes, transmitted = ir_count;
    effects.clear();
    command("{\"unknown\":7}");
    require(writes == saved && ir_count == transmitted &&
                effects.find("mqtt ") != std::string::npos,
            "unknown-only command echoes without IR or flash");
    network.service_alive = false;
    const uint32_t contact = g_failsafe.last_contact_ms;
    test_now_ms = contact + LINK_LOST_OFF_MS - 1;
    loop();
    require(ir_count == transmitted, "remote protection waits for the full deadline");
    test_now_ms = contact + LINK_LOST_OFF_MS;
    loop();
    require(ir_count == transmitted + 1 && g_state.power == 0 && g_failsafe.tripped,
            "remote protection still turns off once");
    loop();
    require(ir_count == transmitted + 1, "outage cannot repeat the safety frame");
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
    std::puts("PASS: offline startup, local arbitration, runtime portal and command compatibility");
}
