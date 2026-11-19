#pragma once
#include "c3_sched_timer_owner.h"
#include <stddef.h>
/* Raw fields confirmed by C3 ROM call sites + pinned bt.c OSI declaration.
 * These are component observations, NOT a native function-table declaration. */
typedef struct {uint32_t getter,disable,restore;} c3_sched_clock_routes_t;
bool c3_sched_clock_routes_decode(uint32_t getter,const void *osi_prefix,size_t,c3_sched_clock_routes_t *);
typedef struct {
 const c3_sched_timer_owner_t *hs_owner,*hus_owner;
 uint32_t hs_epoch,hus_epoch;
 uintptr_t modules,osi;
 c3_sched_clock_routes_t routes;
} c3_sched_rt_clock_t;
typedef struct {void *context;bool (*now)(void *,uint32_t *,uint32_t *);} c3_sched_clock_binding_t;
/* Default-OFF C3 ECO3+ binding. Preparation/binding TASK ONLY; no ROM getter or
 * peripheral operation occurs there. expected must come from independently
 * qualified same-image symbols/route evidence, not a copy of arbitrary live
 * targets. Getter must additionally match the SDK linker thunk. Both owners
 * must already be independently handed over; epochs do not prove that handover.
 * Context/owners remain preallocated DRAM and immutable while bound.
 *
 * Exposed reader is IRAM, ISR ONLY and requires saved-MIE exclusion (MIE=0).
 * It rechecks live table identity, raw slots, owner epochs and output ranges
 * before/after the exact getter call. False preserves caller output. The ROM
 * getter itself polls hardware and uses native OSI critical hooks; latency,
 * controller awake/lifetime/IRQ/sleep compatibility remain unqualified.
 * No route installation, timer setting, automatic activation or task fallback.
 * Existing task-native bindings remain unchanged. OFF preserves all outputs. */
bool c3_sched_rt_clock_native_prepare(c3_sched_rt_clock_t *,
 const c3_sched_timer_owner_t *hs,uint32_t hs_epoch,
 const c3_sched_timer_owner_t *hus,uint32_t hus_epoch,c3_sched_clock_routes_t expected);
bool c3_sched_rt_clock_native_bind(const c3_sched_rt_clock_t *,c3_sched_clock_binding_t *);

/* Private direct-call adapters for separately qualified RT service composition.
 * Both refuse outside the same ISR/MIE/context contract; OFF returns false.
 * irq_ready performs validation only and makes no clock/getter call. */
bool c3_sched_rt_clock_irq_ready(const c3_sched_rt_clock_t *);
bool c3_sched_rt_clock_native_now(void *,uint32_t *coarse,uint32_t *fine);

/* Separate default-OFF task-exclusion gate; no getter, MMIO or callback call.
 * Requires C3 SCHED_EXCLUDED_TASK_ENTRY, MIE=0, real ISR or a non-null pinned
 * FreeRTOS current-task pointer, and the same live route/owner epochs. It does
 * NOT authenticate the task, controller awake state or producer serialization;
 * callers must qualify these independently. The existing clock reader remains
 * ISR-only. No TCB layout is accessed. OFF always refuses. */
bool c3_sched_rt_clock_excluded_ready(const c3_sched_rt_clock_t *);

/* Separate opt-in excluded-context reader. Same exact native getter and output
 * checks, but uses excluded_ready. Never selected by existing native_now/bind.
 * Caller independently qualifies task identity, awake state and bounded getter
 * polling under exclusion. OFF preserves both outputs. */
bool c3_sched_rt_clock_excluded_now(void *,uint32_t *coarse,uint32_t *fine);
