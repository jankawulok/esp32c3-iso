#pragma once
#include "c3_sched_dispatch.h"
/* Private fixed mailbox, NOT controller layout. All core operations require
 * external serialization. The native shim supplies only mailbox serialization,
 * never serialization for arbitrary engine/dispatcher access. */
typedef struct {
 c3_sched_dispatch_ticket_t ticket;
 uint32_t pending,unexpected,armed,fault;
} c3_sched_entry_box_t;
bool c3_sched_entry_box_arm(c3_sched_entry_box_t *,c3_sched_dispatch_ticket_t);
bool c3_sched_entry_box_disarm(c3_sched_entry_box_t *,c3_sched_dispatch_ticket_t);
/* A valid unexpected entry is retained and faults the box. No silent drop.
 * This small operation is placed in IRAM on ESP targets; no engine/native call. */
bool c3_sched_entry_box_post(c3_sched_entry_box_t *,uint32_t sources);
bool c3_sched_entry_box_take(c3_sched_entry_box_t *,c3_sched_dispatch_ticket_t,uint32_t *sources);
/* Failed delivery after take: retain captured bits and latch terminal fault. */
bool c3_sched_entry_box_fail(c3_sched_entry_box_t *,c3_sched_dispatch_ticket_t,uint32_t sources);
typedef struct {uint32_t hs,hus,sw;} c3_sched_entry_targets_t;
/* Default OFF C3 ECO3+ shim. Enabled arm/disarm/peek/transfer are TASK ONLY;
 * entry targets are ordinary call/tail-call functions, not CPU vector handlers.
 * They only update a DRAM mailbox under a short saved/restored MIE mask.
 * No route is installed, no peripheral interrupt is acknowledged, no engine
 * callback executes, and no task wakeup is supplied. A future installer must
 * prove correct native entry routes/context, bounded service latency, quiescence,
 * timer/sleep ownership and actual IRQ/IRAM safety before publishing addresses.
 * Arm establishes mailbox identity only, NOT controller/route ownership.
 * All OFF operations return false and preserve caller outputs. No OFF entry
 * target/no-op stub address is exposed. Fault has no reset/force-clear API. */
bool c3_sched_entry_native_targets(c3_sched_entry_targets_t *);
bool c3_sched_entry_native_arm(c3_sched_dispatch_ticket_t);
bool c3_sched_entry_native_disarm(c3_sched_dispatch_ticket_t);
bool c3_sched_entry_native_peek(c3_sched_entry_box_t *);
/* Caller separately serializes d/e. IRQs can append mailbox work during transfer.
 * Failed posting restores captured bits to the mailbox and faults it. */
bool c3_sched_entry_native_transfer(c3_sched_dispatch_t *,const c3_sched_engine_t *,c3_sched_dispatch_ticket_t);

/* Serialized mailbox -> dispatcher delivery. No callbacks or hardware access.
 * Reject aliases/stale ticket. Failed delivery restores captured bits and
 * faults the mailbox; successful posting leaves further work in dispatcher.
 * Allowed while dispatch is busy or post-start work is owed: delivery never
 * executes it. Caller serializes mailbox AND engine/dispatcher throughout. */
bool c3_sched_entry_deliver(c3_sched_entry_box_t *,c3_sched_dispatch_t *,
 const c3_sched_engine_t *,c3_sched_dispatch_ticket_t);
/* Additional default-OFF ISR-only delivery candidate. Requires ENTRY, RT clock
 * and RT placement. MIE must already be clear; prepared clock owners/epochs must
 * match this engine/ticket. It only delivers the existing native mailbox; it
 * does not run dispatch, acknowledge IRQs, invoke callbacks or install routes.
 * Native entry/awake/ownership and complete closure remain external gates. */
#include "c3_sched_rt_clock.h"
bool c3_sched_entry_native_transfer_irq(c3_sched_dispatch_t *,const c3_sched_engine_t *,
 c3_sched_dispatch_ticket_t,const c3_sched_rt_clock_t *);
bool c3_sched_entry_native_has_pending(void);
