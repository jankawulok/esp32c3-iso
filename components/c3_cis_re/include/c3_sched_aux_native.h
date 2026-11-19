#pragma once
#include "c3_sched_aux_publication.h"
#include "c3_sched_rt_clock.h"
typedef struct {
 const c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 void *context;
 bool (*verify_context)(void *,const c3_sched_engine_t *);
 c3_sched_aux_image_t verify;
 uint8_t node[28];
 /* Explicit opt-in for separately qualified saved-MIE task entries. */
 bool allow_task_excluded;
 bool busy,uncertain;
} c3_sched_aux_native_t;
/* Default-OFF TASK binding, with ISR/MIE=0 read/write services by default. Requires actual
 * global ownership, source/node lifetime and awake/exclusion proof. Node lengths
 * are alarm12/planner28; roots8 each; slice96/result8 and standalone globals.
 * No native table installation, callback invocation, timer or MMIO writes. */
bool c3_sched_aux_native_bind(c3_sched_aux_native_t *,c3_sched_aux_driver_t *);

/* allow_task_excluded additionally requires SCHED_EXCLUDED_TASK_ENTRY and a
 * task-qualified context verifier. It only broadens this publication driver's
 * context gate, not callback/clock/timer execution. No blocking/yield while MIE=0. */
