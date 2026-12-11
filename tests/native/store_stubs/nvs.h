#pragma once
#include "Preferences.h"
using nvs_handle_t = unsigned;
constexpr int ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NVS_NOT_FOUND = 1;
constexpr int ESP_ERR_NVS_TYPE_MISMATCH = 2, NVS_READWRITE = 1;
inline int nvs_open(const char*, int, nvs_handle_t* handle) {
    *handle = 1;
    return nvs_open_ok ? ESP_OK : ESP_FAIL;
}
inline int nvs_get_u8(nvs_handle_t, const char* key, uint8_t* value) {
    if (!nvs_read_ok) return ESP_FAIL;
    const auto item = nvs_data.find(key);
    if (item == nvs_data.end()) return ESP_ERR_NVS_NOT_FOUND;
    if (item->second.size() != 1) return ESP_ERR_NVS_TYPE_MISMATCH;
    *value = item->second[0];
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) {}
