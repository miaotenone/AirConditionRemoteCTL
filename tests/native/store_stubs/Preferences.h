#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

inline std::map<std::string, std::vector<uint8_t>> nvs_data;
inline bool nvs_open_ok = true, nvs_write_ok = true, nvs_read_ok = true;
class Preferences {
  public:
    bool begin(const char*, bool) {
        return nvs_open_ok;
    }
    void end() {}
    bool isKey(const char* key) {
        return nvs_data.count(key) != 0;
    }
    uint8_t getUChar(const char* key, uint8_t fallback) {
        return isKey(key) ? nvs_data[key][0] : fallback;
    }
    bool getBool(const char* key, bool fallback) {
        if (!nvs_read_ok) return fallback;
        return getUChar(key, fallback) != 0;
    }
    size_t putUChar(const char* key, uint8_t value) {
        return putBytes(key, &value, 1);
    }
    size_t putBool(const char* key, bool value) {
        return putUChar(key, value);
    }
    size_t putBytes(const char* key, const void* value, size_t length) {
        if (!nvs_write_ok) return 0;
        const auto* bytes = static_cast<const uint8_t*>(value);
        nvs_data[key] = std::vector<uint8_t>(bytes, bytes + length);
        return length;
    }
    size_t getBytesLength(const char* key) {
        return isKey(key) ? nvs_data[key].size() : 0;
    }
    size_t getBytes(const char* key, void* out, size_t length) {
        const size_t size = getBytesLength(key);
        if (size > length) return 0;
        if (size) std::memcpy(out, nvs_data[key].data(), size);
        return size;
    }
    bool remove(const char* key) {
        return nvs_data.erase(key) != 0;
    }
};
