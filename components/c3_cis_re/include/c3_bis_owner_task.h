#pragma once
#include <stdbool.h>
#include <stdint.h>
/* One component-owned static task. Entry initializes its own native callback/
 * radio ownership and returns a confirmed cleanup receipt. Context must remain
 * address-stable. No task restart/deletion: terminal state retains evidence.
 * Normal-task start only, before receiver start/attachment. No heap allocation. */
typedef enum {
    C3_BIS_OWNER_TASK_IDLE, C3_BIS_OWNER_TASK_STARTING, C3_BIS_OWNER_TASK_RUNNING,
    C3_BIS_OWNER_TASK_CLEAN, C3_BIS_OWNER_TASK_FAILED
} c3_bis_owner_task_state_t;
bool c3_bis_owner_task_start(bool (*entry)(void *),void *context,uint32_t priority);
c3_bis_owner_task_state_t c3_bis_owner_task_state(void);
