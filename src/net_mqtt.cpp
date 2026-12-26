#include "net_mqtt.h"
#include <WiFi.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <time.h>
#include <string.h>

#include "network_policy.h"
#include "serial_console.h"
#include "web_config.h"
#include "wifi_scan.h"
#if OTA_ENABLED
#include <ArduinoOTA.h>
#endif

namespace {
WiFiClient s_wifiClient;
PubSubClient s_mqtt(s_wifiClient);
AppConfig s_cfg; // copied before task creation; thereafter worker-owned
String s_topicCmd, s_topicState, s_topicStatus, s_topicEnv, s_topicHb, s_topicEvent;
AcCommandHandler s_handler = nullptr; // main-only
TaskHandle_t s_worker = nullptr;
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
struct Lock {
    Lock() {
        portENTER_CRITICAL(&s_lock);
    }
    ~Lock() {
        portEXIT_CRITICAL(&s_lock);
    }
};
NetworkMailbox s_mailbox;
NetworkSnapshot s_snapshot;
NetworkSettings s_committed;
bool s_configPending = false, s_timeSynced = false;
enum class BrandSave { idle, requested, saved, failed };
BrandSave s_brandSave = BrandSave::idle;
uint8_t s_expectedBrand = 0, s_desiredBrand = 0;
enum class ConfigAction { none, reconnect_mqtt, reconfigure };
ConfigAction s_configAction = ConfigAction::none; // Worker applies transport changes after handoff.
int64_t s_lastHeartbeatUs = -1; // Monotonic time since boot; -1 until a heartbeat is received.
bool s_portalRequested = false, s_portalOpen = false;
bool s_reconnect = false, s_factoryReset = false, s_resetSession = false;
bool s_stationLost = false;       // Set by the WiFi event task; cleared before each MQTT dial.
uint32_t s_sessionGeneration = 1; // worker-only; attached to the MQTT session
bool s_ntpStarted = false;
bool s_onlinePending = false;      // worker-only, retried until the broker accepts it
int s_mqttLastError = 0;           // worker-only, preserved across successful reconnects
bool s_sessionEstablished = false; // cleared before intentional teardown
MqttEndpointList s_endpoints;      // worker-only; parsed from the configured host field
uint8_t s_endpointIndex = 0;       // broker currently selected for dialing
uint8_t s_endpointFailures = 0;    // consecutive failed dials on that broker

bool heartbeat_alive_locked() {
    return s_lastHeartbeatUs >= 0 &&
           esp_timer_get_time() - s_lastHeartbeatUs < int64_t(SERVICE_HB_TIMEOUT_MS) * 1000;
}

void build_topics() {
    s_topicCmd = s_cfg.topic_prefix + "/cmd";
    s_topicState = s_cfg.topic_prefix + "/state";
    s_topicStatus = s_cfg.topic_prefix + "/status";
    s_topicEnv = s_cfg.topic_prefix + "/env";
    s_topicHb = s_cfg.topic_prefix + "/hb";
    s_topicEvent = s_cfg.topic_prefix + "/event";
}

void mqtt_restart_at(uint8_t index) {
    {
        Lock lock;
        // A manual retry also clears the heartbeat on the same address. Only a
        // broker change revokes old commands and clears that broker's error.
        s_lastHeartbeatUs = -1;
        if (index != s_endpointIndex) {
            s_mailbox.invalidate_commands();
            s_mqttLastError = 0;
        }
    }
    s_endpointIndex = index;
    s_endpointFailures = 0;
    if (s_endpoints.count) {
        const MqttEndpoint& endpoint = s_endpoints.items[s_endpointIndex];
        s_mqtt.setServer(endpoint.host, endpoint.port);
    }
}

void mqtt_refresh_endpoints() {
    // The committed field is already validated; a malformed value must leave the
    // worker offline rather than dial an unparsed address.
    MqttEndpointList parsed;
    char error[48];
    if (!mqtt_endpoints_parse(s_cfg.mqtt_host.c_str(), s_cfg.mqtt_port, parsed, error))
        parsed.count = 0;
    s_endpoints = parsed;
    mqtt_restart_at(0);
}

void observe_station_loss(arduino_event_id_t event, arduino_event_info_t) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED || event == ARDUINO_EVENT_WIFI_STA_STOP) {
        Lock lock;
        s_stationLost = true;
    }
}

void mqtt_callback(char* topic, byte* payload, unsigned length) {
    Lock lock;
    if (s_sessionGeneration != s_mailbox.generation()) return;
    if (strcmp(topic, s_topicHb.c_str()) == 0) {
        s_lastHeartbeatUs = esp_timer_get_time();
    } else if (strcmp(topic, s_topicCmd.c_str()) == 0) {
        s_mailbox.command(reinterpret_cast<const char*>(payload), length, s_sessionGeneration);
    }
}

bool mqtt_connect() {
    if (!s_endpoints.count) return false; // offline mode: no broker configured
    {
        Lock lock;
        s_stationLost = false;
        s_sessionGeneration = s_mailbox.generation();
    }
    // Retry only dials a closed session. PubSubClient 2.8 can leave state()
    // unchanged on a short CONNACK, so discard the previous attempt's code.
    if (s_mqtt.state() != MQTT_DISCONNECTED) s_mqtt.disconnect();
    String id = s_cfg.device_name + "-" + String(uint32_t(ESP.getEfuseMac() & 0xFFFFFF), HEX);
    bool ok;
    if (s_cfg.mqtt_user.length()) {
        ok = s_mqtt.connect(id.c_str(), s_cfg.mqtt_user.c_str(), s_cfg.mqtt_pass.c_str(),
                            s_topicStatus.c_str(), 1, true, "{\"online\":false}");
    } else {
        ok = s_mqtt.connect(id.c_str(), s_topicStatus.c_str(), 1, true, "{\"online\":false}");
    }
    int rc = s_mqtt.state();
    s_sessionEstablished = ok;
    if (ok) {
        s_endpointFailures = 0;
        s_mqtt.subscribe(s_topicCmd.c_str());
        s_mqtt.subscribe(s_topicHb.c_str());
        s_onlinePending = true;
    } else {
        // WiFi may already have rejoined by the time the blocking dial returns.
        // An interrupted attempt changes neither the broker error nor its retry count.
        if (WiFi.status() != WL_CONNECTED) return false;
        {
            Lock lock;
            if (s_stationLost) return false;
        }
        if (rc == MQTT_DISCONNECTED) rc = MQTT_CONNECT_FAILED;
        s_mqttLastError = rc;
        if (s_endpoints.count > 1 && ++s_endpointFailures >= MQTT_FAILOVER_AFTER_FAILURES) {
            // Move to the next address only after the current one keeps failing;
            // a working session never rotates, so a recovered broker stays in use.
            mqtt_restart_at(uint8_t((s_endpointIndex + 1) % s_endpoints.count));
            const MqttEndpoint& endpoint = s_endpoints.items[s_endpointIndex];
            Serial.printf("[mqtt] failover to %s:%u\n", endpoint.host, unsigned(endpoint.port));
        }
    }
    Serial.printf("[mqtt] %s rc=%d\n", ok ? "connected" : "connection failed", rc);
    return ok;
}

void mqtt_disconnect() {
    s_sessionEstablished = false;
    // MQTT DISCONNECT suppresses the broker's will. Use it only after the old
    // topic has accepted offline; otherwise close TCP without DISCONNECT so
    // the session's retained offline LWT remains the fallback.
    if (s_mqtt.connected() && s_mqtt.publish(s_topicStatus.c_str(), "{\"online\":false}", true)) {
        s_mqtt.disconnect();
    } else {
        s_wifiClient.stop();
    }
    s_onlinePending = false;
}

void process_brand_request() {
    uint8_t expected, desired;
    {
        Lock lock;
        if (s_brandSave != BrandSave::requested) return;
        expected = s_expectedBrand;
        desired = s_desiredBrand;
    }
    const bool saved = config_commit_brand(s_cfg, expected, desired, net_config_committed);
    Lock lock;
    s_brandSave = saved ? BrandSave::saved : BrandSave::failed;
}

void publish_pending(bool reconnect) {
    NetworkPayload payload;
    bool ready;
    {
        Lock lock;
        ready = s_mailbox.take_state(payload, reconnect);
    }
    if (ready) {
        StaticJsonDocument<256> doc;
        char json[256];
        bool valid = !deserializeJson(doc, payload.json);
        // Main refreshes retained state after consuming the config. Until then,
        // a reconnect can still see the retired brand in the state mailbox.
        bool superseded = valid && doc["brand"].as<uint8_t>() != s_cfg.brand;
        doc["online"] = WiFi.status() == WL_CONNECTED && s_mqtt.connected();
        valid = valid && !doc.overflowed() && measureJson(doc) < sizeof(json);
        size_t length = valid ? serializeJson(doc, json, sizeof(json)) : 0;
        bool sent = valid && !superseded &&
                    s_mqtt.publish(s_topicState.c_str(), reinterpret_cast<const uint8_t*>(json),
                                   length, true);
        Lock lock;
        s_mailbox.state_result(payload, sent || superseded);
    }
    {
        Lock lock;
        ready = s_mailbox.take_environment(payload, reconnect);
    }
    if (ready) {
        bool sent =
            s_mqtt.publish(s_topicEnv.c_str(), reinterpret_cast<const uint8_t*>(payload.json),
                           strlen(payload.json), true);
        Lock lock;
        s_mailbox.environment_result(payload, sent);
    }
    {
        Lock lock;
        ready = s_mailbox.take_event(payload);
    }
    if (ready && time(nullptr) > 1600000000) {
        // A mode transition may have invalidated the copy since it was taken.
        {
            Lock lock;
            ready = s_mailbox.event_current(payload);
        }
        if (ready) {
            StaticJsonDocument<256> doc;
            char json[256];
            bool valid = !deserializeJson(doc, payload.json);
            doc["ts"] = static_cast<long>(time(nullptr));
            valid = valid && !doc.overflowed() && measureJson(doc) < sizeof(json);
            size_t length = valid ? serializeJson(doc, json, sizeof(json)) : 0;
            bool sent =
                valid && s_mqtt.publish(s_topicEvent.c_str(),
                                        reinterpret_cast<const uint8_t*>(json), length, false);
            Lock lock;
            s_mailbox.event_result(payload, sent);
        }
    }
}

void observe_mqtt_session(bool wifi, bool mqtt) {
    if (!s_sessionEstablished || (wifi && mqtt)) return;
    s_sessionEstablished = false;
    const int rc = s_mqtt.state();
    if (wifi && (rc == MQTT_CONNECTION_LOST || rc == MQTT_CONNECTION_TIMEOUT)) s_mqttLastError = rc;
}

void update_station_snapshot(NetworkSnapshot& snapshot, bool wifi, uint32_t now,
                             uint32_t& last_ap_read, bool refresh_ap) {
    if (wifi) {
        const IPAddress ip = WiFi.localIP();
        snprintf(snapshot.sta_ip, sizeof(snapshot.sta_ip), "%u.%u.%u.%u", ip[0], ip[1], ip[2],
                 ip[3]);
        if (refresh_ap || !snapshot.wifi_connected || uint32_t(now - last_ap_read) >= 1000) {
            last_ap_read = now;
            wifi_ap_record_t ap;
            if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
                memcpy(snapshot.connected_ssid, ap.ssid, sizeof(snapshot.connected_ssid) - 1);
                snapshot.connected_ssid[sizeof(snapshot.connected_ssid) - 1] = '\0';
                snapshot.rssi_dbm = ap.rssi;
            } else {
                snapshot.connected_ssid[0] = '\0';
                snapshot.rssi_dbm = 0;
            }
        }
    } else {
        snapshot.sta_ip[0] = snapshot.connected_ssid[0] = '\0';
        snapshot.rssi_dbm = 0;
    }
    snapshot.wifi_connected = wifi;
}

void publish_snapshot(NetworkSnapshot& snapshot, bool mqtt, const char* worker_notice,
                      uint32_t& last_ap_read, bool before_dial) {
    const uint32_t now = millis();
    const bool wifi = WiFi.status() == WL_CONNECTED;
    observe_mqtt_session(wifi, mqtt);
    update_station_snapshot(snapshot, wifi, now, last_ap_read, before_dial);
    snapshot.mqtt_connected = wifi && mqtt;
    snapshot.mqtt_last_error = s_mqttLastError;
    if (s_endpoints.count) {
        const MqttEndpoint& endpoint = s_endpoints.items[s_endpointIndex];
        snprintf(snapshot.mqtt_endpoint, sizeof(snapshot.mqtt_endpoint), "%s", endpoint.host);
        snapshot.mqtt_endpoint_port = endpoint.port;
    } else {
        snapshot.mqtt_endpoint[0] = '\0';
        snapshot.mqtt_endpoint_port = 0;
    }
    snapshot.portal_active = web_config_active();
    snapshot.portal_persistent = web_config_persistent();
    snapshot.portal_seconds = web_config_seconds();
    const char* notice = worker_notice[0] ? worker_notice : web_config_notice();
    snprintf(snapshot.notice, sizeof(snapshot.notice), "%s", notice);
    Lock lock;
    if (s_sessionGeneration != s_mailbox.generation()) snapshot.mqtt_connected = false;
    snapshot.service_alive = heartbeat_alive_locked();
    snapshot.portal_starting = s_portalRequested && s_portalOpen;
    s_snapshot = snapshot;
    if (!before_dial) s_timeSynced = time(nullptr) > 1600000000;
}

void worker(void*) {
    WiFi.onEvent(observe_station_loss);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname(s_cfg.device_name.c_str());
    mqtt_refresh_endpoints();
    s_mqtt.setBufferSize(512);
    s_mqtt.setSocketTimeout(2);
    s_mqtt.setCallback(mqtt_callback);
    build_topics();
    web_config_begin(s_cfg);
    if (s_cfg.wifi_ssid.isEmpty()) web_config_open(false);
    NetworkRetry retry;
    NetworkSnapshot snapshot;
    uint32_t last_ap_read = 0;
    bool was_connected = false;
    char worker_notice[48] = "";
#if OTA_ENABLED
    bool ota_started = false;
#endif
    for (;;) {
        bool portal_request, portal_open, reconnect, reset, reset_session, local;
        {
            Lock lock;
            portal_request = s_portalRequested;
            portal_open = s_portalOpen;
            reconnect = s_reconnect;
            reset = s_factoryReset;
            reset_session = s_resetSession;
            local = s_mailbox.local();
            s_portalRequested = s_reconnect = s_factoryReset = s_resetSession = false;
        }
        if (reset) {
            web_config_close();
            mqtt_disconnect();
            bool cleared = web_config_reset();
            snprintf(worker_notice, sizeof(worker_notice), "%s",
                     cleared ? "Factory reset; restarting" : "Factory reset failed");
            {
                Lock lock;
                s_mailbox.invalidate();
                s_lastHeartbeatUs = -1;
                s_snapshot = NetworkSnapshot();
                snprintf(s_snapshot.notice, sizeof(s_snapshot.notice), "%s",
                         cleared ? "Factory reset; restarting" : "Factory reset failed");
            }
            if (cleared) {
                vTaskDelay(pdMS_TO_TICKS(100));
                ESP.restart(); // explicit confirmed reset only; never recovery
            }
        }
        if (portal_request) {
            worker_notice[0] = '\0';
            if (portal_open)
                web_config_open();
            else
                web_config_close();
            retry.reset();
        }
        if (reconnect || reset_session) {
            worker_notice[0] = '\0';
            mqtt_disconnect();
            was_connected = false;
            retry.reset();
            if (reconnect) mqtt_restart_at(0); // Ownership changes keep the working broker.
        }
        serial_console_poll(s_cfg);
        web_config_loop();
        process_brand_request();
        if (s_configAction != ConfigAction::none) {
            mqtt_disconnect(); // Old topics remain in place until the retained offline/LWT handoff.
            if (s_configAction == ConfigAction::reconfigure) {
#if OTA_ENABLED
                if (ota_started) ArduinoOTA.end();
                ota_started = false;
#endif
                build_topics();
                mqtt_refresh_endpoints();
                WiFi.setHostname(s_cfg.device_name.c_str());
            }
            s_configAction = ConfigAction::none;
            was_connected = false;
            retry.reset();
        }

        uint32_t now = millis();
        const bool mqtt = s_mqtt.connected();
        bool wifi = WiFi.status() == WL_CONNECTED;
        bool portal = web_config_active();
        observe_mqtt_session(wifi, mqtt); // A successful retry would erase the loss code.
        auto action = retry.step(now, wifi, mqtt, s_cfg.wifi_ssid.length(),
                                 s_cfg.mqtt_host.length(), local, portal);
        if (action.wifi && !web_config_wifi_pending() && !wifi_scan_active()) {
            // disconnect(false) leaves an active setup AP running. Never force
            // STA-only mode while a portal visit is in progress.
            WiFi.mode(portal ? WIFI_AP_STA : WIFI_STA);
            WiFi.disconnect(false, false);
            WiFi.begin(s_cfg.wifi_ssid.c_str(), s_cfg.wifi_pass.c_str());
        }
        if (wifi) {
#if OTA_ENABLED
            if (!ota_started) {
                ArduinoOTA.setHostname(s_cfg.device_name.c_str());
                ArduinoOTA.begin();
                ota_started = true;
            }
            ArduinoOTA.handle();
#endif
            if (!s_ntpStarted) {
                configTime(NTP_TZ_OFFSET_S, 0, NTP_SERVER1, NTP_SERVER2);
                s_ntpStarted = true;
            }
            if (action.mqtt && !web_config_wifi_pending()) {
                publish_snapshot(snapshot, false, worker_notice, last_ap_read, true);
                // DNS can block longer than the retry interval. Give the shared
                // worker time to serve portal requests before another attempt.
                const bool connected = mqtt_connect();
                if (portal && !connected) retry.last_mqtt = millis();
            }
            s_mqtt.loop();
        } else if (s_mqtt.connected()) {
            mqtt_disconnect();
        }
        bool connected = wifi && s_mqtt.connected();
        if (connected) {
            if (s_onlinePending)
                s_onlinePending = !s_mqtt.publish(s_topicStatus.c_str(), "{\"online\":true}", true);
            publish_pending(!was_connected);
        }
        was_connected = connected;

        publish_snapshot(snapshot, connected, worker_notice, last_ap_read, false);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
} // namespace

void net_set_command_handler(AcCommandHandler handler) {
    s_handler = handler;
}

void net_config_committed(const NetworkSettings& settings) {
    // Only the worker writes s_committed after startup. Main reads it under the lock.
    const bool broker_changed = settings.mqtt_port != s_committed.mqtt_port ||
                                strcmp(settings.mqtt_host, s_committed.mqtt_host) ||
                                strcmp(settings.mqtt_user, s_committed.mqtt_user) ||
                                strcmp(settings.mqtt_pass, s_committed.mqtt_pass);
    const bool network_changed = broker_changed ||
                                 strcmp(settings.topic_prefix, s_committed.topic_prefix) ||
                                 strcmp(settings.device_name, s_committed.device_name) ||
                                 strcmp(settings.wifi_ssid, s_committed.wifi_ssid) ||
                                 strcmp(settings.wifi_pass, s_committed.wifi_pass);
    Lock lock;
    if (network_changed) {
        s_mailbox.invalidate();
        s_lastHeartbeatUs = -1;
        if (broker_changed) s_mqttLastError = 0;
        s_snapshot.mqtt_last_error = s_mqttLastError;
        s_configAction = ConfigAction::reconfigure;
    } else if (settings.brand != s_committed.brand && !s_mailbox.local()) {
        // /cmd has no brand. Fence the old subscription immediately, including
        // commands already popped by main and bytes still in the old socket.
        s_mailbox.invalidate_commands();
        if (s_sessionEstablished && s_configAction == ConfigAction::none)
            s_configAction = ConfigAction::reconnect_mqtt;
    }
    if (s_configAction != ConfigAction::none) s_snapshot.mqtt_connected = false;
    s_committed = settings;
    s_configPending = true;
}

void net_begin(const AppConfig& cfg) {
    if (s_worker) return;
    s_cfg = cfg;
    char error[48];
    config_network_settings(cfg, s_committed, error); // Baseline for the first broker comparison.
    if (xTaskCreatePinnedToCore(worker, "network", 12288, nullptr, 1, &s_worker, 0) != pdPASS) {
        s_worker = nullptr;
        Lock lock;
        s_snapshot = NetworkSnapshot();
        snprintf(s_snapshot.notice, sizeof(s_snapshot.notice), "Network worker allocation failed");
    }
}

void net_loop() {
    NetworkCommand command;
    bool available;
    {
        Lock lock;
        available = s_mailbox.take_command(command);
    }
    if (available && s_handler) s_handler(command.payload, command.length, command.generation);
}

bool net_command_current(uint32_t generation) {
    Lock lock;
    return !s_mailbox.local() && !s_configPending && generation == s_mailbox.generation();
}

static NetworkSnapshot current_snapshot_locked() {
    NetworkSnapshot snapshot = s_snapshot;
    snapshot.service_alive = heartbeat_alive_locked();
    return snapshot;
}
NetworkSnapshot net_snapshot() {
    Lock lock;
    return current_snapshot_locked();
}
bool net_connected() {
    auto snapshot = net_snapshot();
    return snapshot.wifi_connected && snapshot.mqtt_connected;
}
bool net_service_alive() {
    return net_snapshot().service_alive;
}
HeartbeatSnapshot net_heartbeat_snapshot() {
    Lock lock;
    if (s_lastHeartbeatUs < 0) return {false, 0};
    return {true, static_cast<uint32_t>(s_lastHeartbeatUs / 1000)};
}
bool net_time_synced() {
    Lock lock;
    return s_timeSynced;
}
void net_set_local_control(bool local) {
    Lock lock;
    if (s_mailbox.local() != local) {
        s_mailbox.set_local(local);
        s_resetSession = true;
        // Fence the old command stream. Ownership alone does not change the service
        // or the age of its last heartbeat.
        s_snapshot.mqtt_connected = false;
    }
}
void net_request_portal(bool open) {
    Lock lock;
    s_portalRequested = true;
    s_portalOpen = open;
    s_snapshot.portal_starting = open;
}
void net_request_reconnect() {
    Lock lock;
    s_reconnect = true;
}
void net_request_factory_reset() {
    Lock lock;
    s_factoryReset = true;
    s_mailbox.invalidate();
}
bool net_request_brand(uint8_t expected, uint8_t desired) {
    Lock lock;
    if (!s_worker || s_factoryReset || s_brandSave != BrandSave::idle) return false;
    s_expectedBrand = expected;
    s_desiredBrand = desired;
    s_brandSave = BrandSave::requested;
    return true;
}
bool net_take_brand_result(bool& saved) {
    Lock lock;
    if (s_brandSave != BrandSave::saved && s_brandSave != BrandSave::failed) return false;
    saved = s_brandSave == BrandSave::saved;
    s_brandSave = BrandSave::idle;
    return true;
}
bool net_take_config(AppConfig& cfg, NetworkSnapshot& snapshot) {
    NetworkSettings settings;
    {
        Lock lock;
        if (!s_configPending) return false;
        settings = s_committed;
        snapshot = current_snapshot_locked();
        s_configPending = false;
    }
    config_apply_network_settings(cfg, settings);
    return true;
}

void net_publish_state(const AppConfig& cfg, const AcState& state, bool online) {
    StaticJsonDocument<256> doc;
    doc["online"] = online;
    doc["power"] = state.power;
    doc["mode"] = state.mode;
    doc["temp"] = state.temp;
    doc["fan"] = state.fan;
    doc["brand"] = cfg.brand;
    char json[256];
    if (doc.overflowed() || measureJson(doc) >= sizeof(json)) return;
    serializeJson(doc, json, sizeof(json));
    Lock lock;
    s_mailbox.state(json);
}
void net_publish_env(const AppConfig& cfg, int temp_c, int humidity, bool ok) {
    (void)cfg;
    StaticJsonDocument<128> doc;
    doc["temp"] = temp_c;
    doc["humidity"] = humidity;
    doc["ok"] = ok;
    char json[256];
    if (doc.overflowed() || measureJson(doc) >= sizeof(json)) return;
    serializeJson(doc, json, sizeof(json));
    Lock lock;
    s_mailbox.environment(json);
}
bool net_publish_event(const AppConfig& cfg, const char* type, const AcState& prev) {
    (void)cfg;
    if (!net_time_synced() || !type) return false;
    StaticJsonDocument<256> doc;
    doc["type"] = type;
    JsonObject p = doc.createNestedObject("prev");
    p["power"] = prev.power;
    p["mode"] = prev.mode;
    p["temp"] = prev.temp;
    p["fan"] = prev.fan;
    char json[256];
    if (doc.overflowed() || measureJson(doc) >= sizeof(json)) return false;
    serializeJson(doc, json, sizeof(json));
    Lock lock;
    return s_mailbox.event(json);
}
