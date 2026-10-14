#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component-owned result, not a controller structure or callable native ABI.
 * Partial reconstruction of the BLE packer only: hardware+14,+8,+0 stores
 * and archive time gate. Common producer timing/duration stores are excluded. */
typedef struct {
    uint8_t hardware[16];
    uint32_t submit_word;
    bool submit;
} c3_program_re_result_t;
/* Offline, no controller access. Takes copied raw32-byte input, prior hardware
 * snapshot, raw a1 bit and controller time. Rejects unsupported/error paths
 * without changing output. No activity reservation or radio capability claim. */
bool c3_program_re_encode(const uint8_t input[32], const uint8_t prior[16],
                          uint8_t raw_a1, uint8_t slot,
                          uint32_t now_coarse, uint32_t now_fine,
                          c3_program_re_result_t *out);
typedef struct {
    c3_program_re_result_t ble;
    uint8_t software[16], producer_after, outstanding_after;
    uint32_t prevent_sleep_reason;
} c3_program_re_push_t;
/* Offline common-producer + BLE plan. Rejects native diagnostic/error cases
 * (busy state1/2, distance>=14, repeated preceding coarse time). Queue snapshots
 * must be serialized by a future backend; no controller state is changed. */
bool c3_program_re_push_plan(const uint8_t input[32], const uint8_t prior_hw[16],
                             const uint8_t prior_sw[16], uint8_t producer,
                             uint8_t consumer, uint8_t outstanding,
                             uint32_t previous_coarse, uint32_t now_coarse,
                             uint32_t now_fine, c3_program_re_push_t *out);
