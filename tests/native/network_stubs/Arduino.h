#pragma once
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 1
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <functional>
#include <stdexcept>

using byte = unsigned char;
constexpr int LOW = 0, HIGH = 1, INPUT_PULLUP = 2, HEX = 16;
class String {
  public:
    String() = default;
    String(const char* text) : text_(text ? text : "") {}
    String(const std::string& text) : text_(text) {}
    String(uint32_t value, int base = 10) {
        char text[32];
        std::snprintf(text, sizeof(text), base == 16 ? "%x" : "%u", unsigned(value));
        text_ = text;
    }
    const char* c_str() const {
        return text_.c_str();
    }
    size_t length() const {
        return text_.size();
    }
    bool isEmpty() const {
        return text_.empty();
    }
    bool concat(const char* text) {
        text_ += text;
        return true;
    }
    bool operator==(const char* other) const {
        return text_ == other;
    }
    bool operator!=(const char* other) const {
        return text_ != other;
    }
    bool operator==(const String& other) const {
        return text_ == other.text_;
    }
    bool operator!=(const String& other) const {
        return text_ != other.text_;
    }
    String operator+(const char* other) const {
        return text_ + other;
    }
    String operator+(const String& other) const {
        return text_ + other.text_;
    }
    String& operator+=(char c) {
        text_ += c;
        return *this;
    }
    String& operator+=(const char* text) {
        text_ += text;
        return *this;
    }
    String& operator+=(const String& text) {
        text_ += text.text_;
        return *this;
    }
    int indexOf(char c) const {
        auto p = text_.find(c);
        return p == std::string::npos ? -1 : int(p);
    }
    String substring(unsigned first, unsigned last) const {
        return text_.substr(first, last - first);
    }
    String substring(unsigned first) const {
        return text_.substr(first);
    }
    void trim() {
        auto first = text_.find_first_not_of(" \t\r\n");
        auto last = text_.find_last_not_of(" \t\r\n");
        text_ = first == std::string::npos ? "" : text_.substr(first, last - first + 1);
    }

  private:
    std::string text_;
};
inline uint64_t test_now = 1000;
inline uint32_t millis() {
    return static_cast<uint32_t>(test_now);
}
inline int digitalRead(int) {
    return HIGH;
}
inline void delay(unsigned ms) {
    test_now += ms;
}
inline unsigned test_ntp_starts = 0;
inline void configTime(long, int, const char*, const char*) {
    ++test_ntp_starts;
}
struct SerialStub {
    std::string input, output;
    int available() {
        return int(input.size());
    }
    int read() {
        if (input.empty()) return -1;
        char c = input.front();
        input.erase(0, 1);
        return c;
    }
    void print(const char* text) {
        output += text;
    }
    void println(const char* text = "") {
        output += text;
        output += '\n';
    }
    void flush() {}
    template <typename... Args> void printf(const char* format, Args... args) {
        char text[512];
        std::snprintf(text, sizeof(text), format, args...);
        output += text;
    }
};
inline SerialStub Serial;
struct EspStub {
    uint64_t getEfuseMac() {
        return 0x123456;
    }
    void restart() {
        throw std::runtime_error("unexpected restart");
    }
};
inline EspStub ESP;
