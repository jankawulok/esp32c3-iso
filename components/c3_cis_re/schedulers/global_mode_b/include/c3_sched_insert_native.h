#pragma once
#include "c3_sched_insert_service.h"
#include "c3_sched_remove_native.h"
typedef struct {
 c3_sched_remove_native_t *owner;
 void *context;
 /* Independent producer allocation/lifetime and family proof. No callback-name
  * classifier. Must prove the captured prefix belongs to this candidate and
  * original installed insertion profile. Initial native seam admits only the
  * pinned ECO3 ROM/no-hook profile; unknown/archive overrides refuse. */
 bool (*source)(void *,const c3_sched_engine_t *,uintptr_t,const uint8_t [36],c3_sched_family_t *,c3_sched_arb_hook_t *);
 uint32_t original_insert;
 c3_sched_insert_service_t service;
 uint8_t snapshot[36],second[36],verify[36];
 c3_sched_family_t family;
 c3_sched_arb_hook_t hook;
 uintptr_t node;
 bool bound,entry_busy,uncertain,retired;
} c3_sched_insert_native_t;
/* Default OFF TASK discovery/bind of permanent singleton. Requires bound shared
 * removal/publication/timer owner; does NOT install either native route.
 * Native entry a0=node returns0/1 only after all required effects. Unconfirmed
 * execution traps instead of inventing a policy return/releasing ownership.
 * Inherits owner's default ISR or separately opt-in excluded-task gate.
 * original_insert must be independently proven original target40001500 and
 * pinned jump7422e06f to4002fc42. No GNU wrapped insertion symbol is called.
 * Snapshot/writeback touches only qualified candidate coarse bytes+4..7;
 * native SW interrupt helper is retained, not replaced by guessed MMIO.
 * Caller-owned output must not alias native globals/tables. OFF preserves it. */
/* UINT32_MAX means the replacement route is unavailable. No ROM fallback. */
uint32_t c3_sched_insert_native_dispatch(uint32_t node);
bool c3_sched_insert_native_target(uint32_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_insert_native_release(c3_sched_insert_native_t *);
bool c3_sched_insert_native_bind(c3_sched_insert_native_t *,uint32_t *);

/* Same permanent bound context; IP+6a0 a0/a1=node identities, a0=class0..5.
 * Both source lifetimes/profiles are qualified separately; no native writes.
 * Invalid/unknown execution traps. Discovery alone installs no route. */
bool c3_sched_conflict_native_target(uint32_t *);

/* IP+6a4 retry entry consumes the exact inserted pending-node identity in a0;
 * no native return value is established. Publishes every aged deferred update
 * and requests native SW IRQ when needed. No admission, rearm, callback or
 * physical lease release. Same permanent binding/context gates. */
bool c3_sched_retry_native_target(uint32_t *);
