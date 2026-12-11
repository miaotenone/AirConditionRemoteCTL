#include "net_mqtt.h"
#include "web_config.h"
#include "serial_console.h"
#include "wifi_scan.h"
#include <PubSubClient.h>
#include <esp_wifi.h>
#include <freertos/task.h>
#include <ArduinoOTA.h>
#include <cstdio>
#include <cstring>
#include <time.h>
#include <ArduinoJson.h>

static int failures = 0, handler_calls = 0;
static bool portal_active = false, portal_committed = false, reset_success = true;
static bool portal_persistent = false;
static unsigned serial_polls = 0;
static AppConfig* worker_config = nullptr;
static void expect(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
static uint32_t delivered_generation = 0;
static void handler(const char* payload, size_t length, uint32_t generation) {
    ++handler_calls;
    delivered_generation = generation;
    expect("main receives an owning copy of command",
           std::string(payload, length) == "{\"temp\":23}");
}

// Narrow hardware adapters: the real worker, serializers, mailbox, and retry
// policies remain linked. Fake portal/serial only replace external I/O.
void web_config_begin(AppConfig& cfg) {
    worker_config = &cfg;
}
void web_config_open(bool persistent) {
    portal_active = true;
    portal_persistent = persistent;
}
void web_config_close() {
    portal_active = false;
}
void web_config_loop() {}
bool web_config_active() {
    return portal_active;
}
bool web_config_persistent() {
    return portal_active && portal_persistent;
}
bool web_config_wifi_pending() {
    return false;
}
unsigned web_config_seconds() {
    return portal_active ? 180 : 0;
}
const char* web_config_notice() {
    return "";
}
bool web_config_take_commit() {
    bool value = portal_committed;
    portal_committed = false;
    return value;
}
bool web_config_reset() {
    return reset_success;
}
bool serial_console_poll(AppConfig&) {
    ++serial_polls;
    return false;
}

int main(int argc, char** argv) {
    AppConfig cfg;
    cfg.wifi_ssid = "known-good";
    cfg.wifi_pass = "password123";
    cfg.mqtt_host = "broker";
    if (argc > 1 && std::strcmp(argv[1], "--association-before-scan") == 0) {
        net_begin(cfg);
        net_request_portal(true);
        unsigned tick = 0;
        test_worker_tick = [&]() {
            if (++tick == 1) {
                expect("worker first attempts the saved offline network", WiFi.begin_calls == 1);
                WiFi.mode(WIFI_AP_STA);
                WiFi.automatic_stop_event = false;
                WiFi.scan_start_result = WIFI_SCAN_RUNNING;
                expect("scan after association waits nonblocking for station stop",
                       wifi_scan_request(true) == WifiScanState::scanning && !WiFi.scan_calls);
                WiFi.emit(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, "", WIFI_REASON_NO_AP_FOUND);
                wifi_scan_poll();
                expect("core reconnect and driver scan stay suspended until stop barrier",
                       !WiFi.getAutoReconnect() && WiFi.begin_calls == 1 && !WiFi.scan_calls &&
                           (WiFi.getMode() & WIFI_AP));
                WiFi.emit(ARDUINO_EVENT_WIFI_STA_STOP);
                expect("association-first scan starts after stop without losing setup AP",
                       wifi_scan_poll() == WifiScanState::scanning && WiFi.scan_calls == 1 &&
                           WiFi.getMode() == WIFI_AP_STA);
                test_now += 15000;
            } else if (tick == 2) {
                expect("worker never redials during association-first scan", WiFi.begin_calls == 1);
                WiFi.scan_result = 0;
                expect("scan completion restores the previous reconnect policy",
                       wifi_scan_poll() == WifiScanState::ready && WiFi.getAutoReconnect());
                test_now += 15000;
            } else {
                expect("worker resumes saved network after scan ownership ends",
                       WiFi.begin_calls == 2);
                WiFi.automatic_stop_event = true;
                WiFi.scan_start_result = WIFI_SCAN_FAILED;
                expect("failed scan also releases reconnect ownership",
                       wifi_scan_request(true) == WifiScanState::error && WiFi.getAutoReconnect());
                WiFi.scan_start_result = WIFI_SCAN_RUNNING;
                wifi_scan_request(true);
                wifi_scan_cancel();
                expect("cancelled scan restores reconnect without closing AP",
                       !wifi_scan_active() && WiFi.getAutoReconnect() &&
                           WiFi.getMode() == WIFI_AP_STA);
                WiFi.status_value = WL_CONNECTED;
                const auto old_disconnects = WiFi.disconnect_calls;
                wifi_scan_request(true);
                expect("scan of a healthy connection never disconnects it",
                       WiFi.status() == WL_CONNECTED && WiFi.disconnect_calls == old_disconnects);
                wifi_scan_cancel();
                WiFi.status_value = WL_DISCONNECTED;
                WiFi.automatic_stop_event = false;
                const auto scans_before_stop_timeout = WiFi.scan_calls;
                wifi_scan_request(true);
                test_now += 15001;
                expect("missing station-stop event releases radio with a bounded scan error",
                       wifi_scan_poll() == WifiScanState::error && WiFi.getAutoReconnect() &&
                           WiFi.scan_calls == scans_before_stop_timeout);
                throw StopWorker{};
            }
        };
        try {
            test_worker(test_worker_arg);
        } catch (const StopWorker&) {
        }
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--scan-coordination") == 0) {
        net_begin(cfg);
        WiFi.scan_start_result = WIFI_SCAN_RUNNING;
        wifi_scan_request(true);
        unsigned tick = 0;
        test_worker_tick = [&]() {
            if (++tick == 1) {
                expect("worker defers automatic station redial while a scan owns the radio",
                       !WiFi.begin_calls && wifi_scan_active());
                WiFi.scan_result = 0;
                wifi_scan_poll();
                test_now += 15000; // existing independent station-redial interval
            } else {
                expect("station retries resume once the shared scan completes",
                       WiFi.begin_calls == 1);
                throw StopWorker{};
            }
        };
        try {
            test_worker(test_worker_arg);
        } catch (const StopWorker&) {
        }
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--publication-retries") == 0) {
        net_begin(cfg);
        WiFi.status_value = WL_CONNECTED;
        auto& mqtt = *PubSubClient::instance;
        unsigned online_attempts = 0, event_attempts = 0, tick = 0;
        bool offline_ok = true;
        std::memcpy(test_associated_ap.ssid, "first-ap", sizeof("first-ap"));
        test_associated_ap.rssi = -61;
        mqtt.on_connect = []() {
            const auto snapshot = net_snapshot();
            expect("first dial exposes live STA while MQTT connect is in flight",
                   snapshot.wifi_connected && !snapshot.mqtt_connected &&
                       !std::strcmp(snapshot.connected_ssid, "first-ap") &&
                       !std::strcmp(snapshot.sta_ip, "192.0.2.7") && snapshot.rssi_dbm == -61);
            expect("interim link diagnostics do not enable event admission early",
                   !net_time_synced());
        };
        mqtt.allow_publish = [&](const Published& message) {
            if (message.topic == "ac/status" && message.payload == "{\"online\":true}")
                return ++online_attempts != 1;
            if (message.topic == "ac/event") return ++event_attempts != 1;
            if (message.payload == "{\"online\":false}") return offline_ok;
            return true;
        };
        auto last_payload = [&](const char* topic) {
            std::string result;
            for (const auto& message : mqtt.published)
                if (message.topic == topic) result = message.payload;
            return result;
        };
        AcState previous;
        test_worker_tick = [&]() {
            ++tick;
            if (tick == 1) {
                mqtt.on_connect = nullptr;
                expect("failed online announcement is not claimed as published",
                       last_payload("ac/status").empty());
                net_publish_event(cfg, "failsafe_off", previous);
            } else if (tick == 2) {
                expect("online announcement retries without reconnecting",
                       last_payload("ac/status") == "{\"online\":true}" && mqtt.connect_calls == 1);
                expect("failed event send is not acknowledged",
                       !net_publish_event(cfg, "failsafe_off", previous));
                test_epoch += 601;
            } else if (tick == 3) {
                StaticJsonDocument<512> doc;
                const auto event = last_payload("ac/event");
                expect("event retry uses fresh send time and acknowledges only success",
                       !deserializeJson(doc, event) && doc["ts"].as<long>() == 1700000601 &&
                           net_publish_event(cfg, "failsafe_off", previous));
                net_request_reconnect();
                mqtt.connect_ok = false;
                mqtt.connect_error = 5;
            } else if (tick == 4) {
                expect("failed intentional reconnect leaves retained status offline",
                       last_payload("ac/status") == "{\"online\":false}" && !net_connected());
                expect("MQTT diagnostic reports the broker's refusal",
                       net_snapshot().mqtt_last_error == 5);
                net_request_reconnect();
                mqtt.connect_error = -4;
            } else if (tick == 5) {
                expect("a later transport failure replaces the refusal",
                       net_snapshot().mqtt_last_error == -4);
                mqtt.connect_ok = true;
                net_request_reconnect();
            } else if (tick == 6) {
                expect("successful reconnect retains the last failure for this broker",
                       net_connected() && net_snapshot().mqtt_last_error == -4);
                worker_config->brand = 0x20;
                portal_committed = true;
                mqtt.on_connect = []() {
                    AppConfig committed;
                    NetworkSnapshot snapshot;
                    const bool pending = net_take_config(committed, snapshot);
                    expect("same-broker commit exposes disconnection during reconnect",
                           pending && committed.brand == 0x20 && !snapshot.mqtt_connected &&
                               snapshot.mqtt_last_error == -4);
                };
            } else if (tick == 7) {
                expect("unrelated configuration commit retains the broker failure",
                       net_connected() && net_snapshot().mqtt_last_error == -4);
                worker_config->topic_prefix = "new";
                worker_config->mqtt_host = "new-broker";
                portal_committed = true;
                mqtt.on_connect = []() {
                    AppConfig committed;
                    NetworkSnapshot snapshot;
                    const bool pending = net_take_config(committed, snapshot);
                    expect("new broker is visibly disconnected without an old error during connect",
                           pending && committed.mqtt_host == "new-broker" &&
                               !snapshot.mqtt_connected && snapshot.mqtt_last_error == 0);
                };
            } else if (tick == 8) {
                mqtt.on_connect = nullptr;
                expect("new broker and topic receive online status",
                       mqtt.server == "new-broker" &&
                           last_payload("new/status") == "{\"online\":true}");
                expect("new broker does not inherit previous failure",
                       net_snapshot().mqtt_last_error == 0);
                offline_ok = false;
                worker_config->topic_prefix = "third";
                portal_committed = true;
            } else if (tick == 9) {
                expect("failed offline publish preserves LWT on abandoned topic",
                       last_payload("new/status") == "{\"online\":false}" &&
                           last_payload("third/status") == "{\"online\":true}");
                expect("intentional transport stop during reconfiguration is not a broker loss",
                       net_snapshot().mqtt_last_error == 0);
                offline_ok = true;
                worker_config->topic_prefix = "fourth";
                portal_committed = true;
            } else if (tick == 10) {
                expect("successful config handoff publishes old-topic offline before leaving",
                       last_payload("third/status") == "{\"online\":false}" &&
                           last_payload("fourth/status") == "{\"online\":true}");
                mqtt.connected_value = false; // Broker dropped TCP between worker iterations.
                test_now += 5000;
            } else if (tick == 11) {
                expect("session loss before retry survives a successful same-tick reconnect",
                       net_connected() && net_snapshot().mqtt_last_error == -3);
                mqtt.on_loop = [&]() { mqtt.expire_keepalive(); };
            } else if (tick == 12) {
                expect("keepalive timeout inside MQTT loop is visible before retry",
                       !net_connected() && net_snapshot().mqtt_last_error == -4);
                mqtt.on_loop = nullptr;
                test_now += 5000;
            } else if (tick == 13) {
                expect("successful recovery preserves the last established-session timeout",
                       net_connected() && net_snapshot().mqtt_last_error == -4);
                offline_ok = false;
                net_request_reconnect();
                std::memcpy(test_associated_ap.ssid, "other-ap", sizeof("other-ap"));
                test_associated_ap.rssi = -42;
                mqtt.on_connect = []() {
                    const auto snapshot = net_snapshot();
                    expect("manual reconnect exposes MQTT down and current AP before dialing",
                           snapshot.wifi_connected && !snapshot.mqtt_connected &&
                               snapshot.mqtt_last_error == -4 && snapshot.rssi_dbm == -42 &&
                               !std::strcmp(snapshot.connected_ssid, "other-ap"));
                };
            } else if (tick == 14) {
                mqtt.on_connect = nullptr;
                expect("intentional reconnect preserves timeout even when it has to stop TCP",
                       net_connected() && net_snapshot().mqtt_last_error == -4);
                WiFi.status_value = WL_DISCONNECTED;
                mqtt.connected_value = false;
            } else if (tick == 15) {
                expect("ordinary WiFi outage does not replace the previous MQTT error",
                       !net_connected() && net_snapshot().mqtt_last_error == -4);
                WiFi.status_value = WL_CONNECTED;
            } else if (tick == 16) {
                expect("WiFi recovery retains the established-session error",
                       net_connected() && net_snapshot().mqtt_last_error == -4);
                mqtt.on_loop = [&]() {
                    WiFi.status_value = WL_DISCONNECTED;
                    mqtt.connected_value = false;
                };
            } else {
                expect("WiFi loss during MQTT loop is not reported as a broker loss",
                       !net_connected() && net_snapshot().mqtt_last_error == -4);
                throw StopWorker{};
            }
        };
        try {
            test_worker(test_worker_arg);
        } catch (const StopWorker&) {
        }
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--allocation-failure") == 0) {
        test_task_allocation = false;
        net_begin(cfg);
        expect("task allocation failure stays offline and visibly reports failure",
               !test_worker && !net_connected() &&
                   std::strstr(net_snapshot().notice, "allocation failed"));
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--unprovisioned") == 0) {
        cfg.wifi_ssid = "";
        cfg.wifi_pass = "";
        net_begin(cfg);
        unsigned zero_tick = 0;
        test_worker_tick = [&]() {
            ++zero_tick;
            if (zero_tick == 1) {
                expect("zero configuration auto-opens setup AP",
                       portal_active && !WiFi.begin_calls && !net_snapshot().portal_persistent);
                net_request_portal(false);
            } else {
                expect("closed zero-config portal stays offline instead of reopening",
                       !portal_active && !WiFi.begin_calls);
                throw StopWorker{};
            }
        };
        try {
            test_worker(test_worker_arg);
        } catch (const StopWorker&) {
        }
        return failures ? 1 : 0;
    }
    AcState state;
    net_set_command_handler(handler);
    net_begin(cfg);
    expect("begin starts a worker without dialing network on main",
           test_worker && !WiFi.begin_calls && !PubSubClient::instance->connect_calls);
    net_publish_state(cfg, state, false); // edits/heartbeats queued while offline
    expect("main publication only queues data", PubSubClient::instance->published.empty());
    auto& mqtt = *PubSubClient::instance;
    unsigned tick = 0;
    test_worker_tick = [&]() {
        ++tick;
        if (tick == 1) {
            expect("worker owns station dial", WiFi.begin_calls == 1 && serial_polls == 1);
            expect("OTA waits for STA association", ArduinoOTA.begin_calls == 0);
            expect("routine WiFi retry does not replace overview footer",
                   net_snapshot().notice[0] == '\0');
            const auto snapshot = net_snapshot();
            expect("offline snapshots have no current SSID, RSSI or fabricated MQTT error",
                   !snapshot.connected_ssid[0] && snapshot.rssi_dbm == 0 &&
                       snapshot.mqtt_last_error == 0);
            std::memcpy(test_associated_ap.ssid, "0123456789abcdefghijklmnopqrstuv", 33);
            test_associated_ap.rssi = -57;
            WiFi.status_value = WL_CONNECTED;
        } else if (tick == 2) {
            expect("routine online status does not replace overview footer",
                   net_snapshot().notice[0] == '\0');
            expect("connected worker initializes and services OTA",
                   ArduinoOTA.begin_calls == 1 && ArduinoOTA.handle_calls == 1 &&
                       ArduinoOTA.hostname == "ac-gateway");
            bool retained_state = false;
            bool online_state = false;
            for (const auto& sent : mqtt.published) {
                if (sent.topic == "ac/state" && sent.retained &&
                    sent.payload.find("\"temp\":24") != std::string::npos)
                    retained_state = true;
                if (sent.topic == "ac/state" &&
                    sent.payload.find("\"online\":true") != std::string::npos)
                    online_state = true;
            }
            expect("queued state is published retained after connection", retained_state);
            expect("reconnect derives state online at publication, not enqueue", online_state);
            char topic[] = "ac/cmd";
            byte payload[] = "{\"temp\":23}";
            mqtt.callback(topic, payload, sizeof(payload) - 1);
            std::memset(payload, 'X', sizeof(payload) - 1);
            expect("MQTT callback never invokes main handler", handler_calls == 0);
            net_loop();
            expect("main drain delivers command", handler_calls == 1);
            expect("popped command carries a currently executable generation",
                   net_command_current(delivered_generation));
            expect("snapshot contains WiFi, MQTT and address",
                   net_snapshot().wifi_connected && net_connected() &&
                       !std::strcmp(net_snapshot().sta_ip, "192.0.2.7"));
            const auto snapshot = net_snapshot();
            expect("snapshot gets the full SSID and RSSI from the live association",
                   !std::strcmp(snapshot.connected_ssid, "0123456789abcdefghijklmnopqrstuv") &&
                       snapshot.rssi_dbm == -57 && snapshot.mqtt_last_error == 0);
            expect("event admission is not send acknowledgment",
                   !net_publish_event(cfg, "failsafe_off", state));
            test_epoch += 601;
        } else if (tick == 3) {
            expect("a stable link does not query the AP on every worker tick", test_ap_reads == 1);
            expect("event success follows actual worker publication",
                   net_publish_event(cfg, "failsafe_off", state));
            bool event_not_retained = false;
            bool event_fresh = false;
            for (const auto& sent : mqtt.published) {
                if (sent.topic == "ac/event" && !sent.retained) {
                    event_not_retained = true;
                    StaticJsonDocument<512> doc;
                    expect("event JSON parses completely", !deserializeJson(doc, sent.payload));
                    event_fresh = doc["ts"].as<long>() == 1700000601;
                    if (!event_fresh) std::printf("event payload: %s\n", sent.payload.c_str());
                }
            }
            expect("event remains non-retained", event_not_retained);
            expect("queued event timestamp is actual send time after a long outage", event_fresh);
            net_request_portal(true);
        } else if (tick == 4) {
            expect("runtime portal request serviced by worker",
                   portal_active && net_snapshot().portal_active &&
                       net_snapshot().portal_persistent);
            auto dials = WiFi.begin_calls;
            mqtt.connected_value = false;
            mqtt.connect_ok = false;
            std::memcpy(test_associated_ap.ssid, "roamed", sizeof("roamed"));
            test_associated_ap.rssi = -72;
            test_now += 600000;
            expect("broker outage has not redialed WiFi", WiFi.begin_calls == dials);
        } else if (tick == 5) {
            const auto snapshot = net_snapshot();
            expect("a persistent link refreshes its live SSID and signal",
                   !std::strcmp(snapshot.connected_ssid, "roamed") && snapshot.rssi_dbm == -72);
            expect("routine broker retry does not replace overview footer",
                   net_snapshot().notice[0] == '\0');
            expect("broker retry leaves connected WiFi and portal intact",
                   WiFi.begin_calls == 1 && portal_active);
            worker_config->brand = 0x20;
            worker_config->topic_prefix = "changed";
            portal_committed = true;
            WiFi.status_value = WL_DISCONNECTED;
        } else if (tick == 6) {
            const auto snapshot = net_snapshot();
            expect("link loss immediately clears the last AP and signal",
                   !snapshot.wifi_connected && !snapshot.sta_ip[0] && !snapshot.connected_ssid[0] &&
                       snapshot.rssi_dbm == 0);
            expect("configuration commit revokes previously popped command generation",
                   !net_command_current(delivered_generation));
            AppConfig committed;
            NetworkSnapshot committed_snapshot;
            expect("committed config snapshot returns to main",
                   net_take_config(committed, committed_snapshot) && committed.brand == 0x20 &&
                       committed.topic_prefix == "changed");
            expect("config snapshot is consumed once",
                   !net_take_config(committed, committed_snapshot));
            expect("worker updates broker topics after config commit", mqtt.server == "broker");
            net_set_local_control(true);
            net_request_portal(false);
            std::memcpy(test_associated_ap.ssid, "rejoined", sizeof("rejoined"));
            test_associated_ap.rssi = -40;
            WiFi.status_value = WL_CONNECTED;
        } else if (tick == 7) {
            const auto snapshot = net_snapshot();
            expect("reassociation refreshes AP details immediately",
                   !std::strcmp(snapshot.connected_ssid, "rejoined") && snapshot.rssi_dbm == -40);
            test_ap_read_ok = false;
            test_now += 60000;
            mqtt.connect_ok = true;
            ++worker_config->mqtt_port;
            portal_committed = true;
            expect("runtime portal closes without restart", !portal_active);
        } else if (tick == 8) {
            const auto snapshot = net_snapshot();
            expect("unavailable driver details stay unknown even on a linked station",
                   snapshot.wifi_connected && !snapshot.connected_ssid[0] &&
                       snapshot.rssi_dbm == 0);
            expect("a new broker port starts with no connection failure",
                   snapshot.mqtt_connected && snapshot.mqtt_last_error == 0);
            mqtt.connect_ok = false;
            mqtt.connect_error = 4;
            net_request_reconnect();
        } else if (tick == 9) {
            expect("failure belongs to the newly configured endpoint",
                   net_snapshot().mqtt_last_error == 4);
            worker_config->mqtt_user = "other-account";
            portal_committed = true;
            mqtt.connect_ok = true;
        } else if (tick == 10) {
            expect("new broker credentials do not inherit an old login failure",
                   net_connected() && net_snapshot().mqtt_last_error == 0);
            mqtt.connect_ok = false;
            mqtt.connect_error = 5;
            net_request_reconnect();
        } else if (tick == 11) {
            expect("first broker reported authorization refusal",
                   net_snapshot().mqtt_last_error == 5);
            worker_config->mqtt_host = "replacement";
            portal_committed = true;
            mqtt.short_connack = true;
        } else if (tick == 12) {
            expect("short CONNACK cannot attribute old authorization refusal to new broker",
                   !net_connected() && net_snapshot().mqtt_last_error == -2);
            mqtt.short_connack = false;
            mqtt.connect_ok = true;
            mqtt.on_connect = []() { WiFi.status_value = WL_DISCONNECTED; };
            net_request_reconnect();
        } else if (tick == 13) {
            mqtt.on_connect = nullptr;
            const auto snapshot = net_snapshot();
            expect("WiFi dropping during dial clears both links, address, SSID and RSSI",
                   !snapshot.wifi_connected && !snapshot.mqtt_connected && !snapshot.sta_ip[0] &&
                       !snapshot.connected_ssid[0] && snapshot.rssi_dbm == 0);
            reset_success = false;
            net_request_factory_reset();
        } else if (tick == 14) {
            expect("factory-reset failure remains visible in public snapshot",
                   std::strstr(net_snapshot().notice, "reset failed"));
            throw StopWorker{};
        }
    };
    try {
        test_worker(test_worker_arg);
    } catch (const StopWorker&) {
    }
    expect("worker scenario executed fully", tick == 14);
    std::printf("network_worker: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
