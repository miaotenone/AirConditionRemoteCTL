#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"
#include "pins.h"
#include "version.h"
#include "boot_diag.h"
#include "ac_encoder.h"
#include "ac_state.h"
#include "dht_sensor.h"
#include "ir_module.h"
#include "display.h"
#include "buttons.h"
#include "config_store.h"
#include "state_store.h"
#include "web_config.h"
#include "net_mqtt.h"
#include "ac_control.h"

static AppConfig g_cfg;
static AcState g_state;

static bool g_cmd_pending = false;
static char g_cmd_buf[256];
static size_t g_cmd_len = 0;
static uint32_t g_cmd_generation = 0;
static ControlOwnership g_owner = ControlOwnership::remote;
static bool g_owner_known = false;
// Keep the exit request in RAM too, so a failed first write can be retried.
static bool g_remote_requested = false;
static bool g_remote_retry_delayed = false;
static uint32_t g_mode_failure_ms = 0;
static constexpr uint32_t MODE_WRITE_RETRY_MS = 5000;
static bool g_brand_pending = false;
static uint8_t g_requested_brand;
static NetworkSnapshot g_network;
static char g_notice[48] = "";
static uint32_t g_notice_ms = 0;

// Last DHT11 reading (design 6.1). Published to <prefix>/env and shown on the
// room page; the closed-loop decision itself lives on the Raspberry Pi.
static bool g_env_ok = false;
static int g_room_c = 0;
static int g_humidity = 0;
static bool g_env_seen = false, g_env_good_seen = false;
static uint32_t g_env_last_ms = 0, g_env_good_ms = 0;

// Fail-safe bookkeeping (design 8). The AC gets turned off when the device
// loses contact with whoever is making the decisions, so we have to remember
// whether we ever had contact, whether we already tripped, and what the state
// was before we forced it off.
static FailsafeStatus g_failsafe;
static bool g_failsafe_report = false; // the event still needs sending
static AcState g_prev_state;

static bool local_control() {
    return g_owner != ControlOwnership::remote;
}

static const char* net_state_name(const NetworkSnapshot& network) {
    if (network.mqtt_connected) return "OK";
    if (network.wifi_connected) return "MQTT?";
    return "WiFi?";
}

static void refresh_display() {
    // The pager borrows these strings and may redraw between refreshes.
    static NetworkSnapshot displayed;
    displayed = g_network;
    DisplayInfo info;
    info.ac = g_state;
    info.brand = g_cfg.brand;
    info.brand_pending = g_brand_pending;
    info.net_state = net_state_name(displayed);
    info.ip = displayed.sta_ip;
    info.saved_ssid = g_cfg.wifi_ssid.c_str();
    info.connected_ssid = displayed.connected_ssid;
    info.rssi_dbm = displayed.rssi_dbm;
    info.mqtt_host = g_cfg.mqtt_host.c_str();
    info.mqtt_port = g_cfg.mqtt_port;
    // Prefer the broker actually in use so failover is visible; the configured
    // list stays visible until the worker has picked an address.
    if (displayed.mqtt_endpoint[0]) {
        info.mqtt_host = displayed.mqtt_endpoint;
        info.mqtt_port = displayed.mqtt_endpoint_port;
    }
    info.mqtt_last_error = displayed.mqtt_last_error;
    info.env_ok = g_env_ok;
    info.room_c = g_room_c;
    info.humidity = g_humidity;
    info.service_alive = displayed.service_alive;
    info.failsafe = g_failsafe.tripped;
    info.uptime_s = millis() / 1000;
    const HeartbeatSnapshot heartbeat = net_heartbeat_snapshot();
    info.wifi_connected = displayed.wifi_connected;
    info.mqtt_connected = displayed.mqtt_connected;
    info.heartbeat_seen = heartbeat.seen;
    info.heartbeat_last_ms = heartbeat.last_received_ms;
    info.sensor_seen = g_env_seen;
    info.sensor_last_ms = g_env_last_ms;
    info.sensor_good_seen = g_env_good_seen;
    info.sensor_good_ms = g_env_good_ms;
    info.failsafe_armed = g_failsafe.armed;
    info.last_contact_ms = g_failsafe.last_contact_ms;
    info.boot_count = boot_diag_count();
    info.boot_reason = boot_diag_reason();
    info.snapshot_ms = millis();
    info.local_control = local_control();
    info.remote_pending = g_remote_requested;
    info.ownership_unknown = !g_owner_known;
    info.portal_active = displayed.portal_active;
    info.portal_starting = displayed.portal_starting;
    info.portal_persistent = displayed.portal_persistent;
    info.portal_seconds = displayed.portal_seconds;
    if (g_notice[0] && (uint32_t)(millis() - g_notice_ms) >= 6000) g_notice[0] = '\0';
    info.notice = g_notice[0] ? g_notice : displayed.notice;
    display_show_info(info);
}

static void show_notice(const char* text) {
    snprintf(g_notice, sizeof(g_notice), "%s", text);
    g_notice_ms = millis();
    refresh_display();
}

struct MainControlEffects : AcControlEffects {
    bool save(const AcState& state) override {
        return state_store_save(state);
    }
    void send(const AcState& state) override {
        uint8_t frame[MULTI_PARAM_FRAME_SIZE];
        size_t n = build_multi_param_frame(frame, g_cfg.brand, state.power, state.mode, state.temp,
                                           state.fan);
        ir_module_send(frame, n);
    }
    void publish(const AcState& state) override {
        net_publish_state(g_cfg, state, g_network.mqtt_connected);
    }
};
static MainControlEffects g_effects;

static void submit_state(const AcState& requested, ControlSource source) {
    const auto result = ac_control_commit(g_state, requested, local_control(), source, g_effects);
    if (result == ControlCommitResult::volatile_state) show_notice("NVS FAILED: NOT SAVED");
    refresh_display();
}

static bool healthy_contact() {
    return g_network.wifi_connected && g_network.mqtt_connected && g_network.service_alive;
}

static void set_ownership(ControlOwnership target) {
    const bool was_local = local_control();
    const bool local = target != ControlOwnership::remote;
    if (!control_mode_transition_allowed(was_local, local, healthy_contact())) {
        show_notice("NEED WIFI/MQTT/HB");
        return;
    }
    const bool write_needed = target != g_owner || !g_owner_known;
    if (write_needed && !state_store_save_ownership(target)) {
        g_remote_retry_delayed = g_remote_requested;
        g_mode_failure_ms = millis();
        show_notice("NVS FAILED: MODE KEPT");
        return;
    }
    g_owner = target;
    g_owner_known = true;
    g_remote_requested = target == ControlOwnership::local_pending;
    g_remote_retry_delayed = false;
    if (was_local != local) {
        g_cmd_pending = false;
        g_failsafe_report = false;
        g_prev_state = {};
        g_failsafe = control_reset_contact(local, healthy_contact(), millis());
        net_set_local_control(local);
        g_network =
            net_snapshot(); // the worker now fences MQTT until its new subscription is ready
    }
    if (write_needed)
        show_notice(g_remote_requested ? "" : local ? "LOCAL: SERVICE PAUSED" : "REMOTE CONTROL");
    else
        refresh_display(); // acknowledge reentry even if LOCAL was already saved
}

static void service_remote_request() {
    if (!g_remote_requested) return;
    if (g_remote_retry_delayed && (uint32_t)(millis() - g_mode_failure_ms) < MODE_WRITE_RETRY_MS)
        return;
    // A durable request can wait on the loop sample. Recheck a possible handback
    // at the decision itself: the heartbeat or either link may have expired.
    if (g_owner == ControlOwnership::local_pending && !healthy_contact()) return;
    g_network = net_snapshot();
    const auto target =
        healthy_contact() ? ControlOwnership::remote : ControlOwnership::local_pending;
    if (target != g_owner) set_ownership(target);
}

static void ui_loop() {
    AcState requested;
    switch (display_take_action(requested)) {
    case UiAction::take_local:
        set_ownership(ControlOwnership::local);
        break;
    case UiAction::leave_control:
        g_remote_requested = local_control();
        break;
    case UiAction::resume_remote:
        g_network = net_snapshot();
        set_ownership(ControlOwnership::remote);
        break;
    case UiAction::submit_state:
        submit_state(requested, ControlSource::local);
        break;
    case UiAction::save_brand: {
        if (g_brand_pending) break;
        uint8_t expected;
        display_brand_choice(expected, g_requested_brand);
        g_brand_pending = net_request_brand(expected, g_requested_brand);
        show_notice(g_brand_pending ? "IR BRAND SAVING" : "IR BRAND NOT SAVED");
        break;
    }
    case UiAction::open_portal:
        net_request_portal(true);
        break;
    case UiAction::close_portal:
        net_request_portal(false);
        break;
    case UiAction::reconnect:
        net_request_reconnect();
        break;
    case UiAction::factory_reset:
        net_request_factory_reset();
        break;
    case UiAction::none:
        break;
    }
}

// Copy the incoming command out of the MQTT callback (which is not
// null-terminated and runs inside the client loop) for later processing.
static void on_command(const char* payload, size_t len, uint32_t generation) {
    if (local_control()) return;
    if (len >= sizeof(g_cmd_buf)) len = sizeof(g_cmd_buf) - 1;
    memcpy(g_cmd_buf, payload, len);
    g_cmd_buf[len] = '\0';
    g_cmd_len = len;
    g_cmd_generation = generation;
    g_cmd_pending = true;
}

static void apply_pending_command() {
    if (local_control() || !net_command_current(g_cmd_generation)) return;
    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, g_cmd_buf, g_cmd_len)) {
        Serial.println("[cmd] bad json, ignored");
        return;
    }
    JsonObject obj = doc.as<JsonObject>();
    if (obj.isNull()) return;

    // apply_field reports recognition, not value equality. A recognized field
    // still persists/sends the full state even when its value is unchanged.
    bool recognized = false;
    AcState requested = g_state;
    for (JsonPair kv : obj) {
        int v = kv.value().as<int>();
        if (ac_state_apply_field(requested, kv.key().c_str(), v)) {
            recognized = true;
        } else {
            Serial.printf("[cmd] unknown field '%s' ignored\n", kv.key().c_str());
        }
    }
    // Parsing is outside the lock; a worker commit may have revoked this copy.
    // Admission here linearizes execution. Main's cfg cannot change mid-send.
    if (!net_command_current(g_cmd_generation)) return;
    if (!recognized) {
        // Empty/unknown-only objects also get an immediate state echo, but no
        // NVS write or IR frame. The service's confirmation window is only 5 s.
        net_publish_state(g_cfg, g_state, true);
        return;
    }

    submit_state(requested, ControlSource::remote);
}

// --- DHT11 (design 6.1) ----------------------------------------------------
//
// We publish `ok=false` on a failed read rather than staying quiet: the service
// must be able to tell "no data" from "sensor broken", and it drops ok=false
// either way.
static void dht_loop() {
    static uint32_t last = 0;
    if (last == 0) {
        // DHT11 wants >= 1s of settling after power-up; the first read lands a
        // few seconds into the run rather than in the middle of boot.
        last = millis() - DHT_READ_MS + 5000UL;
    }
    if ((uint32_t)(millis() - last) < DHT_READ_MS) return;
    last = millis();

    int t = g_room_c, h = g_humidity;
    bool ok = dht_read(t, h);
    g_env_seen = true;
    g_env_last_ms = millis();
    if (ok) {
        g_env_good_seen = true;
        g_env_good_ms = g_env_last_ms;
    }
    g_env_ok = ok;
    g_room_c = t;
    g_humidity = h;

    net_publish_env(g_cfg, t, h, ok);
    if (ok)
        Serial.printf("[dht] room=%dC humidity=%d%%\n", t, h);
    else
        Serial.println("[dht] read failed");
}

// --- fail-safe (design 8) --------------------------------------------------
//
// "Contact" means BOTH halves are healthy:
//   * the WiFi link and the MQTT session to the broker, and
//   * a recent <prefix>/hb from the service that makes the decisions.
//
// Mosquitto is its own systemd unit on the Pi, so a live broker with a dead bot
// process still looks connected -- the heartbeat is what catches that case.
// After five minutes of no contact we send one IR "off" and say so as soon as
// we can reach the service again.
static void failsafe_loop() {
    if (local_control()) {
        g_failsafe_report = false;
        return;
    }
    uint32_t now = millis();
    bool healthy = healthy_contact();
    FailsafeAction action =
        control_failsafe_action(g_failsafe, healthy, now, LINK_LOST_OFF_MS, local_control());

    if (healthy) {
        g_failsafe.last_contact_ms = now;

        // Boot guard: never trip before we have proven we can reach the
        // service at least once. Otherwise a device that boots without WiFi
        // would "fail safe" against an AC it never controlled.
        if (action == FailsafeAction::arm) {
            g_failsafe.armed = true;
            Serial.println("[failsafe] armed (first contact)");
        }

        if (action == FailsafeAction::restore) {
            g_failsafe.tripped = false;
            net_publish_state(g_cfg, g_state, true);
            Serial.println("[failsafe] contact restored");
            refresh_display();
        }

        if (g_failsafe_report && net_publish_event(g_cfg, "failsafe_off", g_prev_state)) {
            g_failsafe_report = false;
            Serial.println("[failsafe] reported to the service");
        }
        return;
    }

    if (action != FailsafeAction::turn_off) return;

    Serial.println("[failsafe] no contact for 5 min -> AC off");
    g_prev_state = g_state;
    AcState off = g_state;
    off.power = AC_POWER_OFF;
    submit_state(off, ControlSource::protection);

    g_failsafe.tripped = true;
    g_failsafe_report = true;
    refresh_display();
}

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.printf("\n[ac-gateway] boot %s %s built %s %s\n", FW_TAG, FW_GIT_HASH, __DATE__,
                  __TIME__);
    boot_diag_begin();
    Serial.printf("[ac-gateway] boot #%u rst=%s%s\n", boot_diag_count(), boot_diag_reason(),
                  boot_diag_power_cycled() ? " (power cycle)" : "");

    // All local hardware is ready before the network worker is allowed to wait
    // for WiFi, a broker, or a phone on the portal. Boot never transmits IR.
    display_begin();
    boot_diag_screen("starting...");

    config_store_load(g_cfg);
    // The AC is still wherever we left it, so a reboot must not rewrite that.
    // The configured "initial" values are what a factory-fresh device starts
    // at, and only what an empty NVS falls back to (design 18.12 #2).
    g_state = g_cfg.initial;
    if (state_store_load(g_state)) {
        Serial.println("[state] restoring the remembered AC state");
    } else {
        Serial.println("[state] nothing remembered; using the configured initial state");
    }
    ac_state_clamp(g_state);
    g_owner_known = state_store_load_ownership(g_owner);
    if (!g_owner_known) {
        g_owner = ControlOwnership::local; // unreadable ownership must not silently hand off
        snprintf(g_notice, sizeof(g_notice), "NVS FAILED: LOCAL");
        g_notice_ms = millis();
    }
    g_remote_requested = g_owner == ControlOwnership::local_pending;
    pinMode(PIN_BOOT, INPUT_PULLUP);
    ir_module_begin();
    dht_begin();
    refresh_display();
    buttons_begin();
    net_set_command_handler(on_command);
    net_set_local_control(local_control());
    net_begin(g_cfg);

    net_publish_state(g_cfg, g_state, true);
    refresh_display();
    Serial.printf("[ac-gateway] ready, brand=0x%02X topic=%s\n", g_cfg.brand,
                  g_cfg.topic_prefix.c_str());
}

void loop() {
    g_network = net_snapshot();
    buttons_loop();
    if (reset_button_hold_detected()) display_request_factory_confirmation();
    net_loop(); // Copy a pending command. It has no effect until arbitration below.
    // The worker commits the settings before reporting success. Read its result first
    // so a completion arriving mid-loop is displayed with the corresponding config.
    bool brand_saved = false;
    const bool brand_finished = g_brand_pending && net_take_brand_result(brand_saved);
    if (net_take_config(g_cfg, g_network)) {
        net_publish_state(g_cfg, g_state, g_network.mqtt_connected);
        refresh_display();
    }
    if (brand_finished) {
        g_brand_pending = false;
        show_notice(brand_saved && g_cfg.brand == g_requested_brand ? "IR BRAND SAVED"
                                                                    : "IR BRAND NOT SAVED");
    }
    // Adopt committed configuration before sending any IR. A physical takeover
    // still takes precedence over the copied remote command and protection.
    ui_loop();
    service_remote_request(); // physical reentry can cancel a handback on this very heartbeat
    if (g_cmd_pending) {
        g_cmd_pending = false;
        apply_pending_command();
    }

    // Safety first, then the sensor, then housekeeping.
    failsafe_loop();
    dht_loop();

    static uint32_t lastHeartbeat = 0;
    if (millis() - lastHeartbeat > STATE_HEARTBEAT_MS) {
        lastHeartbeat = millis();
        net_publish_state(g_cfg, g_state, net_connected());
    }

    // Hand the pager fresh data once a second; display_tick() does the actual
    // animating at its own frame cadence.
    static uint32_t lastDisplay = 0;
    if (millis() - lastDisplay > 1000) {
        lastDisplay = millis();
        refresh_display();
    }
    display_tick();

    delay(2);
}
