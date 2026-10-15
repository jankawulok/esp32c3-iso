/* Host test substitute only; never a device ABI/layout. */
#pragma once
typedef void *QueueHandle_t;
int xQueueReset(QueueHandle_t);
