#pragma once
#include_next <time.h>

// Controllable wall clock only; millis()/worker scheduling remain independent.
inline time_t test_epoch = 1700000000;
inline time_t network_test_time(time_t* out) {
    if (out) *out = test_epoch;
    return test_epoch;
}
#define time network_test_time
