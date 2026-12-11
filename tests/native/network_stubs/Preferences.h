#pragma once
#include "Arduino.h"
#include <map>
struct Preferences {
    static inline std::map<std::string, std::string> values;
    static inline bool open_ok = true, write_ok = true, remove_ok = true;
    bool begin(const char*, bool) {
        return open_ok;
    }
    void end() {}
    bool isKey(const char* key) const {
        return values.count(key);
    }
    String getString(const char* key, const char* fallback) const {
        auto value = values.find(key);
        return value == values.end() ? String(fallback) : String(value->second);
    }
    size_t putString(const char* key, const char* value) {
        if (!write_ok) return 0;
        values[key] = value;
        return std::strlen(value);
    }
    bool remove(const char* key) {
        if (!remove_ok) return false;
        return values.erase(key) != 0;
    }
    bool clear() {
        if (!remove_ok) return false;
        values.clear();
        return true;
    }
};
