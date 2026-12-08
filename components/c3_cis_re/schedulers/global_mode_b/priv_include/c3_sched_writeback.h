#pragma once
#include "c3_sched_bridge.h"
#include "c3_sched_timer_owner.h"
/* Component plan, NOT native ABI. No intrusive next/callback/opaque-field writes. */
typedef struct {
 c3_sched_key_t key;
 uintptr_t producer_cookie;
 uint32_t revision,timer_epoch,replacement_coarse;
 uint8_t expected[C3_SCHED_NATIVE_PREFIX_BYTES];
} c3_sched_writeback_plan_t;
/* Pure plan for an exact pending, arbiter-only event. Source admission is the
 * immutable caller-retained record. Only coarse shifts are supported; every
 * other field must agree. False preserves output. No memory outside component
 * records is read or changed. owner_epoch is a ticket, not a handover proof. */
bool c3_sched_writeback_plan(const c3_sched_bridge_t *,
 const c3_sched_native_admission_t *,uint32_t owner_epoch,c3_sched_writeback_plan_t *);
/* SERIALIZED caller-owned ordinary RAM operation; not an installed native hook.
 * Caller must independently establish node lifetime, exclusive access and real
 * timer-route handover. The timer-owner software state cannot prove those facts.
 * Checks exact plan/revision/epoch, pending identity, future preparation time,
 * node address/alignment and all36 original bytes before changing ONLY node+4..7.
 * Target build also requires DRAM. Never pass MMIO or an unowned native node.
 * No interrupt serialization, timer/list writes, callback execution or rollback.
 * False leaves node/bridge/output records unchanged; an existing model admission
 * remains retained and does not authorize native fallback or backing reuse.
 * Task/offline qualification only; ISR/cache/latency behavior is unqualified. */
bool c3_sched_writeback_commit(const c3_sched_bridge_t *,
 const c3_sched_native_admission_t *,const c3_sched_timer_owner_t *,
 const c3_sched_writeback_plan_t *,void *owned_node,size_t,
 uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay);

/* Removal-side owner/revision gate for the COMPONENT calendar only. Retains
 * bridge raw0/2 semantics and independent programmer/callback ownership.
 * timer_rearm is returned as intent; this does not write native lists or timers.
 * Caller supplies the same independently verified serialization/handover as
 * commit above. False preserves bridge/output; workspace is scratch. */
bool c3_sched_owned_remove(c3_sched_bridge_t *,const c3_sched_timer_owner_t *,
 uint32_t owner_epoch,uint32_t generation,uint32_t expected_revision,
 uintptr_t cookie,uint32_t mode,c3_sched_remove_result_t *,c3_sched_bridge_t *workspace);
