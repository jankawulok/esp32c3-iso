#pragma once
#include "c3_sched_alarm_entry.h"
#include "c3_sched_remove_native.h"
typedef struct {uint32_t clear,program,set;} c3_sched_alarm_entry_targets_t;
typedef struct {
 c3_sched_remove_native_t *owner;
 const c3_sched_alarm_service_t *hs;
 void *context;
 /* Actual alarm allocation/lifetime, callback and producer proof; read-only,
  * resident and bounded. Source may not reenter controller entry adapters. */
 bool (*source)(void *,const c3_sched_engine_t *,uintptr_t,const uint8_t [12]);
 c3_sched_alarm_entry_t service;
 c3_sched_alarm_entry_receipt_t receipt;
 uint8_t snapshot[12],verify[12];
 bool bound,entry_busy,uncertain,retired;
} c3_sched_alarm_entry_native_t;
/* Default-OFF TASK discovery/binding, no table writes. IP+700 clear consumes
 * a0=node and returns0/2; +708 program consumes no input; +70c set consumes a0=node.
 * SET/PROGRAM make no invented native return-value promise. Shared permanent
 * arbiter owner supplies exact task/ISR/context policy; HS service must match it.
 * Native uncertainty/unsupported input traps instead of permitting unsafe reuse.
 * All objects permanent/preallocated; no reset/unbind/forced reuse. OFF preserves
 * caller-owned output. Initialization704 and ISR710 are separate adapters. */
bool c3_sched_alarm_entry_native_targets(c3_sched_alarm_entry_targets_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_alarm_entry_native_release(c3_sched_alarm_entry_native_t *);
bool c3_sched_alarm_entry_native_bind(c3_sched_alarm_entry_native_t *,c3_sched_alarm_entry_targets_t *);
