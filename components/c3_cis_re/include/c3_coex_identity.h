#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Component-owned recording format, never a native controller ABI/layout. */
typedef struct {
    uint32_t manager, link_env, record;
    uint32_t access_address, crc_init;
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
/* Owner-task HCI read-only roundtrip, never from btController itself. After
 * allocator freeze, completes the controller turn before final state capture. */
bool c3_coex_acl_barrier(uint16_t handle);

/* Proposed backing only. Does not reserve manager state, authorize radio use,
 * establish scheduler quiescence, or relax any current ACL-idle guard. */
typedef struct {
    uint8_t activity[7], count;
    uint16_t mask;
} c3_coex_backing_plan_t;
typedef enum {
    C3_COEX_PLAN_OK, C3_COEX_PLAN_ARGUMENT, C3_COEX_PLAN_IDENTITY,
    C3_COEX_PLAN_TEMPLATE, C3_COEX_PLAN_CAPACITY, C3_COEX_PLAN_MAP
} c3_coex_plan_result_t;
c3_coex_plan_result_t c3_coex_backing_plan(const c3_coex_identity_t *snapshot,
    uint16_t handle, unsigned jobs, c3_coex_backing_plan_t *plan);

/* Validate caller job ordering against the same observed free backing. A valid
 * permutation need not match ascending proposal order. Transactional output;
 * this is still observation only, never an allocator lease or admission. */
c3_coex_plan_result_t c3_coex_backing_ordered(const c3_coex_identity_t *snapshot,
    uint16_t handle, const uint8_t *activities, unsigned jobs,
    c3_coex_backing_plan_t *plan);

/* Exact observed manager shape for an allocator-only experiment: stopped scan0,
 * one established ACL raw state9, no other activity. Not radio admission. */
bool c3_coex_freeze_candidate(const c3_coex_identity_t *snapshot, uint16_t handle);
/* Immutable ACL binding; counters, PHY and scheduler positions may advance. */
bool c3_coex_same_acl(const c3_coex_identity_t *before,
    const c3_coex_identity_t *after,uint16_t handle);

/* Read-only allocator probe additionally accepts template0 raw state0 (free).
 * Radio lease predicates above retain their stricter stopped-scan state6. */
bool c3_coex_probe_candidate(const c3_coex_identity_t *,uint16_t handle);
bool c3_coex_probe_same_acl(const c3_coex_identity_t *,const c3_coex_identity_t *,uint16_t handle);
