#pragma once
#include "c3_acl_timing.h"
#include "c3_iso_scheduler.h"
/* Task-only pure geometry bridge, NOT an ACL lease or radio admission. Both snapshots
 * must identify the same ACL/event and unchanged concrete scheduled window,
 * with stable observed arbiter attribution.
 * Caller recaptures under its own controller serialization and invalidates at
 * ACL start/reschedule/disconnect; this function cannot establish that lock.
 * No interval extrapolation. Guards/age limits are explicit experiment policy,
 * not recovered hardware constants. Failure leaves output unchanged. */
bool c3_acl_protection_build(const c3_acl_timing_snapshot_t *previous,
    const c3_acl_timing_snapshot_t *current,uint16_t handle,uint64_t now_hus,
    uint32_t max_age_hus,uint32_t setup_hus,uint32_t tail_hus,
    c3_iso_sched_block_t *out);

/* Adds opt-in observation-ticket checks before and after geometry conversion.
 * Still NOT a lock/lease: unobserved native calls and later changes are outside
 * this contract. Never use alone to bypass ACL-idle/native ownership gates. */
bool c3_acl_protection_build_tracked(const c3_acl_timing_snapshot_t *,
    const c3_acl_timing_snapshot_t *,uint16_t handle,uint64_t now_hus,
    uint32_t max_age_hus,uint32_t setup_hus,uint32_t tail_hus,
    c3_iso_sched_block_t *out);
