#pragma once
#include "FreeRTOS.h"
inline BaseType_t xTaskCreatePinnedToCore(void (*task)(void*), const char*, unsigned, void* arg,
                                          unsigned, TaskHandle_t* handle, int) {
    if (!test_task_allocation) return pdFAIL;
    test_worker = task;
    test_worker_arg = arg;
    *handle = reinterpret_cast<TaskHandle_t>(1);
    return pdPASS;
}
inline void vTaskDelay(unsigned ms) {
    test_now += ms;
    if (test_worker_tick) test_worker_tick();
}
