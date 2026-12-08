#pragma once
#include "c3_sched_engine.h"
/* Component work bits, NOT hardware IRQ masks. Task/serialized core only;
 * no atomics, interrupt masking, MMIO, native ack or ISR route installation. */
enum {C3_DISPATCH_HS=1u,C3_DISPATCH_HUS=2u,C3_DISPATCH_SW=4u,C3_DISPATCH_ALL=7u};
typedef struct {uint32_t generation,hs_epoch,hus_epoch;} c3_sched_dispatch_ticket_t;
typedef struct {
 c3_sched_dispatch_ticket_t ticket;
 uint8_t pending,rearm;
 bool running,uncertain,kick_pending;
 uint32_t kick_serial;
} c3_sched_dispatch_t;
typedef struct {
 c3_sched_engine_result_t hs,hus,sw;
 uint8_t attempted,pending,rearm,blocked;
 bool kick_check_required,fault;
 uint32_t kick_serial;
} c3_sched_dispatch_result_t;
/* Fresh, exclusive storage only. Requires component ownership of both timers.
 * Does not clear or transfer an existing native interrupt/dispatcher. */
bool c3_sched_dispatch_init(c3_sched_dispatch_t *,const c3_sched_engine_t *,c3_sched_dispatch_ticket_t *);
/* Caller serializes ALL access, including this call. Permitted from a supplied
 * driver callback while run is busy, so same-source work is retained. Not safe
 * for an unmasked concurrent interrupt or another task. Stale tickets refuse. */
bool c3_sched_dispatch_post(c3_sched_dispatch_t *,const c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,uint8_t sources);
/* One bounded pass: at most one engine step per initially pending source, in
 * native HS -> HUS -> SW order. Budget1..3 limits attempts. Reentry/timer busy
 * preserves all pending bits and invokes nothing. Bits clear BEFORE each step;
 * callback-posted/continued work remains for a later pass. Unknown engine/epoch
 * changes stop the pass and latch uncertainty. No retry/reset after uncertainty.
 *
 * rearm reports persistent timer intents. apply_timers uses fresh engine state
 * and separately bound timer services to confirm them before clearing. kick_check_required says
 * native post-start kick handling is still owed; this core does NOT execute it.
 * A STARTED step ends the pass. Further run/apply calls refuse while the
 * persistent kick_pending flag is held; posts still retain arriving work.
 * Returned work is NOT a native IRQ ack, completion or safe handover receipt.
 * No callback/ISR may allocate this state or the engine on its stack. */
bool c3_sched_dispatch_run(c3_sched_dispatch_t *,c3_sched_engine_t *,
 const c3_sched_engine_driver_t *,uint8_t prog_delay,unsigned budget,c3_sched_dispatch_result_t *);
/* Decode only known scheduler bits from a caller-captured r_rwip_isr input.
 * Preserve all other bits for native handlers. No live register read/ack. */
bool c3_sched_dispatch_decode_irq(uint32_t raw,uint8_t *sources,uint32_t *unhandled);

typedef struct {
 c3_sched_timer_command_result_t hs,hus;
 uint8_t confirmed,blocked;
 bool fault;
} c3_sched_dispatch_timers_t;
/* Persistent timer intents clear only after the engine's bound service confirms
 * its write/readback. Refused/busy services retain intent. Posts during a setter
 * retain new work; dispatch cannot reenter that setter. Unknown stops the owner.
 * Null service is allowed only as "not supplied": its intent remains blocked.
 * Serialized/task-only. No service is supplied or called by default. */
bool c3_sched_dispatch_apply_timers(c3_sched_dispatch_t *,c3_sched_engine_t *,
 const c3_sched_alarm_service_t *,const c3_sched_timer_service_t *,uint8_t prog_delay,
 c3_sched_dispatch_timers_t *);

/* Complete ONLY after independently qualified native post-start inspection and
 * any required clear/skip handling, including exact programmer retirement
 * receipts. This acknowledges the caller's completed work; it neither performs
 * nor authenticates that work. Exact ticket/serial prevent stale completion.
 * Does not retire descriptors or clear uncertainty. Serialized use only. */
bool c3_sched_dispatch_start_complete(c3_sched_dispatch_t *,const c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,uint32_t serial);

/* Non-mutating form of start_complete's component-state preconditions. Does
 * not inspect native kick state or authorize a completion by itself. */
bool c3_sched_dispatch_start_pending_matches(const c3_sched_dispatch_t *,const c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,uint32_t serial);
