#pragma once
#include "c3_sched_slice_service.h"
#include "c3_sched_aux_native.h"
#include "c3_sched_publication.h"
typedef struct {
 uint32_t compute,bg_add,bg_remove,fg_add,fg_remove,per_add,per_remove;
} c3_sched_slice_entry_targets_t;
typedef struct {
 c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 c3_sched_aux_publication_t *aux;
 const c3_sched_aux_driver_t *aux_driver;
 c3_sched_publication_t *arbiter;
 const c3_sched_publication_driver_t *arbiter_driver;
 void *context;
 /* Independently verify complete producer/route/reset/awake/source ownership.
  * Must be qualified IRAM/ROM with resident transitive data. It must prove
  * restart's arbiter remove/reinsert routes are ours, not stock side writers. */
 bool (*verify_context)(void *,const c3_sched_engine_t *);
 c3_sched_slice_service_t service;
 bool allow_task_excluded;
 bool bound,uncertain,retired;
} c3_sched_slice_entry_native_t;
/* Default OFF. TASK-only target discovery and binding, ISR/MIE=0 execution by default.
 * These are ordinary native-call-compatible functions, not CPU vector handlers.
 * Permanently preallocated objects; no reset/unbind/free while routes may refer
 * to targets. Binding publishes a private singleton, NOT native table routes.
 * allow_task_excluded requires SCHED_EXCLUDED_TASK_ENTRY plus task-capable
 * publication drivers and an independently qualified task/context guard. Each
 * thunk saves/clears/restores MIE; no task switch or ROM clock read is added.
 * Invalid/unconfirmed native entries trap; a validated owner first latches
 * engine/timer uncertainty. They never silently return fabricated success.
 * Do not install global routes until all contexts/full takeover are qualified.
 * OFF returns false without changing output/state. */
bool c3_sched_slice_entry_native_targets(c3_sched_slice_entry_targets_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_slice_entry_native_release(c3_sched_slice_entry_native_t *);
bool c3_sched_slice_entry_native_bind(c3_sched_slice_entry_native_t *,c3_sched_slice_entry_targets_t *);
