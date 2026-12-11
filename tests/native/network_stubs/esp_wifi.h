#pragma once
#include "WiFi.h"
constexpr int ESP_OK = 0, ESP_FAIL = -1, WIFI_IF_STA = 0;
struct wifi_config_t {
    struct {
        unsigned char ssid[32] = {}, password[64] = {};
    } sta;
};
inline bool test_driver_read_ok = true, test_driver_erase_ok = true;
struct wifi_ap_record_t {
    uint8_t ssid[33] = {};
    int8_t rssi = 0;
};
inline wifi_ap_record_t test_associated_ap;
inline bool test_ap_read_ok = true;
inline unsigned test_ap_reads = 0;
inline int esp_wifi_sta_get_ap_info(wifi_ap_record_t* out) {
    ++test_ap_reads;
    if (!test_ap_read_ok || WiFi.status() != WL_CONNECTED) return ESP_FAIL;
    *out = test_associated_ap;
    return ESP_OK;
}
inline int esp_wifi_scan_stop() {
    ++WiFi.scan_stops;
    WiFi.scan_result = WIFI_SCAN_FAILED;
    return ESP_OK;
}
inline int esp_wifi_get_config(int, wifi_config_t* out) {
    if (!test_driver_read_ok) return ESP_FAIL;
    std::memcpy(out->sta.ssid, WiFi.last_ssid.c_str(), WiFi.last_ssid.length());
    std::memcpy(out->sta.password, WiFi.last_pass.c_str(), WiFi.last_pass.length());
    return ESP_OK;
}
inline int esp_wifi_restore() {
    return test_driver_erase_ok ? ESP_OK : ESP_FAIL;
}
