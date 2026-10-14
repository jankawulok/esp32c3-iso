#ifndef C3_TASK_HANDOFF_H
#define C3_TASK_HANDOFF_H

#include <stdint.h>
#include <stdbool.h>

void c3_task_handoff_probe_start(void);
/* Zero until the diagnostic offload callback publishes its context. */
uintptr_t c3_task_handoff_probe_task_handle(void);
bool c3_task_handoff_cancel_pending(uint32_t index, uint32_t generation);
bool c3_task_handoff_abort_acl(uint32_t index, uint32_t generation);

#endif
