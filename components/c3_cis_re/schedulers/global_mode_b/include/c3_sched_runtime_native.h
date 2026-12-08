#pragma once
#include "c3_sched_runtime.h"
#include "c3_sched_engine_native.h"
#include "c3_sched_entry.h"
typedef struct {
 c3_sched_engine_native_t *callbacks;
 c3_sched_finish_t *finish;
 const c3_sched_finish_native_io_t *finish_io;
 const c3_sched_alarm_service_t *hs;
 const c3_sched_timer_service_t *hus;
 void *context;
 /* Current COMPLETE native route ownership, awake/source exclusion, controller
  * reset generation and producer coverage. Must work during task preparation
  * and in qualified ISR context; neither address equality nor this flag alone
  * proves the contract. Every transitive callee/data needs cache qualification. */
 bool (*verify_context)(void *);
 void *finish_observer_context;
 unsigned (*finish_observer_begin)(void *context,c3_sched_finish_kind_t kind);
 void (*finish_observer_end)(void *context,c3_sched_finish_kind_t kind,
                             unsigned token,c3_sched_finish_result_t result);
 c3_sched_engine_driver_t driver;
 c3_sched_runtime_t runtime;
 uint8_t prog_delay;
 bool initialized,armed,disarming,uncertain,retired;
} c3_sched_runtime_native_t;
typedef struct {c3_sched_entry_targets_t dispatch;uint32_t end,skip;} c3_sched_runtime_native_targets_t;
enum {C3_RUNTIME_IP_HS=0x710,C3_RUNTIME_IP_HUS=0x6a8,C3_RUNTIME_IP_SW=0x6bc,
 C3_RUNTIME_IP_END=0x6c0,C3_RUNTIME_IP_END_HANDLER=0x904,C3_RUNTIME_IP_SKIP=0x6d0};
/* Default-OFF TASK preparation. Binds known services and initializes runtime;
 * requires independent actual timer/route handover and source qualifications.
 * Does not patch native tables or take ownership by itself. */
bool c3_sched_runtime_native_prepare(c3_sched_runtime_native_t *);
/* TASK-only target discovery before handover, so a frozen installer can stage
 * routes before completing timer-owner transfer and preparing the runtime.
 * Discovery alone neither arms these thunks nor authorizes their installation.
 * END routes are IP+6c0/+904, SKIP+6d0; +6d4 is TX and must stay native. */
/* Dispatch only through the installed replacement END or SKIP service. */
bool c3_sched_runtime_native_finish_dispatch(c3_sched_finish_kind_t kind);
/* Bounded recovery of already terminal, component-owned slots.
 * Other hardware states require separate qualification. */
bool c3_sched_runtime_native_reconcile(void);
bool c3_sched_runtime_native_targets(c3_sched_runtime_native_targets_t *);
/* Explicit TASK arm of one permanent/preallocated runtime and mailbox, returning
 * compatible no-input dispatch/end/skip thunks. This only publishes the private
 * global binding; caller must separately install and verify all native routes.
 * No speculative unarm/free while native references might exist. */
bool c3_sched_runtime_native_arm(c3_sched_runtime_native_t *,c3_sched_runtime_native_targets_t *);
/* Task-only, MIE already clear. Caller holds producer exclusion, including
 * any source that can call a runtime thunk directly, until routes are restored.
 * Requires an empty runtime and mailbox with matching owner epochs. A retired
 * binding is one-shot and its storage stays pinned until route readback. */
bool c3_sched_runtime_native_disarm(c3_sched_runtime_native_t *,
 const c3_sched_timer_quiescence_t *hs,const c3_sched_timer_quiescence_t *hus);
/* Installed native thunks stop on invalid/unconfirmed ownership instead of
 * silently returning to controller callers. Validated owners latch faults.
 * The explicit component API below still returns its documented result. */
/* Explicit ISR/MIE=0 bounded invocation; no default/player caller. */
c3_sched_runtime_result_t c3_sched_runtime_native_run(c3_sched_runtime_native_t *,unsigned budget);
