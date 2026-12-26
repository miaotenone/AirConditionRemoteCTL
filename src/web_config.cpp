#include "web_config.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <memory>
#include <new>
#include <stdio.h>
#include <string.h>
#include "pins.h"
#include "net_mqtt.h"
#include "network_policy.h"
#include "wifi_policy.h"
#include "wifi_scan.h"
#include "portal_page.h"
#include "ir_brands.h"

namespace {
AppConfig* s_cfg = nullptr; // worker-owned, lives for the entire runtime
std::unique_ptr<WiFiManager> s_wm;
PortalClock s_clock;
NetworkSettings s_candidate;
bool s_pendingWifi = false, s_closeRequested = false;
bool s_persistent = false;
uint32_t s_wifiStarted = 0;
char s_notice[48] = "";
const char* s_result = "idle";
char s_requestId[33] = "";
enum class ProbePhase { idle, stopping, ready, associating, linked, verified };
portMUX_TYPE s_probeLock = portMUX_INITIALIZER_UNLOCKED;
ProbePhase s_probePhase = ProbePhase::idle;
uint32_t s_probeGeneration = 0, s_verifiedGeneration = 0;
uint8_t s_probeFailure = 0;
char s_probeSsid[33] = "";

// Runs on Arduino's event task. Only bounded POD crosses back to the worker.
void wifi_event(arduino_event_id_t event, arduino_event_info_t info) {
    portENTER_CRITICAL(&s_probeLock);
    if (event == ARDUINO_EVENT_WIFI_STA_STOP && s_probePhase == ProbePhase::stopping) {
        s_probePhase = ProbePhase::ready;
    } else if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED &&
               s_probePhase == ProbePhase::associating) {
        const auto& connected = info.wifi_sta_connected;
        if (connected.ssid_len == strlen(s_probeSsid) &&
            memcmp(connected.ssid, s_probeSsid, connected.ssid_len) == 0) {
            s_probeFailure = 0;
            s_probePhase = ProbePhase::linked;
        }
    } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP && s_probePhase == ProbePhase::linked) {
        s_verifiedGeneration = s_probeGeneration;
        s_probePhase = ProbePhase::verified;
    } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED &&
               (s_probePhase == ProbePhase::associating || s_probePhase == ProbePhase::linked ||
                s_probePhase == ProbePhase::verified)) {
        s_probeFailure = info.wifi_sta_disconnected.reason;
        s_probePhase = ProbePhase::associating;
    }
    portEXIT_CRITICAL(&s_probeLock);
}

void finish_probe() {
    portENTER_CRITICAL(&s_probeLock);
    s_probePhase = ProbePhase::idle;
    portEXIT_CRITICAL(&s_probeLock);
    if (!wifi_scan_active()) WiFi.setAutoReconnect(true);
}

void begin_probe() {
    wifi_scan_cancel();
    portENTER_CRITICAL(&s_probeLock);
    const bool stopping = s_probePhase == ProbePhase::stopping;
    ++s_probeGeneration;
    s_probeFailure = 0;
    strcpy(s_probeSsid, s_candidate.wifi_ssid);
    s_probePhase = ProbePhase::stopping;
    portEXIT_CRITICAL(&s_probeLock);
    WiFi.setAutoReconnect(false);
    if (stopping) return; // the outstanding stop barrier serves the latest candidate
    // A full STA stop is an event-queue barrier: previous association/GOT_IP
    // events precede STOP. Keep the AP up, then start the candidate only once
    // that barrier is observed. Neither status() nor driver config proves this.
    if (!(WiFi.getMode() & WIFI_STA)) WiFi.mode(web_config_active() ? WIFI_AP_STA : WIFI_STA);
    WiFi.mode(web_config_active() ? WIFI_AP : WIFI_OFF);
}

void notice(const char* text) {
    snprintf(s_notice, sizeof(s_notice), "%s", text);
}

void form() {
    s_wm->server->sendHeader("Cache-Control", "no-store");
    s_wm->server->send_P(200, "text/html; charset=utf-8", portal_page_html());
}

void send_json(const JsonDocument& doc) {
    auto& server = *s_wm->server;
    server.sendHeader("Cache-Control", "no-store");
    if (doc.overflowed()) {
        server.send(503, "application/json", "{\"message\":\"Response allocation failed\"}");
        return;
    }
    String body;
    serializeJson(doc, body);
    server.send(200, "application/json; charset=utf-8", body);
}

void config_request() {
    if (!s_cfg) return;
    // Borrow the worker-owned host list until send_json returns. Only the
    // shorter SSID, user, topic, device name and brand need string storage.
    StaticJsonDocument<JSON_OBJECT_SIZE(10) + JSON_ARRAY_SIZE(ir_brand_group_count) +
                       ir_brand_group_count * JSON_OBJECT_SIZE(3) + 320>
        doc;
    char brand[3];
    snprintf(brand, sizeof(brand), "%02X", unsigned(s_cfg->brand));
    doc["wifi_ssid"] = s_cfg->wifi_ssid;
    doc["wifi_password_saved"] = !s_cfg->wifi_pass.isEmpty();
    doc["mqtt_host"] = s_cfg->mqtt_host.c_str();
    doc["mqtt_port"] = s_cfg->mqtt_port;
    doc["mqtt_user"] = s_cfg->mqtt_user;
    doc["mqtt_password_saved"] = !s_cfg->mqtt_pass.isEmpty();
    doc["topic_prefix"] = s_cfg->topic_prefix;
    doc["device_name"] = s_cfg->device_name;
    doc["brand"] = brand;
    auto groups = doc.createNestedArray("brand_groups");
    for (const auto& group : ir_brand_groups) {
        auto entry = groups.createNestedObject();
        entry["name"] = group.name;
        entry["first"] = group.first;
        entry["last"] = group.last;
    }
    send_json(doc);
}

void status_request() {
    StaticJsonDocument<JSON_OBJECT_SIZE(11) + 192> doc;
    const bool connected = WiFi.status() == WL_CONNECTED;
    const auto network = net_snapshot();
    doc["wifi_connected"] = connected;
    doc["wifi_pending"] = s_pendingWifi;
    doc["mqtt_connected"] = connected && network.mqtt_connected;
    doc["mqtt_endpoint"] = network.mqtt_endpoint;
    doc["mqtt_port"] = network.mqtt_endpoint_port;
    doc["portal_persistent"] = web_config_persistent();
    doc["seconds"] = web_config_seconds();
    doc["ip"] = connected ? WiFi.localIP().toString() : String("");
    doc["result"] = s_pendingWifi ? "testing" : s_result;
    doc["message"] = s_notice;
    doc["request_id"] = s_requestId;
    send_json(doc);
}

void scan_request() {
    DynamicJsonDocument doc(4096);
    const char* state = "busy";
    const char* message = "WiFi test in progress";
    auto networks = doc.createNestedArray("networks");
    if (!s_pendingWifi) {
        wifi_scan_poll();
        const bool refresh = s_wm->server->hasArg("refresh") && s_wm->server->arg("refresh") == "1";
        const auto result = wifi_scan_request(refresh);
        state = result == WifiScanState::scanning ? "scanning"
                : result == WifiScanState::ready  ? "ready"
                                                  : "error";
        message = result == WifiScanState::scanning ? "Scanning WiFi"
                  : result == WifiScanState::ready  ? ""
                                                    : "WiFi scan failed; refresh to retry";
        if (result == WifiScanState::ready) {
            for (unsigned i = 0; i < wifi_scan_count(); ++i) {
                const auto& entry = wifi_scan_network(i);
                auto network = networks.createNestedObject();
                network["ssid"] = entry.ssid;
                network["rssi"] = entry.rssi;
                network["secure"] = entry.secure;
            }
        }
    }
    doc["state"] = state;
    doc["message"] = message;
    send_json(doc);
}

void save_request() {
    auto& server = *s_wm->server;
    // Optional correlation token, not authentication and never a credential.
    // Plain-text POST responses and older clients remain compatible.
    s_requestId[0] = '\0';
    const String requestId = server.arg("request_id");
    bool validId = requestId.length() <= 32;
    for (unsigned i = 0; validId && i < requestId.length(); ++i) {
        const char c = requestId.c_str()[i];
        validId =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    }
    if (!validId) {
        s_result = "error";
        notice("Invalid request identifier");
        server.send(400, "text/plain", s_notice);
        return;
    }
    const char* names[] = {"wifi_ssid", "wifi_pass",    "mqtt_host",   "mqtt_port", "mqtt_user",
                           "mqtt_pass", "topic_prefix", "device_name", "brand"};
    String values[9]; // owning strings stay alive through validation/copy
    const char* args[9] = {};
    for (unsigned i = 0; i < 9; ++i) {
        if (!server.hasArg(names[i])) continue;
        values[i] = server.arg(names[i]);
        if (values[i].length() != strlen(values[i].c_str())) {
            s_result = "error";
            notice("Configuration contains NUL bytes");
            server.send(400, "text/plain", s_notice);
            return;
        }
        args[i] = values[i].c_str();
    }
    NetworkConfigPatch patch;
    patch.wifi_ssid = args[0];
    patch.wifi_pass = args[1];
    patch.mqtt_host = args[2];
    patch.mqtt_port = args[3];
    patch.mqtt_user = args[4];
    patch.mqtt_pass = args[5];
    patch.topic_prefix = args[6];
    patch.device_name = args[7];
    patch.brand = args[8];
    patch.wifi_open = server.hasArg("wifi_open") && server.arg("wifi_open") == "1";
    char error[48];
    const bool applied = web_config_apply(patch, error);
    strcpy(s_requestId, requestId.c_str());
    if (!applied) {
        // Validation and persistence failures are explicit, and never echo the
        // submitted request or a password. The detail also reaches the OLED.
        bool storage = strcmp(error, "Configuration write failed") == 0;
        server.send(storage ? 500 : 400, "text/plain", error);
        return;
    }
    server.send(200, "text/plain",
                s_pendingWifi
                    ? "App settings saved. Testing WiFi; old credentials retained until success."
                    : "Settings saved. Blank values preserved.");
}

void register_handlers() {
    // WiFiManager invokes this BEFORE installing its own routes, so these
    // handlers win in the pinned core's first-match WebServer router. We own
    // saving rather than letting handleWifiSave persist untested WiFi first.
    auto& server = *s_wm->server;
    server.on("/", form);
    server.on("/wifi", form);
    server.on("/0wifi", form);
    server.on("/param", form);
    server.on("/save", HTTP_POST, save_request);
    server.on("/api/config", config_request);
    server.on("/api/status", status_request);
    server.on("/api/scan", scan_request);
    server.on("/wifisave", []() { s_wm->server->send(403, "text/plain", "Use the setup form"); });
    server.on("/paramsave", []() { s_wm->server->send(403, "text/plain", "Use the setup form"); });
    auto close = []() {
        s_closeRequested = true; // do not destroy the server from its callback
        s_wm->server->send(200, "text/plain", "Setup AP closing; local control continues");
    };
    server.on("/exit", close);
    server.on("/close", close);
    auto forbidden = []() {
        s_wm->server->send(403, "text/plain",
                           "Use the device's physically confirmed reset or OTA service");
    };
    server.on("/restart", forbidden);
    server.on("/erase", forbidden);
    server.on("/update", forbidden);
    server.on("/u", forbidden);
    server.on("/info", forbidden);
    server.on("/status", []() { s_wm->server->send(200, "text/plain", s_notice); });
}

void join(const NetworkSettings& settings) {
    WiFi.mode(web_config_active() ? WIFI_AP_STA : WIFI_STA);
    WiFi.disconnect(false, false);
    if (settings.wifi_ssid[0]) WiFi.begin(settings.wifi_ssid, settings.wifi_pass);
}

void resume_committed_wifi() {
    NetworkSettings settings;
    char error[48];
    if (s_cfg && config_network_settings(*s_cfg, settings, error)) join(settings);
}

bool commit_verified_wifi(char (&error)[48]) {
    // The probe verifies just these credentials. Other settings may have been
    // saved on the worker while association/DHCP was pending.
    NetworkSettings latest;
    if (!config_network_settings(*s_cfg, latest, error)) return false;
    strcpy(latest.wifi_ssid, s_candidate.wifi_ssid);
    strcpy(latest.wifi_pass, s_candidate.wifi_pass);
    return config_commit_network_settings(*s_cfg, latest, true, error, net_config_committed);
}
} // namespace

bool reset_button_hold_detected() {
    static bool down = false, fired = false;
    static uint32_t since = 0;
    if (digitalRead(PIN_BOOT) != LOW) {
        down = fired = false;
        return false;
    }
    if (!down) {
        down = true;
        since = millis();
    }
    if (!fired && uint32_t(millis() - since) >= 3000) {
        fired = true;
        return true;
    }
    return false;
}

void web_config_run(AppConfig& cfg) {
    if (cfg.wifi_ssid.isEmpty()) net_request_portal(true);
}

void web_config_begin(AppConfig& cfg) {
    static bool events_registered = false;
    if (!events_registered) {
        WiFi.onEvent(wifi_event);
        events_registered = true;
    }
    finish_probe();
    s_cfg = &cfg;
    s_pendingWifi = s_closeRequested = false;
    s_notice[0] = '\0';
    s_result = "idle";
    s_requestId[0] = '\0';
    wifi_scan_cancel();
}

void web_config_open(bool persistent) {
    if (!s_cfg) return;
    if (web_config_active()) {
        s_persistent = s_persistent || persistent;
        return;
    }
    if (!s_wm) {
        s_wm.reset(new (std::nothrow) WiFiManager);
        if (!s_wm) {
            notice("Portal allocation failed");
            return;
        }
        s_wm->setDebugOutput(false);
        s_wm->setConfigPortalBlocking(false);
        s_wm->setConfigPortalTimeout(0); // our idle/hard clock owns shutdown
        s_wm->setRestorePersistent(false);
        s_wm->setShowPassword(false);
        s_wm->setShowInfoErase(false);
        s_wm->setShowInfoUpdate(false);
        s_wm->setDisableConfigPortal(false);
        s_wm->setWebServerCallback(register_handlers);
    }
    notice("Setup AP open");
    wifi_scan_cancel();
    s_persistent = persistent;
    s_closeRequested = false;
    s_wm->startConfigPortal(WIFI_PORTAL_AP_NAME, WIFI_PORTAL_AP_PASS);
    if (!web_config_active()) {
        notice("Setup AP failed to start");
        return;
    }
    // WiFiManager may disable an unassociated STA during AP startup. Restore
    // AP+STA, not STA-only, so driver retries and local setup can coexist.
    WiFi.mode(WIFI_AP_STA);
    s_clock.open(millis());
    Serial.printf("[wifi] setup AP '%s' password '%s' at 192.168.4.1\n", WIFI_PORTAL_AP_NAME,
                  WIFI_PORTAL_AP_PASS);
}

void web_config_close() {
    wifi_scan_cancel();
    s_closeRequested = false;
    s_persistent = false;
    if (s_wm && s_wm->getConfigPortalActive()) s_wm->stopConfigPortal();
    // WiFiManager restores the mode it saw on entry; explicitly retain STA
    // support afterwards so a portal opened on first boot can later reconnect.
    WiFi.mode(WIFI_STA);
    notice("Setup AP closed; local ready");
}

bool web_config_apply(const NetworkConfigPatch& patch, char (&error)[48]) {
    s_requestId[0] = '\0'; // serial/direct updates must not impersonate a prior HTTP save
    if (!s_cfg) {
        snprintf(error, sizeof(error), "Configuration worker not ready");
        return false;
    }
    NetworkSettings base, staged;
    if (!config_network_settings(*s_cfg, base, error)) return false;
    if (s_pendingWifi) {
        strcpy(base.wifi_ssid, s_candidate.wifi_ssid);
        strcpy(base.wifi_pass, s_candidate.wifi_pass);
    }
    if (!network_settings_patch(base, patch, staged, error)) {
        s_result = "error";
        notice(error);
        return false;
    }
    if (!config_commit_network_settings(*s_cfg, staged, false, error, net_config_committed)) {
        s_result = "error";
        notice(error);
        return false;
    }
    bool new_wifi = strcmp(staged.wifi_ssid, s_cfg->wifi_ssid.c_str()) != 0 ||
                    strcmp(staged.wifi_pass, s_cfg->wifi_pass.c_str()) != 0;
    if (new_wifi) {
        bool changed_candidate = !s_pendingWifi || strcmp(staged.wifi_ssid, base.wifi_ssid) != 0 ||
                                 strcmp(staged.wifi_pass, base.wifi_pass) != 0;
        s_candidate = staged;
        s_pendingWifi = true;
        if (changed_candidate) {
            s_wifiStarted = millis();
            begin_probe();
        }
        notice("Testing WiFi; old config kept");
        s_result = "testing";
    } else {
        s_pendingWifi = false;
        finish_probe();
        notice("Settings saved");
        s_result = "saved";
    }
    return true;
}

void web_config_loop() {
    wifi_scan_poll();
    if (web_config_active()) {
        s_wm->process();
        if (s_closeRequested ||
            (!s_persistent && s_clock.tick(millis(), WiFi.softAPgetStationNum() > 0))) {
            web_config_close();
        }
    }
    if (!s_pendingWifi || !s_cfg) return;
    portENTER_CRITICAL(&s_probeLock);
    const bool start = s_probePhase == ProbePhase::ready;
    if (start) s_probePhase = ProbePhase::associating;
    const bool verified =
        s_probePhase == ProbePhase::verified && s_verifiedGeneration == s_probeGeneration;
    const uint8_t failure = s_probeFailure;
    portEXIT_CRITICAL(&s_probeLock);
    if (start) join(s_candidate);
    if (verified && WiFi.status() == WL_CONNECTED) {
        wifi_config_t raw = {};
        char ssid[33], pass[65];
        if (esp_wifi_get_config(WIFI_IF_STA, &raw) == ESP_OK) {
            wifi_field_copy(ssid, sizeof(ssid), reinterpret_cast<const char*>(raw.sta.ssid),
                            sizeof(raw.sta.ssid));
            wifi_field_copy(pass, sizeof(pass), reinterpret_cast<const char*>(raw.sta.password),
                            sizeof(raw.sta.password));
            if (strcmp(ssid, s_candidate.wifi_ssid) == 0 &&
                strcmp(pass, s_candidate.wifi_pass) == 0) {
                char error[48];
                bool saved = commit_verified_wifi(error);
                s_pendingWifi = false;
                finish_probe();
                if (saved) {
                    notice("WiFi tested and saved");
                    s_result = "saved";
                } else {
                    s_result = "error";
                    notice(error);
                    resume_committed_wifi();
                }
                return;
            }
        }
    }
    if (uint32_t(millis() - s_wifiStarted) >= WIFI_STA_TIMEOUT_MS) {
        s_pendingWifi = false;
        finish_probe();
        if (failure == WIFI_REASON_AUTH_EXPIRE)
            notice("WiFi authentication timed out; old config kept");
        else if (failure == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 failure == WIFI_REASON_HANDSHAKE_TIMEOUT)
            notice("WiFi handshake timed out; old config kept");
        else if (failure == WIFI_REASON_AUTH_FAIL)
            notice("WiFi authentication failed; old config kept");
        else if (failure == WIFI_REASON_NO_AP_FOUND)
            notice("WiFi not found; old config kept");
        else
            notice("WiFi failed; old config kept");
        s_result = "failed";
        resume_committed_wifi();
    }
}

bool web_config_active() {
    return s_wm && s_wm->getConfigPortalActive();
}
bool web_config_persistent() {
    return web_config_active() && s_persistent;
}
bool web_config_wifi_pending() {
    return s_pendingWifi;
}
unsigned web_config_seconds() {
    return web_config_active() && !s_persistent ? s_clock.seconds(millis()) : 0;
}
const char* web_config_notice() {
    return s_notice;
}
bool web_config_reset() {
    if (s_wm && web_config_active()) web_config_close();
    s_pendingWifi = false;
    finish_probe();
    WiFi.persistent(false);
    bool driver = WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    driver = driver && esp_wifi_restore() == ESP_OK;
    bool app = config_store_clear();
    return driver && app;
}
