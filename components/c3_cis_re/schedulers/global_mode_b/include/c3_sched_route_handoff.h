#pragma once
#include "c3_sched_route_bundle.h"

typedef enum {C3_ROUTE_BEFORE_READ=1,C3_ROUTE_BEFORE_STORE,C3_ROUTE_AFTER_STORE,
 C3_ROUTE_BEFORE_RETIRE,C3_ROUTE_AFTER_RESTORE,
 C3_ROUTE_BEFORE_ABORT,C3_ROUTE_AFTER_ABORT} c3_sched_route_stage_t;
typedef enum {C3_ROUTE_NEW=0,C3_ROUTE_READY,C3_ROUTE_INSTALLED,C3_ROUTE_UNCERTAIN,C3_ROUTE_RETIRED} c3_sched_route_state_t;
typedef enum {C3_ROUTE_REFUSED=0,C3_ROUTE_CONFIRMED,C3_ROUTE_UNCONFIRMED} c3_sched_route_result_t;
/* Internal component driver, NOT a recovered controller ABI. Run is already
 * under independently established exclusion; this service never acquires or
 * releases it. qualify must prove actual producer/IRQ/callback/timer quiescence,
 * binding feasibility before publication/readiness after activation, immutable
 * persistent inputs, reset generation and safe
 * post-store resume, including writers not masked by ordinary IRQ exclusion.
 * Address/flag equality alone does not prove any of those facts.
 * read obtains current raw32 table pointer AND all633 words. publish compares
 * the expected pointer and performs a single aligned publication under that
 * exclusion. false may mean a store occurred: it is always unconfirmed. */
typedef struct {
 void *context;
 bool (*qualify)(void *,c3_sched_route_stage_t,uint32_t generation);
 bool (*read)(void *,uint32_t *table,c3_sched_route_image_t *);
 bool (*publish)(void *,uint32_t expected,uint32_t replacement);
 /* Only AFTER the new pointer and all words have been read back. Completes
  * independently proven timer-owner transfer and binds/arms the actual entry
  * services while producers remain frozen. Explicit no-op is possible only for
  * an independently proven already-owned binding. Partial failure is sticky;
  * no callback/producer is allowed to run through the new table before this. */
 bool (*activate)(void *,uint32_t generation);
} c3_sched_route_handoff_driver_t;
typedef struct {
 const c3_sched_route_image_t *baseline;
 const c3_sched_entry_catalog_t *expected,*replacement;
 const c3_sched_route_bundle_t *bundle;
 uint32_t original_table,replacement_table,generation;
 c3_sched_route_handoff_driver_t driver;
 bool preserve_rom_hook; /* Explicit structural profile. The driver still qualifies activation. */
} c3_sched_route_handoff_config_t;
typedef struct {
 c3_sched_route_handoff_config_t config;
 c3_sched_route_image_t observed; /* fixed scratch, never retained by driver */
 uint32_t observed_table;
 c3_sched_route_state_t state;
 bool busy,install_abort_pending;
} c3_sched_route_handoff_t;
/* Fresh zero-initialized preallocated storage; task preparation only. Failure
 * preserves state. Stores references, not copies: inputs remain immutable and
 * retained through installed/uncertain lifetime. Calls no driver. */
bool c3_sched_route_handoff_prepare(c3_sched_route_handoff_t *,const c3_sched_route_handoff_config_t *);
/* Refusal before publish invokes no store and can be retried under fresh proof.
 * Publish is attempted at most once. Every post-attempt failure is sticky
 * UNCONFIRMED, with no rollback/release/uninstall/retry. Native wrapper must stop
 * without resuming producers in that case. CONFIRMED also pins both tables;
 * reset/wake/retirement require a separate proven protocol. No heap/logging. */
c3_sched_route_result_t c3_sched_route_handoff_run(c3_sched_route_handoff_t *);

/* Retire a confirmed installation under independently enforced exclusion.
 * deactivate must drain replacement work and return timer/callback ownership.
 * After it is attempted, any failure is sticky and teardown remains blocked.
 * CONFIRMED requires the full stock table readback and fresh teardown proof.
 * A repeated retirement is refused without invoking the driver. */
c3_sched_route_result_t c3_sched_route_handoff_retire(
 c3_sched_route_handoff_t *,bool (*deactivate)(void *,uint32_t generation));

/* Recover an unconfirmed install only if the driver proves activation had
 * no ownership side effects and the original exclusion still holds. */
c3_sched_route_result_t c3_sched_route_handoff_abort_install(c3_sched_route_handoff_t *);
