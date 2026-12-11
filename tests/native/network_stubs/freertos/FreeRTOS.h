#pragma once
#include <functional>
#include <stdexcept>
using BaseType_t = int;
using TaskHandle_t = void*;
using portMUX_TYPE = int;
constexpr int pdPASS = 1, pdFAIL = 0;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
#define pdMS_TO_TICKS(ms) (ms)
inline void (*test_worker)(void*) = nullptr;
inline void* test_worker_arg = nullptr;
inline bool test_task_allocation = true;
inline std::function<void()> test_worker_tick;
struct StopWorker {};
