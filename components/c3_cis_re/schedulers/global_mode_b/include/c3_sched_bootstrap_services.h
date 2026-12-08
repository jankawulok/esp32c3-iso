#pragma once
#include "c3_sched_route_handoff_native.h"
#include "c3_sched_publication_native.h"
#include "c3_sched_rt_timers.h"

/* Permanent DRAM storage. Callers initialize evidence and verifier fields,
 * then wire the entry contexts to these objects before handoff preflight.
 * The route installer provides exclusion and commits both timer owners
 * before calling this service preparation callback. */
typedef struct {
 const c3_sched_entry_bootstrap_t *entries;
 c3_sched_clock_routes_t clock_routes;
 uint8_t arbiter_roots[C3_SCHED_PUBLICATION_ROOT_BYTES];
 c3_sched_aux_image_t auxiliary_image;
 void *capture_context;
 bool (*verify_capture)(void *,const c3_sched_program_capture_binding_t *);
 /* Independently checks the captured publication images against live state
  * under the same freeze. Called before import and after driver setup. */
 bool (*verify_images)(void *,const uint8_t [C3_SCHED_PUBLICATION_ROOT_BYTES],
                       const c3_sched_aux_image_t *);
 c3_sched_rt_clock_t clock;
 c3_sched_rt_timers_t timers;
 c3_sched_alarm_service_t hs;
 c3_sched_timer_service_t hus;
 c3_sched_program_capture_t capture;
 c3_sched_publication_native_t publication_native;
 c3_sched_aux_native_t auxiliary_native;
 c3_sched_publication_t publication;
 c3_sched_aux_publication_t auxiliary;
 c3_sched_publication_driver_t publication_driver;
 c3_sched_aux_driver_t auxiliary_driver;
 bool attempted,complete;
} c3_sched_bootstrap_services_t;

/* Check the permanent service storage and adapter links before publication.
 * Requires task context. This does not bind drivers or qualify callbacks. */
bool c3_sched_bootstrap_services_shape_valid(const c3_sched_bootstrap_services_t *);

/* Handoff prepare_bindings callback. One shot after ownership commit. A
 * failed preparation retains state for diagnosis and denies activation. */
bool c3_sched_bootstrap_services_prepare(void *,c3_sched_engine_t *,uint32_t generation);

/* Shared handoff context adapter. The verifier independently proves both
 * epochs and the continuous freeze across the surrounding route transaction.
 * Hardware timer-disabled flags are supplied by native readback, not verifier. */
typedef struct {
 const c3_sched_engine_t *engine;
 void *context;
 bool (*verify)(void *,bool after_publication,c3_sched_timer_quiescence_t [2]);
} c3_sched_bootstrap_timer_source_t;

/* Use from timer_evidence directly or delegate from a larger lifecycle context.
 * Accepts a matching pair of stable owners. The route may already be restored
 * while the component still owns both timers during retirement. The caller
 * verifies ownership for its phase. Requires timer MMIO readback. Refusal
 * preserves output. */
bool c3_sched_bootstrap_timer_capture(void *,bool,c3_sched_route_timer_evidence_t *);
