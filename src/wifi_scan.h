#pragma once
#include <stdint.h>

// Worker-only radio scan shared by the portal and serial console. Never start
// one during candidate association; cancel before changing station mode.
enum class WifiScanState { idle, scanning, ready, error };
struct WifiScanNetwork {
    char ssid[33] = {};
    int32_t rssi = 0;
    bool secure = false;
};
WifiScanState wifi_scan_request(bool refresh = false);
WifiScanState wifi_scan_poll();
bool wifi_scan_active();
void wifi_scan_cancel();
unsigned wifi_scan_count();
const WifiScanNetwork& wifi_scan_network(unsigned index);
