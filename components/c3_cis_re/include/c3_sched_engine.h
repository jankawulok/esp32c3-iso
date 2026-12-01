#pragma once
#include "c3_sched_bridge.h"
#include "c3_sched_programmer.h"
#include "c3_sched_alarm.h"
#include "c3_sched_plan.h"
#include "c3_sched_slice.h"
#include "c3_sched_timer_service.h"
#include "c3_sched_alarm_service.h"
#include "c3_sched_retry.h"
/* Unified task/offline owner. These are component data/driver signatures, NOT
 * native ABI or safe ISR entrypoints. No player or controller routes install it.
 * Keep engine and its scratch in preallocated storage, never a callback stack. */
typedef struct {
 bool used;
 c3_sched_native_admission_t admission; /* immutable original submission */
 c3_iso_sched_request_t current; /* changes only after a confirmed model retry */
 uint16_t retry_options;
} c3_sched_engine_record_t;
typedef struct {uint32_t generation,serial,hs_epoch,hus_epoch;unsigned slot;uint8_t status_raw;c3_sched_key_t key;} c3_sched_frame_ticket_t;
typedef struct {
 c3_sched_program_snapshot_t before;
 c3_sched_program_lease_t lease;
 c3_sched_frame_ticket_t ticket;
 uint32_t serial;bool live,successor;
} c3_sched_frame_scope_t;
typedef struct {
 c3_sched_frame_scope_t frame;
 /* Set before completion invocation, cleared only by exact programmer
  * retirement. Prevents duplicate callbacks while the physical slot is held. */
 uint16_t frame_claimed;
 c3_sched_bridge_t bridge,workspace;
 c3_sched_retry_workspace_t retry_workspace;
 c3_sched_retry_result_t retry_result;
 c3_sched_retry_metadata_t retry_metadata[C3_ISO_SCHED_CAPACITY];
 c3_sched_programmer_t programmer,program_workspace;
 c3_sched_engine_record_t records[C3_ISO_SCHED_CAPACITY];
 c3_sched_alarm_t alarms,alarm_workspace;c3_sched_plan_t plans;c3_sched_slice_t slices;
 c3_sched_timer_owner_t hus_owner,hs_owner;
 c3_sched_timer_command_t hus_command,hs_command;
 bool dispatch_busy,fault;
 uint32_t starts,cancellations,alarm_calls;
} c3_sched_engine_t;
typedef enum {C3_ENGINE_START=1,C3_ENGINE_CANCEL,C3_ENGINE_ALARM} c3_sched_engine_callback_t;
typedef struct {
 /* Distinct stable raw images captured around the exact callback. Exclusive
  * scope must be independently established; equal images alone do not exclude
  * push/pop ABA. A backing reference is separately proven, never slot+0. */
 bool scope_exclusive;
 const c3_sched_program_snapshot_t *before,*after;
 uintptr_t backing;
} c3_sched_engine_callback_receipt_t;
typedef struct {
 void *context;
 bool (*now)(void *,uint32_t *,uint32_t *);
 /* true means callback returned AND receipt filled. Does not itself prove
  * publication. Null targets are skipped by engine without native execution.
  * Driver may reenter admission/removal, but dispatch reentry is refused. */
 bool (*invoke)(void *,c3_sched_engine_callback_t,c3_sched_key_t,
                uint32_t target_raw,uintptr_t argument_raw,c3_sched_engine_callback_receipt_t *);
} c3_sched_engine_driver_t;
typedef enum {C3_ENGINE_REFUSED=-2,C3_ENGINE_FAULT=-1,C3_ENGINE_IDLE=0,
 C3_ENGINE_WAIT,C3_ENGINE_BUSY,C3_ENGINE_LATE,C3_ENGINE_STARTED,C3_ENGINE_CANCELED,C3_ENGINE_ALARM_CALLED} c3_sched_engine_result_t;
/* Fresh/quiescent init. Both timer owners start NATIVE. No route installation.
 * Actual handover must independently establish both COMPONENT owner epochs
 * before dispatch/admission; model booleans cannot prove native quiescence. */
bool c3_sched_engine_init(c3_sched_engine_t *,uint32_t generation,uint8_t slice_rows,uint16_t slice_max_hus);
bool c3_sched_engine_valid(const c3_sched_engine_t *);
/* Non-mutating full known queue/lease agreement; no source/exclusion proof. */
bool c3_sched_engine_program_matches(const c3_sched_engine_t *,const c3_sched_program_snapshot_t *);
/* Read-only identity check before policy/refusal writeback. Reject duplicate
 * queued/held cookies; allow only the exact supported callback/frame predecessor.
 * Does not prove physical lifetime, capacity, policy or native ownership. */
bool c3_sched_engine_admission_identity(const c3_sched_engine_t *,c3_sched_family_t,uintptr_t cookie);
bool c3_sched_engine_admit(c3_sched_engine_t *,c3_sched_family_t,uintptr_t cookie,
 const void *stable_prefix,size_t,uint32_t now_coarse,uint32_t now_fine,uint8_t delay,c3_sched_key_t *);
bool c3_sched_engine_remove(c3_sched_engine_t *,uintptr_t,uint32_t mode,c3_sched_remove_result_t *);
bool c3_sched_engine_cancel(c3_sched_engine_t *,c3_sched_key_t);
/* Adopt a controller in-place duration_min (+16..+19) update observed on a
 * live arbiter-owned ACL node (e.g., r_lld_con_evt_time_update). Preserves
 * calendar ordering/non-overlap invariants; refuses invalid or non-ACL nodes. */
bool c3_sched_engine_sync_acl_duration(c3_sched_engine_t *,c3_sched_key_t,uint32_t duration_hus);
/* Independent exact programmer-pop receipt. May drain KNOWN leases after fault;
 * fault remains sticky, uncertainty cannot be cleared by cleanup. */
bool c3_sched_engine_pop(c3_sched_engine_t *,c3_sched_program_lease_t,
 c3_queue_retirement_t before,c3_queue_retirement_t after);
/* Separate event/SW-cancel/HS-alarm entry semantics. At most ONE callback per
 * call; callers apply a bounded loop with a fresh time sample each iteration.
 * Successive steps may prepare a new head while older programmer leases remain
 * held. Native active-pointer/list publication and kick-delay execution remain
 * separate requirements; no ISR route installs this engine. */
c3_sched_engine_result_t c3_sched_engine_event_step(c3_sched_engine_t *,const c3_sched_engine_driver_t *,uint8_t delay);
c3_sched_engine_result_t c3_sched_engine_cancel_step(c3_sched_engine_t *,const c3_sched_engine_driver_t *);
c3_sched_engine_result_t c3_sched_engine_alarm_step(c3_sched_engine_t *,const c3_sched_engine_driver_t *);

/* Full raw pop observation, including sparse skipped slots. No foreign or
 * unobserved descriptor may be silently dropped; scope remains caller evidence. */
bool c3_sched_engine_pop_observed(c3_sched_engine_t *,const c3_sched_program_snapshot_t *,
 const c3_sched_program_snapshot_t *,bool scope_exclusive);
c3_sched_timer_command_result_t c3_sched_engine_program_hus(c3_sched_engine_t *,
 uint8_t prog_delay,const c3_sched_timer_service_t *,c3_iso_timer_target_t *);
c3_sched_timer_command_result_t c3_sched_engine_program_hs(c3_sched_engine_t *,
 const c3_sched_alarm_service_t *,uint32_t *);

/* Explicit serialized retry transaction. Does not execute native writeback or
 * request a software IRQ. Returns every aged deferred record, even on failure
 * to reinsert. Original producer snapshots stay immutable. Known START, alarm
 * or frame callback scopes may retry; cancellation-pass/unknown dispatch and
 * busy timer commands refuse. Caller owns disjoint result storage. */
c3_sched_retry_status_t c3_sched_engine_retry(c3_sched_engine_t *,c3_sched_key_t inserted,
 c3_sched_retry_evidence_t,c3_sched_retry_result_t *);

/* Apply a separately observed single native state6 skip retirement. Does not
 * call the skip ISR or synthesize completion from a kick-delay flag. */
bool c3_sched_engine_skip_observed(c3_sched_engine_t *,const c3_sched_program_snapshot_t *,
 const c3_sched_program_snapshot_t *,unsigned selected,uint16_t hardware_word,bool scope_exclusive);

/* Serialized model scope only, not native invocation or backing permission.
 * Only recovered completion status values0/1/4 are accepted; packet2/3 refuse.
 * Begin checks exact known lease and complete queue under independently proven
 * exclusive scope. Calls may remove arbiter/admit ONE same-cookie successor.
 * End requires exact ticket, callback return and unchanged programmer queue.
 * Old lease can retire only afterward through a separate pop/skip receipt.
 * Unknown return/queue/epoch latches fault and retains the scope/lease. */
/* One completion scope per held slot. Return closes scope but preserves its
 * completion claim; only an independently observed pop/skip clears that claim. */
bool c3_sched_engine_frame_begin(c3_sched_engine_t *,unsigned,c3_sched_program_lease_t,uint8_t status_raw,
 const c3_sched_program_snapshot_t *,bool,c3_sched_frame_ticket_t *);
bool c3_sched_engine_frame_end(c3_sched_engine_t *,c3_sched_frame_ticket_t,
 const c3_sched_program_snapshot_t *,bool returned);
