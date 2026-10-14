#ifndef C3_LLCP_HOOK_H
#define C3_LLCP_HOOK_H

#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"

#if CONFIG_C3_CIS_RE_LLCP_WRAP

#define C3_LLCP_TRACE_PDU_MAX 64u

typedef struct {
    uint32_t raw_arg2;
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
    uint64_t observed_us;
    uint32_t link_policy;
    uint16_t event_counter;
#endif
#if CONFIG_C3_CIS_RE_LLCP_CONTEXT_PROBE
    uint32_t task_handle;
    uint32_t in_isr;
#endif
    uint8_t opcode;
    uint8_t pdu_length;
    uint8_t copied_length;
    uint8_t flags;
    uint8_t llc_state_raw;
    uint8_t llc_state_valid;
    uint8_t pdu[C3_LLCP_TRACE_PDU_MAX];
} c3_llcp_trace_record_t;

#define C3_LLCP_TRACE_FLAG_TRUNCATED (1u << 0)
#define C3_LLCP_TRACE_FLAG_SYNTHETIC (1u << 1)

/* SPSC diagnostic queue: controller callback is the producer, task is consumer. */
bool c3_llcp_trace_pop(c3_llcp_trace_record_t *record);
uint32_t c3_llcp_trace_dropped(void);
void c3_llcp_trace_task_start(void);

#endif /* CONFIG_C3_CIS_RE_LLCP_WRAP */

/* Public GAP snapshot. Single Host writer; connect/disconnect replace session. */
void c3_llcp_link_policy_publish(uint16_t handle, uint16_t interval,
                                  bool encrypted, bool new_session);

#endif /* C3_LLCP_HOOK_H */
