#pragma once
#include <stdbool.h>
#include <stdint.h>

#define C3_RX_RECORD_BYTES 90u
/* Component API, not an undocumented controller ABI. Pure task-side plan for
 * the record stores in the ROM DTM RX branch. Caller supplies resolved helper
 * outputs; no RF helper, allocation, mapper or MMIO is called here.
 * This is not a complete constructor or a BIS initializer. */
bool c3_rx_record_re_dtm_plan(const uint8_t prior[C3_RX_RECORD_BYTES],
                             uint8_t raw_channel, uint8_t coexist_bit7,
                             uint8_t coexist_bit6,
                             uint8_t out[C3_RX_RECORD_BYTES]);

typedef struct {
    uint16_t record_control;
    uint8_t program[32];
} c3_rx_start_re_plan_t;
/* ROM event-start stores only. Raw env is a copied44-byte image, never
 * dereferenced as native state. Helper outputs/callback are already resolved.
 * Does not call RF/table helpers, publish the queue or change env state42. */
bool c3_rx_record_re_start_plan(uint16_t prior_control,
                               const uint8_t env[44],
                               const uint8_t prior_program[32],
                               uint32_t callback_word, uint8_t coexist_bit7,
                               uint8_t coexist_bit6,
                               c3_rx_start_re_plan_t *out);

/* Component-owned snapshots, NOT controller structure layouts. A successful
 * check validates candidate addresses/IDs only; it does not reserve logical
 * records or exclude allocator/interrupt races. Caller must serialize use. */
typedef struct {
    uintptr_t address;
    uint16_t native_identity;
    uint8_t activity,state;
} c3_rx_record_target_t;
bool c3_rx_record_targets_validate(uintptr_t source,unsigned configured,
    const c3_rx_record_target_t *targets,unsigned count,uint16_t *mask);

/* Pure44-byte fixed2M RX environment image from ROM constructor stores.
 * No native pointer publication, allocator, MMIO or arbiter insertion. */
bool c3_rx_record_re_env_plan(uint32_t coarse,uint8_t priority,uint8_t increment,
    uint32_t start_callback,uint32_t cancel_callback,uint8_t out[44]);
