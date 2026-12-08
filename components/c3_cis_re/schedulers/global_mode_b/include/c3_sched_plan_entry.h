#pragma once
#include "c3_sched_plan_native.h"
typedef enum {
 C3_PLAN_ENTRY_CHK=1,C3_PLAN_ENTRY_WRAP,C3_PLAN_ENTRY_INTERVAL,
 C3_PLAN_ENTRY_OFFSET_MAX,C3_PLAN_ENTRY_OFFSET,C3_PLAN_ENTRY_POSITION,
 C3_PLAN_ENTRY_REMOVE,C3_PLAN_ENTRY_REQUEST,C3_PLAN_ENTRY_SET,
 C3_PLAN_ENTRY_DEFAULT_HOOK,C3_PLAN_ENTRY_CONFLICT
} c3_sched_plan_entry_operation_t;
typedef enum {C3_PLAN_SET_UNKNOWN=0,C3_PLAN_SET_ROM_COMBINED,C3_PLAN_SET_ARCHIVE_APPEND} c3_sched_plan_set_profile_t;
typedef struct {
 void *context;bool (*guard)(void *);
 bool (*now)(void *,uint32_t *coarse);
 bool (*publish)(void *,uintptr_t conflict);
 bool (*write_query)(void *,const c3_sched_plan_native_proposal_t *,const uint8_t proposed[32]);
 bool (*refresh_node)(void *,uintptr_t,uint8_t raw[28]);
 bool (*notify)(void *,uintptr_t cookie,uint32_t target,uint32_t tag);
} c3_sched_plan_entry_driver_t;
typedef struct {
 c3_sched_plan_t *plan,stage,workspace;
 c3_sched_plan_entry_driver_t driver;
 c3_sched_plan_native_proposal_t proposal;
 c3_sched_plan_prefix_t candidate;
 c3_sched_plan_notify_t notification;
 uint8_t snapshot[32],written[32];
 uint32_t generation,revision,completed,status;
 uintptr_t conflict;
 uint32_t step_budget;
 c3_sched_plan_set_profile_t set_profile;
 bool initialized,busy,uncertain;
} c3_sched_plan_entry_t;
typedef enum {C3_PLAN_ENTRY_FAULT=-1,C3_PLAN_ENTRY_REFUSED=0,C3_PLAN_ENTRY_DONE=1} c3_sched_plan_entry_result_t;
/* Fresh caller-owned serialized storage; no native calls. The driver must prove
 * actual source ownership/lifetime and installed profile, never guessed from a
 * name. INIT belongs to the separate controller-wide lifecycle adapter. */
bool c3_sched_plan_entry_init(c3_sched_plan_entry_t *,c3_sched_plan_t *,
 const c3_sched_plan_entry_driver_t *,uint32_t budget,c3_sched_plan_set_profile_t);
/* Six captured RV32 registers, original query origins and stable bytes. Query
 * ops use existing native query codec; node SET/CONFLICT take28 bytes and a0
 * cookie=origin0; REMOVE takes a0 cookie, no snapshot; OFFSET_MAX takes a0..a3
 * period,width,offset,tag (tag16 subset); WRAP/HOOK no input bytes. Return status
 * is OUR receipt; .status is native raw output only on DONE. Invalid/unsupported
 * operations do not fabricate native returns. Unknown post-commit effects fault
 * permanently and retain state, no rollback. Removal preserves the opaque last
 * conflict identity, without implying that removed source remains dereferenceable. */
c3_sched_plan_entry_result_t c3_sched_plan_entry_run(c3_sched_plan_entry_t *,
 c3_sched_plan_entry_operation_t,const uintptr_t registers[6],const uint32_t origins[2],
 const void *snapshot,size_t,const c3_sched_plan_native_hook_t *);
