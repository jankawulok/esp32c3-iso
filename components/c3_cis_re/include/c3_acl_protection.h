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

/* Task-only preflight, NOT radio authorization. One pending BIS request or
 * the whole selected canonical split batch
 * must finish before the next concrete pending ACL anchor (minus setup guard),
 * and within publication lead plus one10ms event horizon. The complete model
 * event span must also fit10ms. No future ACL anchor is projected.
 * Requires empty observed programmer/active/secondary state and stable epoch.
 * Caller must hold its independently established controller serialization for
 * the recheck/submission boundary. Does not change model or publish any job. */
bool c3_acl_protection_before_anchor(const c3_iso_scheduler_t *,uint32_t generation,
    const c3_acl_timing_snapshot_t *,const c3_acl_timing_snapshot_t *,
    uint16_t handle,uint64_t now_hus,uint32_t max_age_hus,
    uint32_t setup_hus,uint32_t tail_hus,uint32_t publication_lead_hus);

/* Explicit controller diagnostic selection: exactly one pending BIS request,
 * or the existing canonical seven-job split plan. No state mutation. */
bool c3_acl_protection_selection(const c3_iso_scheduler_t *,uint32_t generation,
    uint8_t *first,uint8_t *omitted);
