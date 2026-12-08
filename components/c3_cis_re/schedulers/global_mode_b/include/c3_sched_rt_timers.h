#pragma once
#include "c3_sched_rt_clock.h"
#include "c3_sched_alarm_service.h"
/* Fixed component state, NOT native layout. Zero-initialize fresh storage.
 * clock stays immutable after binding; scratch/busy/uncertain belong to this
 * service. An existing bound/uncertain context cannot be rebound/reset here. */
typedef struct {
 c3_sched_rt_clock_t clock;
 c3_sched_alarm_readback_t hs_samples[2],hs_result;
 c3_sched_timer_readback_t hus_samples[2],hus_result;
 /* Set on fresh storage before bind; default false and immutable while bound. */
 bool allow_task_excluded;
 bool bound,busy,uncertain;
} c3_sched_rt_timers_t;
bool c3_sched_rt_hs_target_valid(uint32_t coarse);
bool c3_sched_rt_hus_target_valid(c3_iso_timer_target_t);
/* Default OFF. Task-only bind requires a prepared same-image RT clock, both
 * installed setter slots matching SDK thunks, controller enabled and current
 * HS/HUS operand preflight. Preflight reads twice under a saved-MIE mask; it
 * invokes NO setter/getter. False preserves all outputs; context initially zero.
 *
 * Exposed now/set/read functions are IRAM, ISR-only, require MIE=0, stable native
 * table/owner/clock context and caller-held actual awake/ownership proof. Sets
 * use raw verified registers through SDK symbols, preserving native side effects.
 * Readback uses pinned operand loads plus fences/pair checks, never IRQ clears.
 * Echo/read semantics remain unqualified; matching values are NOT handover proof.
 * Both services share this context; no allocation/logging/task fallback, routes,
 * sleep/coexistence ownership or automatic activation. Unknown writes/readbacks
 * latch uncertainty and do not permit reset/retry. OFF preserves all outputs. */
bool c3_sched_rt_timers_native_bind(c3_sched_rt_timers_t *,const c3_sched_rt_clock_t *,
 c3_sched_alarm_service_t *hs,c3_sched_timer_service_t *hus);

/* Separately opt-in allow_task_excluded requires SCHED_EXCLUDED_TASK_ENTRY.
 * Set it on fresh zero-initialized storage before bind; it is retained at bind
 * and must remain immutable. Services then use excluded_now/excluded_ready,
 * retaining native setters/readback and fault handling. Independent task/source/
 * awake qualification is still required. Default false remains ISR-only. */
