#pragma once
#include "c3_sched_remove_service.h"
#include "c3_sched_rt_clock.h"
#include "c3_sched_publication.h"
#include "c3_sched_aux_publication.h"
typedef struct {
 c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 c3_sched_publication_t *arbiter;
 const c3_sched_publication_driver_t *arbiter_driver;
 c3_sched_aux_publication_t *aux;
 const c3_sched_aux_driver_t *aux_driver;
 const c3_sched_timer_service_t *timer;
 void *context;
 /* Independent complete routes/producer lifetime/reset/awake/context proof.
  * Must allow only the qualified nesting with native LLD/slice callbacks. */
 bool (*verify_context)(void *,const c3_sched_engine_t *);
 c3_sched_remove_service_t service;
 c3_iso_timer_target_t confirmed;
 uint8_t prog_delay;
 bool allow_task_excluded,bound,timer_entry_busy,uncertain,retired;
} c3_sched_remove_native_t;
/* Default OFF TASK-only discovery/bind; returned target implements IP+6b8's
 * recovered a0=node,a1=raw mode, a0=raw0/2 contract. No native declaration/cast.
 * Binding supplies a permanent private singleton, NOT native table takeover.
 * Entry saves/restores MIE; default ISR-only, opt-in excluded task mode also
 * needs task-capable publication/timer drivers and qualified verifier.
 *
 * Untranslated/uncertain entry TRAPS after latching trustworthy owner faults,
 * rather than returning an invented native status that could permit reuse.
 * This is an unqualified diagnostic path, not installed by the player. Stop and
 * analyze any trap before further native testing. No unbind/reset/forced reuse.
 * Caller-owned output must not alias native tables/globals. OFF preserves output. */
/* UINT32_MAX means the replacement route is unavailable. No ROM fallback. */
uint32_t c3_sched_remove_native_dispatch(uint32_t node, uint32_t mode);
bool c3_sched_remove_native_target(uint32_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_remove_native_release(c3_sched_remove_native_t *);
bool c3_sched_remove_native_bind(c3_sched_remove_native_t *,uint32_t *);

/* Shared fixed arbiter-owner services for insertion composition. bound is TASK
 * validation only; ready/publish/rearm keep the same excluded-context/source
 * gates. They install no routes and are not native function ABIs. OFF refuses. */
bool c3_sched_remove_native_bound(const c3_sched_remove_native_t *);
bool c3_sched_remove_native_ready(c3_sched_remove_native_t *);
bool c3_sched_remove_native_publish(c3_sched_remove_native_t *);
bool c3_sched_remove_native_rearm(c3_sched_remove_native_t *);

/* IP+6b4 no-input timer-programming entry. Shares actual bound HUS service and
 * publication ownership; no native status is invented. OFF preserves output. */
bool c3_sched_arb_timer_native_target(uint32_t *);
