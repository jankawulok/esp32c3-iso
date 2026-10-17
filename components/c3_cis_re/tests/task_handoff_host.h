/* Host OS substitutes only; no target ABI/layout claim. */
#include "freertos/task.h"
#define tskIDLE_PRIORITY 0u
TaskHandle_t xTaskCreateStatic(void (*fn)(void *),const char *name,uint32_t depth,
    void *arg,unsigned priority,StackType_t *stack,StaticTask_t *tcb);
