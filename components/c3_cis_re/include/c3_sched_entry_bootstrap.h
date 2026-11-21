#pragma once
#include "c3_sched_entry_catalog.h"
#include "c3_sched_runtime_native.h"
#include "c3_sched_insert_native.h"
#include "c3_sched_slice_entry_native.h"
#include "c3_sched_plan_entry_native.h"
#include "c3_sched_alarm_entry_native.h"
#include "c3_sched_init_entry.h"
#include "c3_sched_program_guard.h"

typedef enum {
 C3_BOOTSTRAP_NONE=0,
 C3_BOOTSTRAP_REMOVE,
 C3_BOOTSTRAP_INSERT,
 C3_BOOTSTRAP_SLICE,
 C3_BOOTSTRAP_PLAN,
 C3_BOOTSTRAP_ALARM,
 C3_BOOTSTRAP_INIT,
 C3_BOOTSTRAP_PROGRAM,
 C3_BOOTSTRAP_RUNTIME_PREPARE,
 C3_BOOTSTRAP_RUNTIME_ARM
} c3_sched_bootstrap_step_t;

/* Permanent contexts initialized by the lifecycle provider. The context may
 * embed this object and delegate to these functions from its handoff callbacks.
 * Preflight checks identity and profile admission before pointer publication.
 * Activation is one-shot and requires paired timer transfer and route readback
 * under the caller's producer freeze. A failed bind keeps earlier bindings. */
typedef struct {
 const c3_sched_entry_catalog_t *expected;
 c3_sched_runtime_native_t *runtime;
 c3_sched_remove_native_t *remove;
 c3_sched_insert_native_t *insert;
 c3_sched_slice_entry_native_t *slice;
 c3_sched_plan_entry_native_t *plan;
 c3_sched_alarm_entry_native_t *alarm;
 c3_sched_init_entry_native_t *init;
 c3_sched_program_guard_t *program;
 /* A failed operation may have changed state. Only operations before
  * step_started are known to have returned success when these differ. */
 c3_sched_bootstrap_step_t step_started,step_completed;
 c3_sched_bootstrap_step_t release_started,release_completed;
 bool preserve_rom_hook; /* Select only after qualifying indirect hook reachability. */
 bool attempted,complete;
} c3_sched_entry_bootstrap_t;

bool c3_sched_entry_bootstrap_preflight(const c3_sched_entry_bootstrap_t *,
 const c3_sched_engine_t *, const c3_sched_entry_catalog_t *replacement);
bool c3_sched_entry_bootstrap_activate(void *,c3_sched_engine_t *,uint32_t generation);

/* Release a fully activated bootstrap in reverse order while producers are
 * frozen and MIE is clear. A partial release is terminal for this binding.
 * Caller retains both route images and commits timer return separately. */
bool c3_sched_entry_bootstrap_release(c3_sched_entry_bootstrap_t *,c3_sched_engine_t *,
 const c3_sched_timer_quiescence_t proof[2]);
