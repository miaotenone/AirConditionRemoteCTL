#include "web_config.h"
#include "serial_console.h"
#include <WiFiManager.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <cstdio>
#include <cstring>

static int failures = 0;
static void expect(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}
void net_request_portal(bool) {}

static StaticJsonDocument<8192> api(FakeWebServer& server, const char* path,
                                    std::map<std::string, std::string> values = {}) {
    server.request(path, values);
    StaticJsonDocument<8192> doc;
    auto error = deserializeJson(doc, server.response);
    expect("API returns complete JSON", server.response_code == 200 && !error);
    return doc;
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
    status = api(server, "/api/status");
    expect("manual AP status distinguishes indefinite lifetime and idle result",
           status["portal_persistent"].as<bool>() && status["seconds"].as<unsigned>() == 0 &&
               status["result"] == "idle" && !status["wifi_pending"].as<bool>());
    server.request("/save", {{"mqtt_port", "65536"}, {"mqtt_host", "typo-broker"}});
    expect("invalid form receives explicit HTTP error", server.response_code == 400);
    expect("invalid form cannot partially commit",
           cfg.mqtt_host == "old-broker" && !web_config_take_commit());
    server.request("/save", {{"mqtt_host", std::string("broker\0hidden", 13)}});
    expect("embedded NUL cannot be silently truncated into a valid host",
           server.response_code == 400 && cfg.mqtt_host == "old-broker");
    server.request("/save", {{"mqtt_host", "new-broker"},
                             {"mqtt_pass", ""},
                             {"brand", "20"},
                             {"request_id", "mqtt-1"}});
    expect("MQTT-only form commits independently",
           server.response_code == 200 && cfg.mqtt_host == "new-broker" && cfg.brand == 0x20);
    expect("omitted WiFi and blank passwords survive portal save",
           cfg.wifi_ssid == "known-good" && cfg.wifi_pass == "private-wifi-password" &&
               cfg.mqtt_pass == "private-mqtt-password");
    expect("commit indication is one-shot", web_config_take_commit() && !web_config_take_commit());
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
               web_config_take_commit());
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
           cfg.mqtt_port == 1883 && cfg.brand == 0x20 &&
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
