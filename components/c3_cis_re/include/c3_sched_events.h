#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "c3_iso_scheduler.h"
/* Private component records, NOT recovered controller structures. Serialized
 * owner only. No native callbacks, memory reads, timer writes or allocation. */
typedef enum {
 C3_SCHED_ADV=1,C3_SCHED_SCAN,C3_SCHED_INITIATE,C3_SCHED_PERIODIC_ADV,
 C3_SCHED_PERIODIC_SYNC,C3_SCHED_ACL,C3_SCHED_BIS,C3_SCHED_BIG_CONTROL,
 C3_SCHED_CIS,C3_SCHED_TEST,C3_SCHED_PRIVACY
} c3_sched_family_t;
#define C3_SCHED_OWNER_ARBITER 1u
#define C3_SCHED_OWNER_PROGRAMMER 2u
#define C3_SCHED_OWNER_CALLBACK 4u
#define C3_SCHED_OWNER_ALL 7u
typedef struct {uint32_t generation,id;} c3_sched_key_t;
typedef struct {
 c3_sched_key_t key;
 uintptr_t producer_cookie;
 c3_iso_sched_request_t timing;
 c3_sched_family_t family;
 uint8_t owners;
 bool used,uncertain;
} c3_sched_event_t;
typedef struct {
 c3_sched_event_t events[C3_ISO_SCHED_CAPACITY];
 uint32_t generation,last_id;
} c3_sched_events_t;
/* Init only fresh/quiescent memory. A cookie identifies one producer record;
 * Ordinary add refuses duplicate live cookies, including records held after
 * radio completion. Explicit successor API is the sole callback-only exception. */
bool c3_sched_events_init(c3_sched_events_t *,uint32_t generation);
bool c3_sched_events_add(c3_sched_events_t *,c3_sched_family_t,uintptr_t cookie,
 const c3_iso_sched_request_t *,c3_sched_key_t *);
/* Acquire/release explicit modeled owners independently. Unknown outcome is
 * sticky and prevents recycling; completion receipts never clear uncertainty. */
bool c3_sched_events_acquire(c3_sched_events_t *,c3_sched_key_t,uint8_t owners);
bool c3_sched_events_release(c3_sched_events_t *,c3_sched_key_t,uint8_t owners);
bool c3_sched_events_uncertain(c3_sched_events_t *,c3_sched_key_t);
bool c3_sched_events_retire(c3_sched_events_t *,c3_sched_key_t);
bool c3_sched_events_next_generation(c3_sched_events_t *,uint32_t generation);

/* Snapshot successor of a callback-only predecessor. Allocates another fixed
 * identity; never reuses/frees predecessor storage or programmer backing.
 * Same family/cookie, no second existing successor allowed. Serialized use. */
bool c3_sched_events_add_successor(c3_sched_events_t *,c3_sched_key_t predecessor,
 const c3_iso_sched_request_t *,c3_sched_key_t *);

/* Only for an independently scoped completion callback after arbiter removal.
 * Old PROGRAMMER ownership remains; ordinary duplicate checks are unchanged. */
bool c3_sched_events_add_program_successor(c3_sched_events_t *,c3_sched_key_t,
 const c3_iso_sched_request_t *,c3_sched_key_t *);
