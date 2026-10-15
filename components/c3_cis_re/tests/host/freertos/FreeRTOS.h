/* Host test substitute only; never a device ABI/layout. */
#pragma once
#include <stdint.h>
typedef uint32_t TickType_t;
typedef uintptr_t StackType_t;
typedef struct {unsigned host_only;} StaticTask_t;
typedef void *TaskHandle_t;
#define pdMS_TO_TICKS(x) (x)

#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define portTICK_PERIOD_MS 1u

typedef unsigned portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0u
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
