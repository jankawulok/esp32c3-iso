#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Component-owned recording format, never a native controller ABI/layout. */
typedef struct {
    uint32_t manager, link_env, record;
    uint32_t arbiter_pending, arbiter_active, arbiter_secondary;
    uint32_t queue_callback, queue_context, capture_cycles;
    uint16_t link_mask, record_id, control, phy, window, event_counter;
    uint8_t states[10];
    uint8_t count, flags, consumer, producer, outstanding, head_valid;
    uint8_t link_id, reserved[3];
} c3_coex_identity_t;

#define C3_COEX_ID_MANAGER 1u
#define C3_COEX_ID_LINK 2u
#define C3_COEX_ID_RECORD 4u

/* Normal-task read-only diagnostic. Critical-section snapshot is not a
 * reservation or admission authorization. No native pointer is retained. */
bool c3_coex_identity_capture(uint16_t handle, c3_coex_identity_t *snapshot);

/* Proposed backing only. Does not reserve manager state, authorize radio use,
 * establish scheduler quiescence, or relax any current ACL-idle guard. */
typedef struct {
    uint8_t activity[7], count;
    uint16_t mask;
} c3_coex_backing_plan_t;
typedef enum {
    C3_COEX_PLAN_OK, C3_COEX_PLAN_ARGUMENT, C3_COEX_PLAN_IDENTITY,
    C3_COEX_PLAN_TEMPLATE, C3_COEX_PLAN_CAPACITY
} c3_coex_plan_result_t;
c3_coex_plan_result_t c3_coex_backing_plan(const c3_coex_identity_t *snapshot,
    uint16_t handle, unsigned jobs, c3_coex_backing_plan_t *plan);

/* Exact observed manager shape for an allocator-only experiment: stopped scan0,
 * one established ACL raw state9, no other activity. Not radio admission. */
bool c3_coex_freeze_candidate(const c3_coex_identity_t *snapshot, uint16_t handle);
