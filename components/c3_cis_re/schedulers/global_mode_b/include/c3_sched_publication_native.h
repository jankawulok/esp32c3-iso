#pragma once
#include "c3_sched_publication.h"
#include "c3_sched_rt_clock.h"
typedef struct {
 const c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 void *context;
 /* Actual global route exclusion, awake state, source allocation/lifetime for
  * every current arbiter node and previous roots; not inferred from addresses. */
 bool (*verify_context)(void *,const c3_sched_engine_t *);
 c3_sched_publication_source_t verify[C3_ISO_SCHED_CAPACITY];
 uint8_t roots[20];
 /* Explicit opt-in for separately qualified saved-MIE task entries. */
 bool allow_task_excluded;
 bool busy,uncertain;
} c3_sched_publication_native_t;
/* Default-OFF TASK-only driver binding; read/write callbacks are ISR-only by default.
 * Requires independent actual handover and
 * serialized ISR/MIE=0 entry. No table patches, hook installation or activation.
 * Read outputs are staging scratch and may change on failure. Write performs
 * only verified root/list-link/geometry stores after all comparisons, and
 * latches uncertainty after an unconfirmed write; it never rolls back. */
bool c3_sched_publication_native_bind(c3_sched_publication_native_t *,c3_sched_publication_driver_t *);

/* allow_task_excluded additionally requires SCHED_EXCLUDED_TASK_ENTRY and a
 * task-qualified context verifier. It only broadens this publication driver's
 * context gate, not callback/clock/timer execution. No blocking/yield while MIE=0. */
