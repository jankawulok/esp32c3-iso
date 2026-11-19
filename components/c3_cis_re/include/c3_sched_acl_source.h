#pragma once
#include "c3_acl_timing.h"
#include "c3_sched_callback_native.h"
#include "c3_sched_program_observe.h"
/* Read-only agreement checks over caller-captured component/native evidence.
 * Pinned C3 ACL producer only; no native struct declarations or pointer loads.
 * expected_epoch must come from an independent still-valid observer scope.
 * A match is NOT allocation lifetime, serialization, awake/route ownership,
 * backing lease or callback/retirement permission. Cleanup may free the node
 * before clearing lld_con_env, so a nonnull table-derived pointer is insufficient.
 * Existing single-ACL identity restrictions are retained. Serialized access;
 * optional RT placement alone is not ISR qualification. */
bool c3_sched_acl_source_matches(const c3_acl_timing_snapshot_t *,uint32_t expected_epoch,
 const c3_sched_callback_request_t *,const void *copied_environment,size_t);
/* Match an independently selected decoded software slot and copied 16-byte
 * hardware descriptor to the ACL producer's callback/context/time/EM selector.
 * Hardware+8 holds an EM halfword offset, NOT a CPU pointer. This does not infer
 * queue membership, physical backing reuse, mapped address or RF completion. */
bool c3_sched_acl_publication_matches(const c3_acl_timing_snapshot_t *,uint32_t expected_epoch,
 const c3_sched_program_slot_t *,const void *copied_hardware,size_t);

/* Recognize exactly one software publication and select its hardware slot from
 * a caller-copied full256-byte hardware queue image. Avoids caller-selected slot
 * attribution. Requires unchanged source scope and all before/after snapshots
 * captured under independently established exclusive native ownership; neither
 * this helper nor identical snapshots prove that scope or exclude ABA.
 * False preserves output; output must not overlap any input. A match is not a
 * physical lease, callback completion or authority to populate engine receipts. */
bool c3_sched_acl_publication_observe(const c3_acl_timing_snapshot_t *,uint32_t,
 const c3_sched_program_snapshot_t *before,const c3_sched_program_snapshot_t *after,
 const void *copied_hardware_slots,size_t,c3_sched_program_observation_t *);
