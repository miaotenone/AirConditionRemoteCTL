#pragma once
#include "ac_state.h"
#include "ui_navigation.h"

void display_begin();

// Four-line status screen (manual mode: paging is suppressed until a
// display_show_info() call hands the screen back to the pager).
void display_lines(const char* l1, const char* l2, const char* l3, const char* l4);

// Everything the OLED can show. Kept as a struct so the pages stay ignorant of
// where each field comes from (WiFi, MQTT, the DHT11, the fail-safe).
struct DisplayInfo {
    AcState ac;
    const char* net_state = "?"; // "OK" / "MQTT?" / "WiFi?"
    const char* ip = "";
    bool env_ok = false; // last DHT11 read succeeded
    int room_c = 0;
    int humidity = 0;
    bool service_alive = false; // a recent <prefix>/hb arrived
    bool failsafe = false;      // we turned the AC off because we lost them
    uint32_t uptime_s = 0;
    bool wifi_connected = false;
    bool mqtt_connected = false;
    bool heartbeat_seen = false;
    uint32_t heartbeat_last_ms = 0;
    bool sensor_seen = false;
    uint32_t sensor_last_ms = 0;
    bool sensor_good_seen = false;
    uint32_t sensor_good_ms = 0;
    bool failsafe_armed = false;
    uint32_t last_contact_ms = 0;
    unsigned boot_count = 0;
    const char* boot_reason = "?"; // static reset-reason label
    uint32_t snapshot_ms = 0;
    bool local_control = false;
    bool remote_pending = false;    // Local ownership until the service can take over.
    bool ownership_unknown = false; // The stored mode could not be read at startup.
    bool portal_active = false, portal_starting = false;
    bool portal_persistent = false;
    unsigned portal_seconds = 0;
    const char* notice = "";
    const char* saved_ssid = "";
    const char* connected_ssid = "";
    int32_t rssi_dbm = 0; // zero means no reading
    const char* mqtt_host = "";
    uint16_t mqtt_port = 0;
    int mqtt_last_error = 0; // most recent nonzero PubSubClient state; zero if none
    uint8_t brand = BRAND_MIDEA1;
    bool brand_pending = false;
};

// Strings are borrowed: keep them valid until the next display_show_info().
void display_show_info(const DisplayInfo& info);

// Drive the animation/paging. Call from loop() -- it self-throttles.
void display_tick();

// UI-only events. Ignored while a boot/config/self-test screen owns the OLED.
bool display_handles_long_arrows();
void display_navigate(UiEvent event);
UiAction display_take_action(AcState& requested);
// Read immediately after taking save_brand. The expected byte is captured on editor entry.
void display_brand_choice(uint8_t& expected, uint8_t& desired);
void display_request_factory_confirmation();

// Convenience screen for the current AC + connection state (no sensor data).
void display_show_ac(const AcState& s, const char* net_state, const char* ip);

// --- bring-up helpers (used by the hardware self-test firmware) ---
uint8_t display_address();
void display_test_patterns();
