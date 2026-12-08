#pragma once
#include "c3_sched_engine.h"
/* Component request, NOT an undocumented function prototype. Native instruction
 * evidence supplies a0=queued coarse, a1=queued token, a2=completion status.
 * Packet callbacks (2/3) belong to a different lifecycle and are not accepted. */
typedef struct {
 c3_sched_frame_ticket_t ticket;
 uint32_t target_raw,coarse_raw,token_raw;
} c3_sched_frame_request_t;
typedef enum {
 C3_FRAME_REFUSED=0,C3_FRAME_RETURNED,C3_FRAME_UNCONFIRMED
} c3_sched_frame_result_t;
typedef struct {
 void *context;
 /* Serialized full software queue, independently established exclusive scope.
  * A true flag alone cannot establish native lifetime or exclude ABA. */
 bool (*capture)(void *,c3_sched_program_snapshot_t *,bool *exclusive);
 /* Our service signature, never cast directly to a native callback. */
 c3_sched_frame_result_t (*invoke)(void *,const c3_sched_frame_request_t *);
} c3_sched_frame_driver_t;
/* Preallocated exclusive command/scratch. Never clear uncertain to retry. */
typedef struct {
 c3_sched_program_snapshot_t before,after;
 c3_sched_frame_request_t request;
 c3_sched_program_lease_t lease;
 uint32_t completed,retired;
 bool in_call,uncertain,pending_retirement;
} c3_sched_frame_command_t;
/* Compare exact active scope, lease, timer epochs and copied queue. Does not
 * prove native source lifetime, function entry, sleep state or route handover. */
bool c3_sched_frame_request_matches(const c3_sched_engine_t *,
 const c3_sched_frame_request_t *);
/* Capture -> scope -> invocation -> capture -> exact scope close. Never pops,
 * clears or normalizes native queues. Lease retirement is a separate receipt.
 * Before scope opens, refusal preserves engine ownership. Once open, any
 * unconfirmed call/capture/return faults and retains the scope/lease. Null
 * callbacks refuse, matching the current non-null programmer-lease contract.
 * No route installs or automatically invokes this driver. */
c3_sched_frame_result_t c3_sched_frame_run(c3_sched_frame_command_t *,
 c3_sched_engine_t *,unsigned slot,uint8_t status_raw,const c3_sched_frame_driver_t *);
/* Exactly one retirement AFTER successful callback/scope close. `after` must
 * be independently captured immediately after native invalidation/count/header
 * retirement, before any other publication/retirement. hardware_word is the
 * selected pre-retirement control halfword (state6 for skip). Caller proves its
 * identity/time and exclusion; this helper does not read or write hardware.
 * A successful receipt releases just this lease/claim and reuses the command.
 * Unknown evidence faults and retains the lease/command; stale/no pending or
 * aliased input refuses without a mutation. Native callback return is never a
 * retirement receipt. A multi-entry aggregate image cannot release entries. */
c3_sched_frame_result_t c3_sched_frame_retire(c3_sched_frame_command_t *,
 c3_sched_engine_t *,const c3_sched_program_snapshot_t *after,
 uint16_t hardware_word,bool exclusive);
