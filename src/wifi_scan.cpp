#include "wifi_scan.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <string.h>

namespace {
constexpr unsigned LIMIT = 20;
WifiScanNetwork s_networks[LIMIT];
unsigned s_count = 0;
WifiScanState s_state = WifiScanState::idle;
uint32_t s_started = 0;
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
bool s_waitingForStop = false, s_stopSeen = false;
bool s_holdsReconnect = false, s_previousReconnect = false;

void scan_event(arduino_event_id_t event, arduino_event_info_t) {
    portENTER_CRITICAL(&s_lock);
    if (event == ARDUINO_EVENT_WIFI_STA_STOP && s_waitingForStop) s_stopSeen = true;
    portEXIT_CRITICAL(&s_lock);
}

void release_radio() {
    portENTER_CRITICAL(&s_lock);
    s_waitingForStop = s_stopSeen = false;
    portEXIT_CRITICAL(&s_lock);
    if (s_holdsReconnect) WiFi.setAutoReconnect(s_previousReconnect);
    s_holdsReconnect = false;
}

void finish(int count) {
    // The core may report its scan timeout without stopping the underlying
    // driver scan. Release that operation before exposing a retryable error.
    if (count < 0) esp_wifi_scan_stop();
    s_count = 0;
    for (int i = 0; i < count; ++i) {
        const String ssid = WiFi.SSID(i);
        if (!ssid.length() || ssid.length() > 32) continue;
        const int32_t rssi = WiFi.RSSI(i);
        unsigned slot = 0;
        for (; slot < s_count; ++slot)
            if (strcmp(s_networks[slot].ssid, ssid.c_str()) == 0) break;
        if (slot < s_count && rssi <= s_networks[slot].rssi) continue;
        if (slot == s_count) {
            if (s_count == LIMIT) {
                if (rssi <= s_networks[LIMIT - 1].rssi) continue;
                slot = LIMIT - 1;
            } else {
                ++s_count;
            }
        }
        auto& item = s_networks[slot];
        strcpy(item.ssid, ssid.c_str());
        item.rssi = rssi;
        item.secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
        while (slot && s_networks[slot].rssi > s_networks[slot - 1].rssi) {
            const auto previous = s_networks[slot - 1];
            s_networks[slot - 1] = s_networks[slot];
            s_networks[slot--] = previous;
        }
    }
    WiFi.scanDelete();
    s_state = count < 0 ? WifiScanState::error : WifiScanState::ready;
    release_radio();
}

void start_driver_scan() {
    WiFi.mode(static_cast<wifi_mode_t>(WiFi.getMode() | WIFI_STA));
    const int count = WiFi.scanNetworks(true);
    if (count != WIFI_SCAN_RUNNING) finish(count);
}
} // namespace

WifiScanState wifi_scan_request(bool refresh) {
    if (wifi_scan_active() || (!refresh && s_state != WifiScanState::idle)) return s_state;
    static bool registered = false;
    if (!registered) {
        WiFi.onEvent(scan_event);
        registered = true;
    }
    s_count = 0;
    s_started = millis();
    s_state = WifiScanState::scanning;
    s_previousReconnect = WiFi.getAutoReconnect();
    s_holdsReconnect = true;
    WiFi.setAutoReconnect(false);
    if (WiFi.status() != WL_CONNECTED && (WiFi.getMode() & WIFI_STA)) {
        // An earlier automatic association also owns the radio. Drain its
        // queued events (including the core's first-failure retry) before
        // enabling STA again for scanning; keep the setup AP running.
        portENTER_CRITICAL(&s_lock);
        s_waitingForStop = true;
        s_stopSeen = false;
        portEXIT_CRITICAL(&s_lock);
        if (!WiFi.mode(static_cast<wifi_mode_t>(WiFi.getMode() & WIFI_AP))) {
            finish(WIFI_SCAN_FAILED);
            return s_state;
        }
    } else {
        start_driver_scan();
        return s_state;
    }
    return wifi_scan_poll();
}

WifiScanState wifi_scan_poll() {
    if (wifi_scan_active()) {
        portENTER_CRITICAL(&s_lock);
        const bool waiting = s_waitingForStop;
        const bool ready = s_stopSeen;
        if (ready) s_waitingForStop = s_stopSeen = false;
        portEXIT_CRITICAL(&s_lock);
        if (waiting && ready) {
            start_driver_scan();
            return s_state;
        }
        const int count = waiting ? WIFI_SCAN_RUNNING : WiFi.scanComplete();
        if (count != WIFI_SCAN_RUNNING) {
            finish(count);
        } else if (uint32_t(millis() - s_started) >= 15000) {
            wifi_scan_cancel();
            s_state = WifiScanState::error;
        }
    }
    return s_state;
}

bool wifi_scan_active() {
    return s_state == WifiScanState::scanning;
}

void wifi_scan_cancel() {
    if (wifi_scan_active()) esp_wifi_scan_stop();
    WiFi.scanDelete();
    s_count = 0;
    s_state = WifiScanState::idle;
    release_radio();
}

unsigned wifi_scan_count() {
    return s_count;
}

const WifiScanNetwork& wifi_scan_network(unsigned index) {
    static const WifiScanNetwork empty;
    return index < s_count ? s_networks[index] : empty;
}
