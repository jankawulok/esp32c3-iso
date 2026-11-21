#pragma once
#include "c3_sched_plan_entry.h"
#include "c3_sched_remove_native.h"
typedef struct {
 uint32_t chk,wrap,interval,offset_max,offset,position,remove,request,set,hook,conflict;
} c3_sched_plan_entry_native_targets_t;
typedef struct {
 c3_sched_remove_native_t *owner;
 void *context;
 /* Exact live query/node ownership/lifetime and permitted caller context. This
  * verifier is ours, not native ABI. Must be bounded/read-only/non-reentrant. */
 bool (*source)(void *,const c3_sched_engine_t *,c3_sched_plan_entry_operation_t,uintptr_t,size_t,bool writable);
 bool (*notification)(void *,const c3_sched_engine_t *,uintptr_t,uint32_t target,uint32_t tag);
 uint32_t original_set,expected_hook,step_budget;
 c3_sched_plan_set_profile_t set_profile;
 c3_sched_plan_entry_t service;
 uintptr_t registers[6];uint32_t origins[2];
 c3_sched_plan_native_hook_t hook_witness;
 uint8_t captured[32],verify[32],notified[28];
 c3_sched_plan_entry_operation_t operation;
 uint32_t coarse,fine;
 bool bound,entry_busy,uncertain,retired;
} c3_sched_plan_entry_native_t;
/* Default-OFF TASK target discovery/binding. Actual entry is under the shared
 * owner's ISR or explicitly opted-in task exclusion. No table install, init or
 * reset is performed. Preserves distinct ROM combined SET vs archive append-only
 * profile; caller independently proves original profile before bind. Native
 * unsupported/faulted execution traps instead of returning invented status.
 * Source and callback proofs plus complete route/lifecycle ownership remain
 * mandatory. Planner callback reentry is outside this bounded native profile.
 * Removed last-conflict pointer is retained as opaque data, never lifetime proof.
 * OFF preserves caller state/output. */
bool c3_sched_plan_entry_native_targets(c3_sched_plan_entry_native_targets_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_plan_entry_native_release(c3_sched_plan_entry_native_t *);
bool c3_sched_plan_entry_native_bind(c3_sched_plan_entry_native_t *,c3_sched_plan_entry_native_targets_t *);
