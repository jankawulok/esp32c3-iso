#pragma once
#include "c3_sched_events.h"
#include "c3_sched_native_event.h"
#include "c3_iso_arbiter_shadow.h"
/* Serialized OFFLINE transaction adapter. Scratch is caller-preallocated,
 * disjoint storage; no native calls, callback dispatch or hardware permission.
 * One arbiter-active event plus retained programmer-owned events is supported;
 * cancellation callback dispatch is separate. */
typedef struct {
 c3_sched_events_t events;c3_iso_shadow_calendar_t calendar;
 c3_iso_shadow_node_t retained_programs[C3_ISO_SCHED_CAPACITY];
 uint8_t retained_count;
} c3_sched_bridge_t;
bool c3_sched_bridge_init(c3_sched_bridge_t *,uint32_t generation);
bool c3_sched_bridge_admit(c3_sched_bridge_t *,c3_sched_family_t,uintptr_t cookie,
 const c3_iso_sched_request_t *,uint8_t mode,uint32_t latest_coarse,
 uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
 c3_sched_key_t *,c3_sched_bridge_t *workspace);
/* Cancellation receipt for FIFO head only, after external callback completion.
 * Releases modeled arbiter ownership and record together, or neither. */
bool c3_sched_bridge_cancel_ack(c3_sched_bridge_t *,c3_sched_key_t,
 c3_sched_bridge_t *workspace);

/* DUE-head handoff acquires callback ownership; output unchanged on refusal. */
bool c3_sched_bridge_prepare(c3_sched_bridge_t *,uint32_t now_coarse,
 uint32_t now_fine,uint8_t prog_delay,c3_sched_key_t *,c3_sched_bridge_t *workspace);
/* Native env+8 overwrite transition, staged in component state only. A DUE
 * head can replace the previous arbiter-active reference after its callback
 * returned. The previous programmer lease is retained independently. WAIT,
 * LATE, callback-in-progress and unknown ownership preserve the whole target.
 * Pending deferred work may coexist; an open cancellation pass still refuses.
 * No native active pointer or list is written. */
bool c3_sched_bridge_prepare_next(c3_sched_bridge_t *,uint32_t now_coarse,
 uint32_t now_fine,uint8_t prog_delay,c3_sched_key_t *,c3_sched_bridge_t *workspace);
typedef enum {
 C3_SCHED_START_NONE=1,C3_SCHED_START_CONFIRMED,C3_SCHED_START_UNKNOWN,
 C3_SCHED_ARBITER_REMOVED,C3_SCHED_PROGRAM_RETIRED
} c3_sched_receipt_t;
/* Independently observed receipts, not inferred completion bits. UNKNOWN is
 * sticky: later receipts cannot establish safe reuse. No native operations. */
bool c3_sched_bridge_receipt(c3_sched_bridge_t *,c3_sched_key_t,
 c3_sched_receipt_t,c3_sched_bridge_t *workspace);

typedef enum {
 C3_SCHED_CANCEL_BEGIN=1,C3_SCHED_CANCEL_TAKE,C3_SCHED_CANCEL_COMPLETE,C3_SCHED_CANCEL_END
} c3_sched_cancel_action_t;
/* Offline bounded callback pass: TAKE transfers arbiter -> callback ownership;
 * COMPLETE requires exact identity. Work appended during the pass is deferred
 * to another pass. An active event whose start callback returned is preserved.
 * Start-callback-in-progress and uncertainty refuse. No actual callback is invoked.
 * key used for COMPLETE only,
 * out required/written for TAKE only; all other outputs remain untouched. */
bool c3_sched_bridge_cancel_dispatch(c3_sched_bridge_t *,c3_sched_cancel_action_t,
 c3_sched_key_t key,c3_sched_key_t *out,c3_sched_bridge_t *workspace);
/* Complete model-side management surface: cancellation retains identity until
 * dispatch acknowledgment; generation advance requires an entirely idle model. */
bool c3_sched_bridge_cancel(c3_sched_bridge_t *,c3_sched_key_t,c3_sched_bridge_t *workspace);
bool c3_sched_bridge_next_generation(c3_sched_bridge_t *,uint32_t,c3_sched_bridge_t *workspace);
bool c3_sched_bridge_timer(const c3_sched_bridge_t *,uint32_t now_coarse,
 uint32_t now_fine,uint8_t prog_delay,c3_iso_shadow_timer_plan_t *);
/* Borrow-free lookup for future producer adapters; output is a component copy. */
bool c3_sched_bridge_lookup(const c3_sched_bridge_t *,c3_sched_key_t,c3_sched_event_t *);
/* Task-only replay of the EXISTING single-RX capture format through the bridge.
 * This format lacks physical backing identity: no programmer-ledger or multiple
 * in-flight agreement is claimed. Insertion was not captured and is not compared.
 * Dedicated disjoint scratch/workspace; no native reads or mutations. */
c3_iso_shadow_comparison_t c3_sched_bridge_rx_replay(const c3_iso_shadow_rx_receipt_t *,
 c3_sched_bridge_t *scratch,c3_sched_bridge_t *workspace);

/* Explicit model transfer after confirmed arbiter removal: preserves programmer
 * ownership while freeing only the calendar's active position. Does NOT retire
 * a descriptor, certify backing reuse, or permit a physical radio overlap. */
bool c3_sched_bridge_detach_programmer(c3_sched_bridge_t *,c3_sched_key_t,
 c3_sched_bridge_t *workspace);

/* Native-style removal is distinct from cancellation notification. Component
 * result/arguments, NOT an undocumented callable ABI. Serialized offline use.
 * cookie=0 and nonzero mode on a non-active cookie yield raw_status=0 WITHOUT
 * retirement proof. Mode0 unlinks pending/deferred entries without callback;
 * absent entries yield2. Active removal releases only arbiter ownership, even
 * during its start callback. Programmer/callback/unknown leases stay retained.
 * Refuses deferred-list mutation during a cancellation pass (native reentrant
 * pass-count behavior is not implemented). False preserves bridge and output.
 * timer_rearm is an intent after pending-head removal, never a native write. */
typedef enum {
 C3_SCHED_REMOVE_NONE=0,C3_SCHED_REMOVE_ACTIVE,
 C3_SCHED_REMOVE_PENDING,C3_SCHED_REMOVE_DEFERRED
} c3_sched_remove_place_t;
typedef struct {
 c3_sched_key_t key;
 c3_sched_remove_place_t place;
 uint8_t raw_status;
 bool timer_rearm;
} c3_sched_remove_result_t;
bool c3_sched_bridge_remove(c3_sched_bridge_t *,uint32_t generation,
 uintptr_t cookie,uint32_t mode,c3_sched_remove_result_t *,c3_sched_bridge_t *workspace);

/* Native cancellation callbacks can reinsert their own node before returning.
 * Retain predecessor callback identity and admit a separate immutable successor
 * with the same producer cookie/family. Only the current cancellation callback,
 * with no arbiter/programmer ownership, can do this. Not a physical backing
 * lease or callback execution API; native pointers are not dereferenced. */
bool c3_sched_bridge_admit_successor(c3_sched_bridge_t *,c3_sched_key_t predecessor,
 const c3_iso_sched_request_t *,uint8_t mode,uint32_t latest_coarse,
 uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
 c3_sched_key_t *,c3_sched_bridge_t *workspace);

/* Adapter result retained by the future native owner in its fixed record pool.
 * Submitted native-prefix values and effective scheduling geometry are separate:
 * native shift/retry writeback is NOT performed. Raw callback addresses are data,
 * never called/cast here. This is a component result, not a native node layout. */
typedef struct {
 c3_sched_key_t key;
 uintptr_t producer_cookie;
 c3_sched_family_t family;
 c3_sched_native_event_t submitted;
 c3_iso_sched_request_t effective;
} c3_sched_native_admission_t;
/* Admit a caller-stabilized native common-prefix snapshot through the same
 * transactional bridge. Mode comes only from verified options bits14..15;
 * latest-coarse and priority come from the decoded prefix. Family/cookie must
 * be independently established, never inferred from callback names/addresses.
 * predecessor.id=0 means ordinary admission; otherwise only the current
 * cancellation callback's same-family/cookie successor is accepted.
 * Caller retains the returned record until its exact event lifetime ends.
 * False preserves bridge/output; workspace may change. No native dereference,
 * writes, ISR routing, allocation, timer calls or callback execution. */
bool c3_sched_bridge_admit_native(c3_sched_bridge_t *,c3_sched_family_t,
 uintptr_t cookie,const void *stable_prefix,size_t,c3_sched_key_t predecessor,
 uint32_t now_coarse,uint32_t now_fine,uint8_t prog_delay,
 c3_sched_native_admission_t *,c3_sched_bridge_t *workspace);

/* Select a raw target only while this exact retained event owns its callback.
 * A zero target is valid native "no callback" data. This does not invoke a
 * function or establish callable ABI, code-range validity or native lifetime.
 * Admission must retain the original key/cookie/family/submitted fields above.
 * Its effective geometry must match the current registry: after a verified
 * retry, derive a local view from retained submission plus committed timing. */
typedef enum {C3_SCHED_CALLBACK_START=1,C3_SCHED_CALLBACK_CANCEL} c3_sched_callback_kind_t;
typedef struct {
 c3_sched_key_t key;
 uintptr_t producer_cookie;
 uint32_t target_raw;
} c3_sched_callback_selection_t;
bool c3_sched_bridge_callback_select(const c3_sched_bridge_t *,
 const c3_sched_native_admission_t *,c3_sched_callback_kind_t,
 c3_sched_callback_selection_t *);

/* Private consistency check, no native state access or ownership permission. */
bool c3_sched_bridge_valid(const c3_sched_bridge_t *);

/* Private staging only; caller must hold an exact frame-completion scope.
 * Predecessor must retain PROGRAMMER only. No backing reuse/native call. */
bool c3_sched_bridge_admit_frame_native(c3_sched_bridge_t *,c3_sched_family_t,
 uintptr_t,const void *,size_t,c3_sched_key_t,uint32_t,uint32_t,uint8_t,
 c3_sched_native_admission_t *,c3_sched_bridge_t *);
