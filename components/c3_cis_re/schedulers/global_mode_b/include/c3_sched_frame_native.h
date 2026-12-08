#pragma once
#include "c3_sched_frame.h"
#include "c3_sched_rt_clock.h"
/* Private native service context. Initialize once before handover; keep fixed
 * in DRAM. Clock/engine bindings are immutable while the service is callable. */
typedef struct {
 c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 void *context;
 /* Read-only verifier must independently establish current native slot/backing,
  * exact function entry, initialized/awake controller, source lifetime and route
  * exclusion. Component scope matching alone does not prove these properties.
  * Verifier/context and every transitive callee need IRQ/cache qualification. */
 bool (*verify_context)(void *,const c3_sched_frame_request_t *);
 uint32_t returned_calls;
 bool in_call,uncertain;
} c3_sched_frame_native_t;
/* Default OFF (C3_CIS_RE_SCHED_RT_FRAME). Direct ISR/MIE-clear three-register
 * adapter for c3_sched_frame_driver_t.invoke, NOT an installed native hook.
 * Requires active exact engine frame scope and both clock owner bindings.
 * Null callbacks refuse under the programmer-lease contract. RETURNED confirms
 * machine return only; frame_run must capture and close, then a separate native
 * retirement receipt must release the lease. Never writes native queue/flags.
 * OFF returns REFUSED without reading context or invoking verifier/native code. */
c3_sched_frame_result_t c3_sched_frame_native_invoke(void *,const c3_sched_frame_request_t *);
