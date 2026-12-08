#pragma once
#include "c3_sched_route_handoff.h"
#include "c3_sched_engine.h"
#include "c3_sched_alarm_service.h"
#include "c3_sched_entry_bootstrap.h"
#include "c3_sched_timer_readback.h"
typedef struct {
 c3_sched_timer_quiescence_t quiescence[2]; /* HS, HUS */
 c3_sched_alarm_readback_t hs;
 c3_sched_timer_readback_t hus;
} c3_sched_route_timer_evidence_t;

typedef struct {
 void *context,*bindings_context;
 c3_sched_entry_bootstrap_t *bootstrap;
 c3_sched_engine_t *engine;
 bool (*qualify)(void *,c3_sched_route_stage_t,const c3_sched_engine_t *,uint32_t);
 bool (*qualify_rom_hook)(void *,c3_sched_route_stage_t,uint32_t);
 bool (*timer_evidence)(void *,bool,c3_sched_route_timer_evidence_t *);
 bool (*prepare_bindings)(void *,c3_sched_engine_t *,uint32_t);
} c3_sched_route_native_providers_t;

typedef struct {
 c3_sched_route_handoff_t transaction;
 c3_sched_entry_catalog_t discovered;
 c3_sched_engine_t *engine;
 void *context;
 /* Independently qualified real native lifecycle/source provider. Must prove
  * before store: frozen bootstrap/binding feasibility (including hook profiles);
  * after activation: all38 actual bindings ready. Always prove source lifetime, no bypass
  * writers, controller awake/cache-on, frozen producers, disabled timers/sleep
  * mirrors, quiescent IRQs/programmer/callbacks, stable generation and safe
  * resume. This callback supplies proof, not a manufactured ready flag.
  * No default provider is supplied. It runs in task context with MIE cleared;
  * it must not block, allocate, log or enable interrupts. */
 bool (*qualify)(void *,c3_sched_route_stage_t,const c3_sched_engine_t *,uint32_t);
 /* Required for the ROM profile. Prove that no reachable retained producer
  * or replacement entry can call the preserved zero-filled hook. Same
  * context and exclusion contract as qualify(). */
 bool (*qualify_rom_hook)(void *,c3_sched_route_stage_t,uint32_t);
 /* Collect independent timer and lifecycle evidence under the same freeze.
  * replacement_live is true while the verified replacement table is live.
  * It is false before install and after verified stock restoration. The installer
  * derives disabled flags from the two raw readbacks. */
 bool (*timer_evidence)(void *,bool replacement_live,c3_sched_route_timer_evidence_t *);
 /* Prepare epoch-dependent service contexts after both timer owners commit.
  * The installer then validates and binds the permanent bootstrap contexts.
  * The callback must keep producers frozen and interrupts excluded. */
 bool (*prepare_bindings)(void *,c3_sched_engine_t *,uint32_t);
 void *bindings_context;
 c3_sched_entry_bootstrap_t *bootstrap;
 c3_sched_route_native_providers_t prepared_providers;
 c3_sched_timer_owner_t staged_timers[2];
 c3_sched_timer_ticket_t timer_tickets[2];
 c3_sched_timer_quiescence_t retirement_proof[2];
 uint32_t hs_epoch,hus_epoch;
 uintptr_t modules;
 bool prepared,store_attempted,activated,uncertain;
 bool timers_staged,timers_transferred;
 bool bindings_prepare_started,bindings_prepare_completed;
 bool retiring,restore_attempted;
} c3_sched_route_handoff_native_t;
/* Default OFF. Explicit task preparation; no route publication/native call.
 * s, engine, baseline, catalogs and bundle must be permanently preallocated
 * disjoint DRAM. Actual discovered targets must exactly match replacement.
 * Scratch/discovered may change on refusal; no private bindings are created.
 * Model storage must be idle; both timers must be native-owned.
 * Actual quiescence is independent proof.
 * Does not itself transfer ownership or create/arm private entry bindings. */
bool c3_sched_route_handoff_native_prepare(c3_sched_route_handoff_native_t *,
 const c3_sched_route_image_t *baseline,uint32_t original_table,
 const c3_sched_entry_catalog_t *expected,const c3_sched_entry_catalog_t *replacement,
 const c3_sched_route_bundle_t *);
/* Explicit normal-task cache-on installer. Saves/clears MIE, revalidates full
 * native image + mandatory external proof, publishes one aligned32-bit pointer
 * store to the already recovered r_ip_funcs_p cell, fences and reads back.
 * Clean pre-store refusal restores MIE. A verified early abort restores
 * the stock image before returning false. Other unconfirmed stores trap with
 * MIE clear and latch uncertainty. Success pins
 * old/new storage and restores only incoming MIE. Does not release producer
 * freeze, register a reset/wake hook or provide whole-controller takeover.
 * No player caller. OFF refuses without touching state. */
bool c3_sched_route_handoff_native_install(c3_sched_route_handoff_native_t *);

/* Retire a confirmed install under caller-held producer exclusion. Qualify
 * must support BEFORE_RETIRE and AFTER_RESTORE and keep the same freeze until
 * return. Any unconfirmed change traps with MIE clear. Default OFF. */
bool c3_sched_route_handoff_native_retire(c3_sched_route_handoff_native_t *);

/* Read-only gate immediately before stock disable. Lifecycle caller serializes
 * controller disable/deinit and all route writers through the following call.
 * Requires task context with MIE enabled because stock shutdown waits for the
 * controller task. Does not call shutdown or manufacture producer exclusion. */
bool c3_sched_route_handoff_native_can_disable(c3_sched_route_handoff_native_t *);
