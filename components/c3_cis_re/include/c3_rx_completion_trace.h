#pragma once
#include <stdint.h>
#include <stdbool.h>
/* Component records, never a controller ABI. Times use confirmed coarse/HUS format. */
typedef struct {
    uint32_t event, flags;
    uint32_t eof_coarse, eof_fine, exit_coarse, exit_fine;
    uint32_t middle_coarse, middle_fine;
    uint32_t anchor_coarse, anchor_fine, subevent;
    uint32_t bis_counter;
    uint32_t next_coarse, next_fine, next_valid;
    uint32_t mode_before, mode_after, status_before, status_after;
    uint32_t hw_valid, hw_head_before, hw_next_before, hw_head_after, hw_next_after;
} c3_rx_completion_record_t;
/* One ISR producer; task-only drain/log. flags: pre-native data=1,
 * native receipt=2, post-native data=4 (includes final EOF descriptor drain).
 * Anchor is component's submitted BIS opportunity; subevent0..2. */
void c3_rx_completion_trace_push(const c3_rx_completion_record_t *record);
void c3_rx_completion_trace_drain(void);
void c3_rx_completion_trace_log(void);
/* Task-only diagnostic join; same serialized consumer as drain/log. */
void c3_rx_completion_trace_descriptor(uint16_t counter,uint8_t subevent,
    bool raw_error,bool empty);
void c3_rx_completion_trace_sdu(uint16_t counter,bool valid);

/* Serialized task only after producer retirement and draining; no native writes. */
bool c3_rx_completion_trace_reset(void);
