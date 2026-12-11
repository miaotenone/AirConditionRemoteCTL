#pragma once
#include "Arduino.h"
struct ArduinoOTAStub {
    unsigned begin_calls = 0, handle_calls = 0, end_calls = 0;
    String hostname;
    void setHostname(const char* value) {
        hostname = value;
    }
    void begin() {
        ++begin_calls;
    }
    void handle() {
        ++handle_calls;
    }
    void end() {
        ++end_calls;
    }
};
inline ArduinoOTAStub ArduinoOTA;
