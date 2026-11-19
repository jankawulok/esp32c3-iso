#pragma once
#include "c3_sched_timer_owner.h"
#include "c3_iso_scheduler.h"
/* Supplied serialized register observations, NOT native layout or MMIO access.
 * Addresses/effects pinned in arbiter_timer_routing.md. */
typedef struct {
 uint32_t sleep_coarse; /* rwip_env+4 */
 uint32_t control;      /* 6003100c, setter/handler mask800 */
 uint32_t coarse;       /* 600310ec */
 uint32_t fine_raw;     /* 600310f0, setter writes624-fine */
 bool complete,stable;
} c3_sched_timer_readback_t;
/* Strict expected-value comparison only. Does not prove register read semantics,
 * elapsed-time validity, pending IRQ absence, sleep safety or exclusive access.
 * Disabled compares enable bit + sleep sentinel; stale compare registers ignored.
 * Enabled compares requested target with sleep mirror and both compare values. */
bool c3_sched_timer_readback_matches(const c3_sched_timer_readback_t *,c3_iso_timer_target_t);
/* Begin/complete still require all other externally proven quiescence fields.
 * Timer-disabled booleans are derived from supplied readback, never trusted from
 * q. No hardware reads/writes or route installation. False preserves state/out. */
bool c3_sched_timer_transfer_begin_readback(c3_sched_timer_owner_t *,c3_timer_owner_t,
 const c3_sched_timer_quiescence_t *,const c3_sched_timer_readback_t *,c3_sched_timer_ticket_t *);
bool c3_sched_timer_transfer_complete_readback(c3_sched_timer_owner_t *,c3_sched_timer_ticket_t,
 const c3_sched_timer_quiescence_t *,const c3_sched_timer_readback_t *,bool routes_verified);
/* Combine two complete raw observations with identical operands. Equal samples
 * are only advisory consistency; this cannot exclude ABA or an interrupt race.
 * False preserves output; output must be disjoint from both inputs. */
bool c3_sched_timer_readback_pair(const c3_sched_timer_readback_t *,
 const c3_sched_timer_readback_t *,c3_sched_timer_readback_t *);
