/* Host test substitute only; never a device ABI/layout. */
#pragma once
#include "FreeRTOS.h"
int xPortInIsrContext(void);
TaskHandle_t xTaskGetCurrentTaskHandle(void);
void vTaskDelay(TickType_t);
const char *pcTaskGetName(TaskHandle_t);
