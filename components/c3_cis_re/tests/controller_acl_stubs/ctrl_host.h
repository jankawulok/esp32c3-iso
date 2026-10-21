#include "freertos/task.h"
TickType_t xTaskGetTickCount(void);
void ctrl_test_enter(void *);
void ctrl_test_exit(void *);
#undef portENTER_CRITICAL
#undef portEXIT_CRITICAL
#define portENTER_CRITICAL(m) ctrl_test_enter(m)
#define portEXIT_CRITICAL(m) ctrl_test_exit(m)
