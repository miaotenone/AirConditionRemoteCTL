#pragma once
#include "Arduino.h"
#include <vector>
constexpr int WL_CONNECTED = 3, WL_DISCONNECTED = 6;
constexpr int WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3;
constexpr int WIFI_SCAN_RUNNING = -1, WIFI_SCAN_FAILED = -2;
constexpr int WIFI_AUTH_OPEN = 0;
using wifi_mode_t = int;
constexpr int WIFI_REASON_NO_AP_FOUND = 201, WIFI_REASON_AUTH_FAIL = 202;
constexpr int WIFI_REASON_AUTH_EXPIRE = 2, WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT = 15;
constexpr int WIFI_REASON_HANDSHAKE_TIMEOUT = 204;
enum arduino_event_id_t {
    ARDUINO_EVENT_WIFI_STA_STOP,
    ARDUINO_EVENT_WIFI_STA_CONNECTED,
    ARDUINO_EVENT_WIFI_STA_DISCONNECTED,
    ARDUINO_EVENT_WIFI_STA_GOT_IP
};
struct arduino_event_info_t {
    struct {
        uint8_t ssid[32] = {}, ssid_len = 0;
    } wifi_sta_connected;
    struct {
        uint8_t reason = 0;
    } wifi_sta_disconnected;
};
struct IPAddress {
    uint8_t operator[](int i) const {
        constexpr uint8_t octets[] = {192, 0, 2, 7};
        return octets[i];
    }
    String toString() const {
        return "192.0.2.7";
    }
};
struct WiFiStub {
    struct ScanNetwork {
        const char* ssid;
        int rssi;
        int security;
    };
    std::vector<ScanNetwork> scan_networks;
    int scan_start_result = 0, scan_result = 0;
    bool last_scan_async = false;
    bool connecting = false, auto_reconnect = true;
    unsigned scan_deletes = 0, scan_stops = 0;
    int status_value = WL_DISCONNECTED, mode_value = WIFI_STA;
    unsigned begin_calls = 0, disconnect_calls = 0, scan_calls = 0;
    String last_ssid, last_pass;
    bool disconnect_clears_status = true, automatic_stop_event = true;
    std::vector<std::function<void(arduino_event_id_t, arduino_event_info_t)>> event_handlers;
    void onEvent(void (*handler)(arduino_event_id_t, arduino_event_info_t)) {
        event_handlers.push_back(handler);
    }
    void emit(arduino_event_id_t event, const char* ssid = "", uint8_t reason = 0) {
        arduino_event_info_t info;
        info.wifi_sta_disconnected.reason = reason;
        info.wifi_sta_connected.ssid_len = uint8_t(std::strlen(ssid));
        std::memcpy(info.wifi_sta_connected.ssid, ssid, std::strlen(ssid));
        if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) status_value = WL_CONNECTED;
        if (event == ARDUINO_EVENT_WIFI_STA_STOP || event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
            status_value = WL_DISCONNECTED;
        if (event == ARDUINO_EVENT_WIFI_STA_STOP || event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
            connecting = false;
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            connecting = auto_reconnect && reason == WIFI_REASON_NO_AP_FOUND;
            if (connecting) ++begin_calls; // pinned core's reconnectable-disconnect path
        }
        for (auto& handler : event_handlers)
            handler(event, info);
    }
    int status() const {
        return status_value;
    }
    bool mode(int value) {
        bool stop = (mode_value & WIFI_STA) && !(value & WIFI_STA);
        mode_value = value;
        if (!(value & WIFI_STA)) connecting = false;
        if (stop && automatic_stop_event) emit(ARDUINO_EVENT_WIFI_STA_STOP);
        return true;
    }
    int getMode() const {
        return mode_value;
    }
    void persistent(bool) {}
    void setAutoReconnect(bool value) {
        auto_reconnect = value;
    }
    bool getAutoReconnect() const {
        return auto_reconnect;
    }
    bool setHostname(const char*) {
        return true;
    }
    void begin(const char* ssid, const char* pass) {
        ++begin_calls;
        connecting = true;
        last_ssid = ssid;
        last_pass = pass;
    }
    bool disconnect(bool = false, bool = false) {
        ++disconnect_calls;
        connecting = false;
        if (disconnect_clears_status) status_value = WL_DISCONNECTED;
        return true;
    }
    IPAddress localIP() const {
        return {};
    }
    unsigned softAPgetStationNum() const {
        return 0;
    }
    int scanNetworks(bool async = false) {
        ++scan_calls;
        last_scan_async = async;
        if (connecting) return WIFI_SCAN_FAILED; // IDF ESP_ERR_WIFI_STATE while associating
        scan_result = scan_start_result;
        return scan_start_result;
    }
    int scanComplete() const {
        return scan_result;
    }
    void scanDelete() {
        ++scan_deletes;
    }
    int RSSI(int i) const {
        return scan_networks.at(i).rssi;
    }
    String SSID(int i) const {
        return scan_networks.at(i).ssid;
    }
    int encryptionType(int i) const {
        return scan_networks.at(i).security;
    }
};
inline WiFiStub WiFi;
struct WiFiClient {
    bool stopped = false;
    std::function<void()> on_stop;
    void stop() {
        stopped = true;
        if (on_stop) on_stop();
    }
};
