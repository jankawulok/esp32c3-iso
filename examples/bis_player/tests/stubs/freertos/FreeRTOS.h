#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef uint32_t StackType_t;
typedef unsigned TickType_t;
typedef struct {unsigned unused;} StaticTask_t;
typedef void *TaskHandle_t;
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
bool xPortInIsrContext(void);
