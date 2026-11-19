#pragma once
#include "c3_sched_events.h"
#include "c3_sched_timer_owner.h"
/* Component invocation description, NOT native function declaration or ABI.
 * Event/alarm arguments are node addresses; planner argument is raw uint16 tag.
 * Domain + key lets the caller's verifier distinguish independent namespaces. */
typedef enum {
 C3_NATIVE_CALLBACK_START=1,C3_NATIVE_CALLBACK_CANCEL,
 C3_NATIVE_CALLBACK_ALARM,C3_NATIVE_CALLBACK_PLAN_TAG
} c3_sched_callback_domain_t;
typedef struct {
 c3_sched_callback_domain_t domain;
 c3_sched_key_t key;
 uint32_t target_raw;
 uintptr_t argument_raw;
} c3_sched_callback_request_t;
typedef struct {
 const c3_sched_timer_owner_t *owner;
 uint32_t epoch;
 void *context;
 /* Required, read-only internal verifier. Must independently prove exact live
  * callback key/target/argument, controller initialized/awake, source lifetime,
  * serialization, native environment/entry context and task-call compatibility.
  * This callback/signature is ours; a true result cannot authenticate itself. */
 bool (*verify_context)(void *,const c3_sched_callback_request_t *);
} c3_sched_callback_native_gate_t;
/* One initially-zero command record per dispatcher. Caller keeps it exclusive;
 * in_call rejects reentry. Unknown state is sticky: never clear it to retry. */
typedef struct {uint32_t returned_calls;bool in_call,uncertain;} c3_sched_callback_native_state_t;
typedef enum {
 C3_NATIVE_CALLBACK_REFUSED=0,C3_NATIVE_CALLBACK_SKIPPED,
 C3_NATIVE_CALLBACK_RETURNED,C3_NATIVE_CALLBACK_UNCONFIRMED
} c3_sched_callback_native_result_t;
/* Pure shape validation only. Not executable-address/ownership/ABI proof. */
bool c3_sched_callback_request_valid(const c3_sched_callback_request_t *);
/* Match original native callback operands against a caller-copied stable prefix.
 * node_raw identifies the original node, not the snapshot's host address.
 * START/CANCEL: target+24/+32 and node argument; ALARM: target+8 and node;
 * PLAN_TAG: target+24 and uint16 tag+20. No live pointer dereference or invocation.
 * This does NOT authenticate key, lifetime, producer, wake state or ownership;
 * the caller must independently establish those and snapshot serialization. */
bool c3_sched_callback_request_matches_snapshot(
 const c3_sched_callback_request_t *,uint32_t node_raw,const void *,size_t);

/* Default OFF via C3_CIS_RE_SCHED_NATIVE_CALLBACK. Enabled path is task-only,
 * C3 ECO3+, component-owner epoch checked, and additionally requires the external
 * verifier above. It uses raw a0 + indirect jalr, ignoring return registers.
 * The seam itself does no native list/timer/context writes, IRQ masking, heap
 * or logging. Invoked native code can of course change controller state.
 * RETURNED means only that the machine call returned: caller MUST separately
 * observe programmer publication/retirement and complete callback ownership.
 * Changed owner epoch after return latches uncertain and reports UNCONFIRMED.
 * SKIPPED makes no native call (event/planner null target); null alarm refuses.
 * No native callback is assumed task-callable; IRQ/cache/IRAM context remains
 * unqualified. No player/default invocation or activation API is supplied. */
c3_sched_callback_native_result_t c3_sched_callback_native_invoke(
 c3_sched_callback_native_state_t *,const c3_sched_callback_native_gate_t *,
 const c3_sched_callback_request_t *);
#include "c3_sched_rt_clock.h"
/* Distinct default-OFF ISR/MIE-clear candidate. Same verified a0 convention,
 * no task fallback. Both owner bindings and exact gate owner/epoch must match;
 * verifier and target require IRAM/ROM. External source/lifetime/entry proofs
 * remain mandatory; RETURNED is not publication or completion evidence. */
c3_sched_callback_native_result_t c3_sched_callback_native_invoke_irq(
 c3_sched_callback_native_state_t *,const c3_sched_callback_native_gate_t *,
 const c3_sched_rt_clock_t *,const c3_sched_callback_request_t *);
