#pragma once
#include "c3_sched_events.h"
#include "c3_queue_retirement.h"
#include "c3_sched_program_observe.h"
#define C3_SCHED_PROGRAM_SLOTS 16u
/* Component observations, not native descriptors. Serialized caller supplies
 * independently captured publication/pop snapshots and immutable identity. */
typedef struct {
 c3_sched_key_t key;
 uintptr_t callback,backing;
 uint32_t token,coarse_raw;
 bool used;
} c3_sched_program_lease_t;
typedef struct {c3_sched_program_lease_t slots[C3_SCHED_PROGRAM_SLOTS];} c3_sched_programmer_t;
/* Initialize fresh/quiescent storage with {0}. Does not reset native hardware.
 * A registry event must already hold programmer ownership. Distinct live
 * backing is required; no speculative shared backing/parity reuse. */
bool c3_sched_programmer_publish(c3_sched_programmer_t *,const c3_sched_events_t *,
 c3_sched_program_lease_t,c3_queue_retirement_t before,c3_queue_retirement_t after);
/* Exact slot/head callback/token/key/backing and queue progression must match.
 * Removes only ledger lease; caller must separately apply bridge retirement
 * receipt and arbiter removal. Does not release registry/radio ownership. */
bool c3_sched_programmer_pop(c3_sched_programmer_t *,c3_sched_program_lease_t,
 c3_queue_retirement_t before,c3_queue_retirement_t after);
bool c3_sched_programmer_empty(const c3_sched_programmer_t *);

/* Whole-snapshot observer results permit exact sparse-hole handling. These
 * inputs must come from the observer under independently controlled scope.
 * Physical backing remains separately proven; coarse_raw is scheduled time,
 * NEVER a backing pointer. Skipped slots with held leases refuse atomically. */
bool c3_sched_programmer_publish_observed(c3_sched_programmer_t *,const c3_sched_events_t *,
 c3_sched_program_lease_t,const c3_sched_program_observation_t *);
bool c3_sched_programmer_pop_observed(c3_sched_programmer_t *,c3_sched_program_lease_t,
 const c3_sched_program_observation_t *);

/* Only an observation derived by observe_skip under controlled scope. Does not
 * infer retirement from elapsed time, hardware state alone, or another slot. */
bool c3_sched_programmer_skip_observed(c3_sched_programmer_t *,c3_sched_program_lease_t,
 const c3_sched_program_observation_t *);
