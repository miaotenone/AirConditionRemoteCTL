#include "web_config.h"
#include "serial_console.h"
#include "net_mqtt.h"
#include <PubSubClient.h>
#include <freertos/task.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int failures = 0;
static void expect(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
static uint32_t command_generation = 0;
static unsigned accepted_commands = 0;
static bool take_config_commit() {
    AppConfig cfg;
    NetworkSnapshot snapshot;
    return net_take_config(cfg, snapshot);
}
static void receive_command(const char*, size_t, uint32_t generation) {
    command_generation = generation;
    if (net_command_current(generation)) ++accepted_commands;
}

static void commit_handoff_tests(AppConfig& cfg) {
    auto& mqtt = *PubSubClient::instance;
    auto event_count = [&](unsigned previous_temp) {
        unsigned count = 0;
        for (const auto& msg : mqtt.published) {
            if (msg.topic != "ac/event") continue;
            StaticJsonDocument<512> doc;
            if (!deserializeJson(doc, msg.payload) && doc["type"] == "failsafe_off" &&
                doc["prev"]["temp"].as<unsigned>() == previous_temp)
                ++count;
        }
        return count;
    };
    char cmd[] = "ac/cmd";
    byte payload[] = "{\"power\":1}";
    auto send_command = [&]() { mqtt.callback(cmd, payload, sizeof(payload) - 1); };
    unsigned tick = 0, disconnect_checks = 0;
    AcState previous;
    NetworkSnapshot snapshot;
    WiFi.status_value = WL_CONNECTED;
    net_set_command_handler(receive_command);
    net_begin(cfg);
    net_request_portal(true);
    test_worker_tick = [&]() {
        auto& server = *WiFiManager::instance->server;
        ++tick;
        if (tick == 1) {
            expect("queue failsafe report before OLED edit",
                   !net_publish_event(cfg, "failsafe_off", previous));
        } else if (tick == 2) {
            expect("broker has report while main has yet to take its acknowledgment",
                   event_count(24) == 1);
            expect("OLED edit admitted", net_request_brand(0x10, 0x20));
        } else if (tick == 3) {
            bool saved = false;
            expect("OLED brand committed", net_take_brand_result(saved) && saved &&
                                               net_take_config(cfg, snapshot) && cfg.brand == 0x20);
            expect("OLED edit preserves the unconsumed send acknowledgment",
                   net_publish_event(cfg, "failsafe_off", previous));
        } else if (tick == 4) {
            expect("OLED edit does not publish the acknowledged report twice",
                   event_count(24) == 1);
            previous.temp = 23;
            expect("queue a second report before HTTP save",
                   !net_publish_event(cfg, "failsafe_off", previous));
            send_command();
            net_loop();
            expect("command executable under previous brand",
                   accepted_commands == 1 && net_command_current(command_generation));
            send_command(); // still queued when /save completes
            server.request("/save", {{"brand", "00"}});
            expect(
                "successful HTTP response already exposes saved brand and revokes popped command",
                server.response_code == 200 && net_take_config(cfg, snapshot) && cfg.brand == 0 &&
                    !net_command_current(command_generation));
            mqtt.allow_publish = [&](const Published& msg) {
                if (msg.topic == "ac/status" && msg.payload == "{\"online\":false}") {
                    ++disconnect_checks;
                    net_loop(); // main can run while the worker publishes offline on the old socket
                    send_command();
                    net_loop();
                    expect("old queued and in-flight commands cannot execute during teardown",
                           accepted_commands == 1);
                }
                return true;
            };
        } else if (tick == 5) {
            mqtt.allow_publish = nullptr;
            expect("old socket teardown exercised", disconnect_checks == 1);
            expect("report queued before HTTP brand change publishes on new session",
                   event_count(23) == 1);
            server.request("/save", {{"brand", "30"}});
        } else if (tick == 6) {
            expect("second HTTP brand change also preserves the unconsumed acknowledgment",
                   net_publish_event(cfg, "failsafe_off", previous));
            expect("each original report produces exactly one broker publication",
                   event_count(24) == 1 && event_count(23) == 1);
            net_take_config(cfg, snapshot);
            send_command();
            net_loop();
            expect("new socket accepts new commands", net_command_current(command_generation));
            net_publish_event(cfg, "failsafe_off", previous);
            Serial.input = "set prefix other\n";
            expect("serial save also fences commands before returning success",
                   serial_console_poll(cfg) && net_take_config(cfg, snapshot) &&
                       cfg.topic_prefix == "other" && !net_command_current(command_generation));
        } else {
            bool old_report = false;
            for (const auto& message : mqtt.published)
                if (message.topic == "other/event") old_report = true;
            expect("changing the service endpoint retires pending old-service events", !old_report);
            throw StopWorker{};
        }
    };
    try {
        test_worker(test_worker_arg);
    } catch (const StopWorker&) {
    }
}

static StaticJsonDocument<8192> api(FakeWebServer& server, const char* path,
                                    std::map<std::string, std::string> values = {}) {
    server.request(path, values);
    StaticJsonDocument<8192> doc;
    auto error = deserializeJson(doc, server.response);
    expect("API returns complete JSON", server.response_code == 200 && !error);
    return doc;
}

static void portal_mqtt_tests(AppConfig& cfg) {
    auto& mqtt = *PubSubClient::instance;
    const std::string first = std::string(63, 'a');
    const std::string brokers = first + ":65535," + std::string(63, 'b') + ":11883," +
                                std::string(63, 'c') + ":21883," + std::string(63, 'd') + ":31883";
    WiFi.status_value = WL_CONNECTED;
    net_begin(cfg);
    net_request_portal(true);
    unsigned tick = 0;
    test_worker_tick = [&]() {
        auto& server = *WiFiManager::instance->server;
        expect("MQTT edits keep the setup AP and existing WiFi association",
               web_config_persistent() && WiFi.getMode() == WIFI_AP_STA &&
                   WiFi.status() == WL_CONNECTED && !WiFi.begin_calls && !WiFi.disconnect_calls);
        ++tick;
        if (tick == 1) {
            expect("existing broker is online when the portal opens", net_connected());
            server.request("/save", {{"mqtt_host", brokers}, {"request_id", "replace"}});
            AppConfig saved;
            expect("four full-length addresses and ports survive a storage reload with credentials",
                   server.response_code == 200 && config_store_load(saved) &&
                       saved.mqtt_host == brokers.c_str() && saved.wifi_ssid == "known-good" &&
                       saved.wifi_pass == "private-wifi-password" &&
                       saved.mqtt_pass == "private-mqtt-password");
            auto fields = api(server, "/api/config");
            expect("reopening the form returns the complete broker list and other fields",
                   fields["mqtt_host"] == brokers.c_str() && fields["brand_groups"].size() == 12 &&
                       fields["device_name"] == "ac-gateway");
            mqtt.connect_ok = false;
            mqtt.on_connect = []() { test_now += 15000; }; // ESP32 DNS timeout
        } else if (tick == 2) {
            mqtt.on_connect = nullptr;
            auto status = api(server, "/api/status");
            expect("saved is distinct from connected when the new primary is down",
                   status["request_id"] == "replace" && status["result"] == "saved" &&
                       status["mqtt_connected"].is<bool>() &&
                       !status["mqtt_connected"].as<bool>() &&
                       status["mqtt_endpoint"] == first.c_str() && status["mqtt_port"] == 65535 &&
                       mqtt.server == first && mqtt.port == 65535);
        } else if (tick == 3) {
            expect("a slow DNS failure leaves time to serve hotspot requests before redial",
                   mqtt.connect_calls == 2);
            server.request("/save", {{"mqtt_host", "a,b:0"}});
            AppConfig saved;
            expect("bad backup port leaves the last valid list intact",
                   server.response_code == 400 && config_store_load(saved) &&
                       saved.mqtt_host == brokers.c_str());
            test_now += 5000;
        } else if (tick == 4) {
            auto status = api(server, "/api/status");
            expect("next retry selects the backup and reports its specific port",
                   mqtt.connect_calls == 3 &&
                       status["mqtt_endpoint"] == std::string(63, 'b').c_str() &&
                       status["mqtt_port"] == 11883);
            server.request("/save", {{"mqtt_host", "192.168.1.27:1884,reserve"}});
            expect("another MQTT-only save is accepted during retries",
                   server.response_code == 200);
            mqtt.connect_ok = true;
        } else {
            auto status = api(server, "/api/status");
            expect("a corrected address goes live without closing the portal or restarting",
                   status["mqtt_connected"].as<bool>() &&
                       status["mqtt_endpoint"] == "192.168.1.27" && status["mqtt_port"] == 1884 &&
                       mqtt.server == "192.168.1.27" && mqtt.port == 1884 && net_connected());
            Serial.input = "set host " + brokers + "\n";
            while (Serial.available())
                serial_console_poll(cfg);
            AppConfig saved;
            expect("serial provisioning accepts the same maximum list as the hotspot",
                   config_store_load(saved) && saved.mqtt_host == brokers.c_str());
            throw StopWorker{};
        }
    };
    try {
        test_worker(test_worker_arg);
    } catch (const StopWorker&) {
    }
}

static void portal_scan_tests(FakeWebServer& server, AppConfig& cfg) {
    const unsigned scans = WiFi.scan_calls;
    WiFi.scan_start_result = WIFI_SCAN_RUNNING;
    auto doc = api(server, "/api/scan");
    expect("scan starts asynchronously without waiting in HTTP handler",
           doc["state"] == "scanning" && WiFi.scan_calls == scans + 1 && WiFi.last_scan_async);
    api(server, "/api/scan");
    api(server, "/api/scan", {{"refresh", "1"}});
    expect("polls and refresh during an active scan never start a second driver scan",
           WiFi.scan_calls == scans + 1);
    WiFi.scan_networks = {{"duplicate", -90, 0},
                          {"", -20, 0},
                          {"<script>\"&中文", -25, 3},
                          {"duplicate", -40, 3},
                          {"guest", -65, 0}};
    WiFi.scan_result = 5;
    web_config_loop();
    doc = api(server, "/api/scan");
    expect("scan deduplicates strongest non-hidden networks in RSSI order",
           doc["state"] == "ready" && doc["networks"].size() == 3 &&
               doc["networks"][0]["ssid"] == "<script>\"&中文" &&
               doc["networks"][1]["ssid"] == "duplicate" &&
               doc["networks"][1]["rssi"].as<int>() == -40 &&
               doc["networks"][1]["secure"].as<bool>() && !doc["networks"][2]["secure"].as<bool>());
    expect("completed results are cached without restarting scans", WiFi.scan_calls == scans + 1);
    Serial.input = "scan\n";
    serial_console_poll(cfg);
    doc = api(server, "/api/scan", {{"refresh", "1"}});
    expect("serial and portal share an in-flight scan rather than competing",
           doc["state"] == "scanning" && WiFi.scan_calls == scans + 2);
    server.request("/save", {{"mqtt_port", "1883"}});
    expect("MQTT-only save cannot release an active scan's reconnect ownership",
           !WiFi.getAutoReconnect() && WiFi.scan_calls == scans + 2);
    const auto stops = WiFi.scan_stops;
    server.request("/save", {{"wifi_ssid", "probe-after-scan"}, {"wifi_pass", "probe-password"}});
    const auto mode = WiFi.getMode();
    doc = api(server, "/api/scan", {{"refresh", "1"}});
    Serial.input = "scan\n";
    serial_console_poll(cfg);
    expect("candidate stops active scan and both scan entry points stay out of the radio",
           WiFi.scan_stops == stops + 1 && doc["state"] == "busy" && WiFi.scan_calls == scans + 2 &&
               WiFi.getMode() == mode);
    test_now += 20000;
    web_config_loop();
    WiFi.scan_start_result = WIFI_SCAN_FAILED;
    doc = api(server, "/api/scan", {{"refresh", "1"}});
    expect("driver scan failure is explicit and retryable", doc["state"] == "error");
    WiFi.scan_start_result = WIFI_SCAN_RUNNING;
    doc = api(server, "/api/scan", {{"refresh", "1"}});
    expect("refresh recovers from driver scan failure", doc["state"] == "scanning");
    const auto failed_stops = WiFi.scan_stops;
    WiFi.scan_result = WIFI_SCAN_FAILED; // core timeout need not stop the driver
    web_config_loop();
    doc = api(server, "/api/scan");
    expect("failed completion stops the radio so the next scan can retry cleanly",
           doc["state"] == "error" && WiFi.scan_stops == failed_stops + 1);
    api(server, "/api/scan", {{"refresh", "1"}});
    test_now += 15001;
    web_config_loop();
    doc = api(server, "/api/scan");
    expect("stalled scans terminate with an error instead of infinite polling",
           doc["state"] == "error");
    WiFi.scan_start_result = WIFI_SCAN_RUNNING;
    api(server, "/api/scan", {{"refresh", "1"}});
    WiFi.scan_networks.clear();
    std::vector<std::string> names;
    names.reserve(30);
    for (int i = 0; i < 30; ++i)
        names.push_back("network-" + std::to_string(i));
    for (int i = 0; i < 30; ++i)
        WiFi.scan_networks.push_back({names[i].c_str(), -90 + i, 3});
    WiFi.scan_result = 30;
    web_config_loop();
    doc = api(server, "/api/scan");
    expect("scan bounds output to the twenty strongest networks",
           doc["networks"].size() == 20 && doc["networks"][0]["ssid"] == "network-29" &&
               doc["networks"][19]["ssid"] == "network-10");
    WiFi.scan_networks.clear();
    WiFi.scan_start_result = WiFi.scan_result = 0;
}

int main(int argc, char** argv) {
    AppConfig cfg;
    cfg.wifi_ssid = "known-good";
    cfg.wifi_pass = "private-wifi-password";
    cfg.mqtt_host = "old-broker";
    cfg.mqtt_pass = "private-mqtt-password";
    if (argc > 1 && std::strcmp(argv[1], "--mqtt-edit") == 0) {
        portal_mqtt_tests(cfg);
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--commit-handoff") == 0) {
        commit_handoff_tests(cfg);
        return failures ? 1 : 0;
    }
    config_store_save(cfg);
    web_config_begin(cfg);
    if (argc > 1) {
        const bool boot = std::strcmp(argv[1], "--boot-recovery") == 0;
        test_now = boot ? 1800 : 5000;
        Serial.input = "rrrrrrrrrrrrrrrrrrrr"; // existing wifi_reset.py sends no newline
        bool restarted = false;
        try {
            serial_console_poll(cfg);
        } catch (const std::runtime_error&) {
            restarted = true;
        }
        expect(boot ? "raw boot r stream clears configuration and restarts"
                    : "raw r after boot window never resets without a line command",
               boot ? restarted && !Preferences::values.count("cfg")
                    : !restarted && Preferences::values.count("cfg"));
        return failures ? 1 : 0;
    }
    web_config_open();
    expect("runtime open raises AP", web_config_active());
    auto& server = *WiFiManager::instance->server;
    server.request("/");
    expect("portal form never reflects saved passwords",
           server.response.find("private-wifi-password") == std::string::npos &&
               server.response.find("private-mqtt-password") == std::string::npos);
    expect("portal serves the embedded Chinese page directly from flash",
           server.flash_responses == 1 &&
               server.response.find("lang=\"zh-CN\"") != std::string::npos);
    auto status = api(server, "/api/config");
    expect("config gives non-secret form hints and never saved passwords",
           status["wifi_ssid"] == "known-good" && status["wifi_password_saved"].as<bool>() &&
               status["mqtt_password_saved"].as<bool>() && status["mqtt_host"] == "old-broker" &&
               status["mqtt_port"].as<int>() == 1883 && status["brand"].as<const char*>() &&
               strlen(status["brand"].as<const char*>()) == 2 && !status.containsKey("wifi_pass") &&
               !status.containsKey("mqtt_pass") &&
               server.response.find("private-") == std::string::npos);
    const auto groups = status["brand_groups"].as<JsonArrayConst>();
    expect("config lists all brand groups with inclusive code ranges for the portal",
           groups.size() == 12 && groups[0]["name"] == "格力" && groups[0]["first"].is<int>() &&
               groups[0]["first"] == 0 && groups[0]["last"] == 3 && groups[1]["name"] == "美的" &&
               groups[1]["first"] == 0x10 && groups[1]["last"] == 0x12 &&
               groups[11]["name"] == "三菱" && groups[11]["first"] == 0xb0 &&
               groups[11]["last"] == 0xb0);
    status = api(server, "/api/status");
    expect("manual AP status distinguishes indefinite lifetime and idle result",
           status["portal_persistent"].as<bool>() && status["seconds"].as<unsigned>() == 0 &&
               status["result"] == "idle" && !status["wifi_pending"].as<bool>());
    server.request("/save", {{"mqtt_port", "65536"}, {"mqtt_host", "typo-broker"}});
    expect("invalid form receives explicit HTTP error", server.response_code == 400);
    expect("invalid form cannot partially commit",
           cfg.mqtt_host == "old-broker" && !take_config_commit());
    server.request("/save", {{"mqtt_host", std::string("broker\0hidden", 13)}});
    expect("embedded NUL cannot be silently truncated into a valid host",
           server.response_code == 400 && cfg.mqtt_host == "old-broker");
    for (const char* code : {"00", "12", "FF"}) {
        server.request("/save", {{"brand", code}});
        AppConfig persisted;
        expect("brand-only POST persists through the config store and preserves other settings",
               server.response_code == 200 && config_store_load(persisted) &&
                   persisted.brand == std::strtoul(code, nullptr, 16) &&
                   persisted.wifi_ssid == "known-good" &&
                   persisted.wifi_pass == "private-wifi-password" &&
                   persisted.mqtt_host == "old-broker" &&
                   persisted.mqtt_pass == "private-mqtt-password");
        status = api(server, "/api/config");
        expect("brand GET returns the saved two-digit code", status["brand"] == code);
    }
    expect("OLED changes the brand after the page reads its config",
           config_commit_brand(cfg, 0xff, 0xb0));
    server.request("/save", {{"device_name", "living-room"}});
    AppConfig renamed;
    expect("portal rename preserves the newer OLED brand in storage",
           server.response_code == 200 && config_store_load(renamed) && renamed.brand == 0xb0 &&
               renamed.device_name == "living-room");
    status = api(server, "/api/config");
    expect("refreshed portal reads the newer OLED brand", status["brand"] == "B0");
    server.request("/save", {{"mqtt_host", "new-broker"},
                             {"mqtt_pass", ""},
                             {"brand", "20"},
                             {"request_id", "mqtt-1"}});
    expect("MQTT-only form commits independently",
           server.response_code == 200 && cfg.mqtt_host == "new-broker" && cfg.brand == 0x20);
    expect("omitted WiFi and blank passwords survive portal save",
           cfg.wifi_ssid == "known-good" && cfg.wifi_pass == "private-wifi-password" &&
               cfg.mqtt_pass == "private-mqtt-password");
    expect("commit indication is one-shot", take_config_commit() && !take_config_commit());
    status = api(server, "/api/status");
    expect("MQTT-only settings report saved without claiming WiFi connected",
           status["result"] == "saved" && !status["wifi_connected"].as<bool>());
    expect("instant save status identifies its request even if POST response is lost",
           status["request_id"] == "mqtt-1");
    server.request("/save", {{"mqtt_host", "must-not-save"}, {"request_id", std::string(33, 'x')}});
    expect("overlong request identifiers cannot mutate configuration",
           server.response_code == 400 && cfg.mqtt_host == "new-broker");

    server.request("/save", {{"wifi_ssid", "replacement"}, {"wifi_pass", "replacement-password"}});
    web_config_loop(); // the worker advances the asynchronous STA-stop barrier
    expect("candidate WiFi is tried without overwriting old app credentials",
           web_config_wifi_pending() && cfg.wifi_ssid == "known-good" &&
               WiFi.last_ssid == "replacement");
    expect("candidate station retains the setup AP", WiFi.getMode() == WIFI_AP_STA);
    status = api(server, "/api/status");
    expect("HTTP acceptance reports testing rather than an unverified success",
           status["result"] == "testing" && status["wifi_pending"].as<bool>());
    const auto candidate_dials = WiFi.begin_calls;
    server.request("/save", {{"mqtt_port", "1883"}});
    expect("MQTT provisioning does not restart an in-flight WiFi test",
           WiFi.begin_calls == candidate_dials);
    Serial.input = "restart\n";
    bool restarted = false;
    try {
        serial_console_poll(cfg);
    } catch (const std::runtime_error&) {
        restarted = true;
    }
    expect("provisioning restart cannot discard untested candidate WiFi",
           !restarted && web_config_wifi_pending() &&
               Serial.output.find("test in progress") != std::string::npos);
    test_now += 20000;
    web_config_loop();
    AppConfig loaded;
    expect("failed WiFi keeps old NVS credentials",
           config_store_load(loaded) && loaded.wifi_ssid == "known-good" &&
               loaded.wifi_pass == "private-wifi-password");
    expect("failed candidate resumes old association without closing AP",
           !web_config_wifi_pending() && WiFi.last_ssid == "known-good" && web_config_active());
    status = api(server, "/api/status");
    expect("failed candidate reports its terminal reason while manual AP stays open",
           status["result"] == "failed" && status["portal_persistent"].as<bool>() &&
               status["message"] == "WiFi failed; old config kept");

    WiFi.status_value = WL_CONNECTED; // old association remains visible asynchronously
    WiFi.disconnect_clears_status = false;
    WiFi.automatic_stop_event = false;
    server.request("/save", {{"wifi_ssid", "replacement"},
                             {"wifi_pass", "replacement-password"},
                             {"request_id", "candidate-2"}});
    WiFi.last_ssid = "replacement"; // driver config is not proof of a fresh association
    WiFi.last_pass = "replacement-password";
    web_config_loop();
    expect("stale connected flag cannot promote untested replacement credentials",
           cfg.wifi_ssid == "known-good" && web_config_wifi_pending());
    status = api(server, "/api/status");
    expect("candidate test identifies the accepted request while pending",
           status["request_id"] == "candidate-2");
    expect("worker saves a brand while WiFi credentials await verification",
           config_commit_brand(cfg, 0x20, 0x30) && config_store_load(loaded) &&
               loaded.brand == 0x30 && loaded.wifi_ssid == "known-good");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_CONNECTED, "replacement");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    web_config_loop();
    expect("pre-barrier connection events cannot validate a new attempt",
           cfg.wifi_ssid == "known-good");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_STOP);
    web_config_loop();
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    web_config_loop();
    expect("GOT_IP without a fresh association is insufficient", cfg.wifi_ssid == "known-good");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_CONNECTED, "wrong-network");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    web_config_loop();
    expect("association to another SSID cannot validate the candidate",
           cfg.wifi_ssid == "known-good");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_CONNECTED, "replacement");
    web_config_loop();
    expect("fresh association still waits for GOT_IP", cfg.wifi_ssid == "known-good");
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    web_config_loop();
    expect("tested WiFi commits and reports snapshot",
           cfg.wifi_ssid == "replacement" && cfg.wifi_pass == "replacement-password" &&
               take_config_commit());
    expect("promoting WiFi credentials keeps the brand saved during the probe",
           config_store_load(loaded) && loaded.wifi_ssid == "replacement" && loaded.brand == 0x30 &&
               cfg.brand == 0x30);
    status = api(server, "/api/status");
    expect("status reports saved only after fresh association and persistence",
           status["result"] == "saved" && status["wifi_connected"].as<bool>() &&
               !status["wifi_pending"].as<bool>());
    expect("candidate terminal status keeps the accepted request identity",
           status["request_id"] == "candidate-2");
    WiFi.disconnect_clears_status = WiFi.automatic_stop_event = true;
    Preferences::write_ok = false;
    server.request("/save", {{"mqtt_host", "must-not-save"}});
    expect("NVS errors are explicit HTTP errors",
           server.response_code == 500 && cfg.mqtt_host == "new-broker");
    status = api(server, "/api/status");
    expect("storage failure remains an error, never stale saved", status["result"] == "error");
    Preferences::write_ok = true;

    const struct {
        uint8_t reason;
        const char* message;
    } failures_by_reason[] = {
        {WIFI_REASON_AUTH_EXPIRE, "WiFi authentication timed out; old config kept"},
        {WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT, "WiFi handshake timed out; old config kept"},
        {WIFI_REASON_HANDSHAKE_TIMEOUT, "WiFi handshake timed out; old config kept"},
        {WIFI_REASON_AUTH_FAIL, "WiFi authentication failed; old config kept"},
        {WIFI_REASON_NO_AP_FOUND, "WiFi not found; old config kept"},
    };
    for (const auto& failure : failures_by_reason) {
        server.request("/save",
                       {{"wifi_ssid", "reason-test"}, {"wifi_pass", "candidate-password"}});
        web_config_loop();
        WiFi.emit(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, "", failure.reason);
        test_now += 20000;
        web_config_loop();
        status = api(server, "/api/status");
        expect(failure.message,
               status["result"] == "failed" && status["message"] == failure.message &&
                   !status["wifi_pending"].as<bool>() &&
                   server.response.find("candidate-password") == std::string::npos);
        expect("failed candidate preserves saved credentials",
               config_store_load(loaded) && loaded.wifi_ssid == "replacement" &&
                   loaded.wifi_pass == "replacement-password");
        expect("failed candidate resumes the previous WiFi connection attempt",
               WiFi.last_ssid == "replacement" && WiFi.last_pass == "replacement-password");
    }
    server.request("/save", {{"wifi_ssid", "dhcp-test"}, {"wifi_pass", "test-password"}});
    web_config_loop();
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, "", WIFI_REASON_AUTH_FAIL);
    WiFi.emit(ARDUINO_EVENT_WIFI_STA_CONNECTED, "dhcp-test");
    test_now += 20000;
    web_config_loop();
    status = api(server, "/api/status");
    expect("a fresh successful association clears earlier authentication failure hints",
           status["result"] == "failed" && status["message"] == "WiFi failed; old config kept");

    portal_scan_tests(server, cfg);

    server.request("/restart");
    expect("unconfirmed portal restart is forbidden", server.response_code == 403);
    server.request("/erase");
    expect("portal cannot bypass physical reset confirmation", server.response_code == 403);
    server.request("/exit");
    web_config_loop();
    expect("runtime close does not reboot or delete config",
           !web_config_active() && cfg.wifi_ssid == "replacement");
    web_config_open();
    test_now += 900001;
    web_config_loop();
    expect("manually opened AP ignores idle and hard timeout", web_config_active());
    expect("manual portal reports no countdown", web_config_persistent() && !web_config_seconds());
    web_config_close();
    web_config_open(false);
    auto& automatic = *WiFiManager::instance->server;
    automatic.request("/save", {{"mqtt_host", "primary,backup:1884"}});
    expect("the automatic hotspot accepts an MQTT list without a WiFi test or lifetime change",
           automatic.response_code == 200 && cfg.mqtt_host == "primary,backup:1884" &&
               web_config_active() && !web_config_persistent() && !web_config_wifi_pending());
    test_now += 180000;
    web_config_loop();
    expect("automatic AP still expires after idle timeout", !web_config_active());
    web_config_open(false);
    web_config_open();
    web_config_open(false);
    test_now += 900001;
    web_config_loop();
    expect("explicit open promotes automatic AP without later downgrade",
           web_config_active() && web_config_persistent());
    web_config_close();

    Serial.input = "set port 1883x\nset brand 1ff\nshow\nscan\n";
    for (int i = 0; i < 4; ++i)
        serial_console_poll(cfg);
    expect("serial invalid values never silently apply",
           cfg.mqtt_port == 1883 && cfg.brand == 0x30 &&
               Serial.output.find("port must") != std::string::npos &&
               Serial.output.find("Brand must") != std::string::npos);
    expect("serial show masks both stored passwords",
           Serial.output.find("private-wifi-password") == std::string::npos &&
               Serial.output.find("replacement-password") == std::string::npos &&
               Serial.output.find("private-mqtt-password") == std::string::npos);
    expect("serial scan uses async driver API", WiFi.last_scan_async);

    Preferences::values["st_power"] = "1";
    Preferences::values["ctl_local"] = "1";
    expect("factory reset clears config, shadow and mode",
           web_config_reset() && !Preferences::values.count("cfg") &&
               !Preferences::values.count("st_power") && !Preferences::values.count("ctl_local"));
    Preferences::values["cfg"] = "present";
    Preferences::remove_ok = false;
    expect("factory reset propagates NVS failure", !web_config_reset());
    std::printf("network_portal: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
