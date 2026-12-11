#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
using String = std::string;
constexpr int INPUT_PULLUP = 0;
inline uint32_t test_now_ms = 10000;
inline uint32_t millis() {
    return test_now_ms;
}
inline void delay(unsigned ms) {
    test_now_ms += ms;
}
inline void pinMode(int, int) {}
struct SerialStub {
    void begin(int) {}
    int read() {
        return -1;
    }
    void print(const char*) {}
    void println(const char*) {}
    template <typename... Args> void printf(const char*, Args...) {}
};
inline SerialStub Serial;
struct EspStub {
    void restart() {}
};
inline EspStub ESP;
