#pragma once
#include "c3_sched_plan.h"
/* Snapshot evidence for the archive's exact4-byte default no-op hook. Caller
 * independently establishes that body belongs to the installed target. No code
 * is dereferenced/called here and this is not authentication or a route lease. */
typedef struct {
 uintptr_t installed_target,body_target;uint8_t body[4];
} c3_sched_plan_native_hook_t;
typedef enum {
 C3_PLAN_NATIVE_INTERVAL=1,C3_PLAN_NATIVE_REQUEST,C3_PLAN_NATIVE_OFFSET,
 C3_PLAN_NATIVE_POSITION
} c3_sched_plan_native_operation_t;
typedef enum {
 C3_PLAN_QUERY_INTERVAL=1,C3_PLAN_QUERY_REQUEST,C3_PLAN_QUERY_SEARCH,
 C3_PLAN_QUERY_CHECK,C3_PLAN_QUERY_POSITION
} c3_sched_plan_native_format_t;
typedef struct {
 c3_sched_plan_native_format_t format;
 uint32_t source_generation,source_revision,result_generation,result_revision;
 uint32_t origin[2],write_mask,status,steps,selected_interval,offset,offset_max,conflict_id;
 uintptr_t conflict_cookie;
 uint16_t low,high;bool range_wrote,used_shorter_width;
 uint8_t length,expected[32],proposed[32];
} c3_sched_plan_native_proposal_t;
/* Raw RV32 register values are validated BEFORE narrowing. Registers a0..a5
 * are supplied as six uintptr_t words for host tests; values>UINT32_MAX refuse.
 * Query origins are independent captured32-bit addresses, not dereferenced.
 * INTERVAL/REQUEST a0=origin0. OFFSET mode0 selects a2=origin0,a3=0; mode1 selects
 * a3=origin0,a2=0; other modes refuse. POSITION a0..a3=tag/mode/period/width,
 * a4=origin0(low),a5=origin1(high), snapshot is concatenated LE16 endpoints.
 * Offset/request require exact default-hook witness; unknown override refuses.
 * Caller supplies stable snapshots and serialized component state. True can
 * commit native-style time/wrap state even when result.status is nonzero.
 * False preserves state/out; workspaces can change. No native memory write,
 * pointer route, callback, timer or guessed native C structure/ABI. */
bool c3_sched_plan_native_stage(c3_sched_plan_t *,c3_sched_plan_native_operation_t,
 const uintptr_t registers[6],const uint32_t origins[2],const void *snapshot,size_t,
 const c3_sched_plan_native_hook_t *,uint32_t now_coarse,uint32_t step_budget,
 c3_sched_plan_native_proposal_t *,c3_sched_plan_t *stage,c3_sched_plan_t *workspace);
/* Apply verified proposal to a CALLER-OWNED COPY only. Original captured source
 * ranges are expressly refused; this is not native query writeback. Expected
 * bytes, allowed masks and current model generation/revision must still match.
 * Proposal is the immutable result of stage, not a caller-constructed proof.
 * Every refusal precedes first write; bytes outside mask remain unchanged.
 * Applying a proposal does not prove native ownership/retirement/admission. */
bool c3_sched_plan_native_apply_copy(const c3_sched_plan_t *,
 const c3_sched_plan_native_proposal_t *,void *owned_copy,size_t);
