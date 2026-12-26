#pragma once
#include <Arduino.h>
#include "config_store.h"
#include "ac_state.h"

// Called when a message arrives on <prefix>/cmd. payload is NOT null-terminated.
typedef void (*AcCommandHandler)(const char* payload, size_t len, uint32_t generation);

void net_set_command_handler(AcCommandHandler handler);
void net_begin(const AppConfig& cfg);
void net_loop();
// Validate immediately before main-side execution, after consuming config.
bool net_command_current(uint32_t generation);
struct NetworkSnapshot {
    bool wifi_connected = false, mqtt_connected = false, service_alive = false;
    bool portal_active = false, portal_starting = false;
    bool portal_persistent = false;
    unsigned portal_seconds = 0;
    char sta_ip[16] = "";
    char notice[48] = "";
    char connected_ssid[33] = ""; // Active STA association; empty if unknown.
    int32_t rssi_dbm = 0;         // Signal from that association; 0 if unknown.
    char mqtt_endpoint[sizeof(MqttEndpoint::host)] = ""; // Currently selected broker, if any.
    uint16_t mqtt_endpoint_port = 0;
    int mqtt_last_error = 0; // Last connect or session failure for this broker; 0 if none.
};
NetworkSnapshot net_snapshot();
void net_set_local_control(bool local);
void net_request_portal(bool open);
void net_request_reconnect();
void net_request_factory_reset();
// Main submits one compare-and-save at a time, including while offline. Admission
// reserves the slot until its result is taken. Consume the committed config via net_take_config.
bool net_request_brand(uint8_t expected, uint8_t desired);
bool net_take_brand_result(bool& saved);
// Worker only. Publish the durable settings and revoke stale commands before acknowledging a save.
void net_config_committed(const NetworkSettings& settings);
// A committed configuration and its current connection state come from the same instant.
bool net_take_config(AppConfig& cfg, NetworkSnapshot& snapshot);
bool net_connected();
void net_publish_state(const AppConfig& cfg, const AcState& state, bool online);

// --- v1.2 topics ----------------------------------------------------------
//
//   <prefix>/hb     server -> device, QoS0, NOT retained   (service liveness)
//   <prefix>/env    device -> server, QoS0, retained       (DHT11 reading)
//   <prefix>/event  device -> server, QoS0, NOT retained   (fail-safe trip)
//
// `hb` is the only proof the device has that the process making the decisions
// is still running: Mosquitto lives on the same Pi but as its own systemd unit,
// so "MQTT is connected" says nothing about the bot service (design 18.8).
bool net_service_alive();

struct HeartbeatSnapshot {
    bool seen;
    uint32_t last_received_ms;
};
// Observation only; liveness still comes from net_service_alive().
HeartbeatSnapshot net_heartbeat_snapshot();

// Publish one DHT11 reading. `ok=false` means "this read failed" -- the service
// must not turn that into data.
void net_publish_env(const AppConfig& cfg, int temp_c, int humidity, bool ok);

// Publish a device event, not retained and stamped with the wall clock. Returns
// false while queued/offline/unsynced. Repeated calls consume a worker send
// acknowledgment once; queue admission alone is never success. Mode changes
// invalidate both pending events and acknowledgments.
bool net_publish_event(const AppConfig& cfg, const char* type, const AcState& prev);

// True once SNTP has produced a believable wall clock (needed for `ts`).
bool net_time_synced();
