#pragma once
#include <stdbool.h>
#include <stdint.h>

#define C3_INTR_PRIO_FREERTOS_MAX 3u
#define C3_INTR_PRIO_HW_MAX 15u

typedef struct {
    uint8_t ble_prio;
    uint8_t gptimer_prio;
    uint8_t i2s_prio;
    uint8_t aux_prio;
} c3_intr_priority_policy_t;

typedef struct {
    int source;
    uint8_t cpu_intr;
    uint8_t priority;
    bool mapped;
} c3_intr_priority_info_t;

bool c3_intr_priority_policy_valid(const c3_intr_priority_policy_t *p);
c3_intr_priority_policy_t c3_intr_priority_default_policy(void);

bool c3_intr_priority_query_source(int intr_source, c3_intr_priority_info_t *out);
bool c3_intr_priority_set_source_safe(int intr_source, uint8_t priority);
void c3_intr_priority_log_snapshot(void);
