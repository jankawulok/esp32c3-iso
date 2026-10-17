#pragma once
#include <stdbool.h>
/* Trace requests only: no command execution, allocation or controller writes.
 * Each tag is admitted once per boot. A snapshot may occur later; its request
 * and observation ticks are distinct. No wakeup/ack timing is guaranteed. */
typedef enum {
    C3_POLL_BOOT, C3_POLL_DISCOVERY, C3_POLL_PA_ESTABLISHED,
    C3_POLL_HANDOFF_BEGIN, C3_POLL_PA_RELEASED, C3_POLL_RESET_DONE,
    C3_POLL_RX_PREPARE, C3_POLL_RX_RUNNING, C3_POLL_STAGE_COUNT
} c3_controller_poll_stage_t;
#if C3_CIS_RE_CONTROLLER_POLL_PROBE
void c3_controller_poll_probe_drain(void);
bool c3_controller_poll_probe_mark(c3_controller_poll_stage_t stage);
#else
static inline void c3_controller_poll_probe_drain(void){}
static inline bool c3_controller_poll_probe_mark(c3_controller_poll_stage_t stage)
{(void)stage;return false;}
#endif
