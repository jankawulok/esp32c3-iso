#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Offline ownership protocol only. Not a native ABI, timer driver, sleep proof
 * or authorization to patch pointers. External evidence must be captured under
 * verified serialization; callers cannot manufacture it from this state. */
typedef enum {C3_TIMER_NATIVE=1,C3_TIMER_COMPONENT} c3_timer_owner_t;
typedef struct {
 uint32_t epoch,ticket;
 c3_timer_owner_t owner,next;
 bool transferring,uncertain;
} c3_sched_timer_owner_t;
typedef struct {uint32_t epoch,ticket;c3_timer_owner_t from,to;} c3_sched_timer_ticket_t;
typedef struct {
 uint32_t epoch;
 bool complete,serialized,producer_frozen,timer_disabled,sleep_mirror_disabled;
 bool irq_quiescent,callbacks_quiescent,programmer_empty,calendar_empty;
} c3_sched_timer_quiescence_t;
/* Init fresh/quiescent software storage only. */
bool c3_sched_timer_owner_init(c3_sched_timer_owner_t *,uint32_t epoch,c3_timer_owner_t);
bool c3_sched_timer_transfer_begin(c3_sched_timer_owner_t *,c3_timer_owner_t,
 const c3_sched_timer_quiescence_t *,c3_sched_timer_ticket_t *);
/* Complete after separate hardware-route installation/readback, still serialized.
 * Refusal retains the transfer; never guesses that old ownership was restored. */
bool c3_sched_timer_transfer_complete(c3_sched_timer_owner_t *,c3_sched_timer_ticket_t,
 const c3_sched_timer_quiescence_t *,bool routes_verified);
bool c3_sched_timer_transfer_unknown(c3_sched_timer_owner_t *,c3_sched_timer_ticket_t);
/* Software gate only: caller must separately revalidate current calendar/time. */
bool c3_sched_timer_owner_matches(const c3_sched_timer_owner_t *,uint32_t epoch,c3_timer_owner_t);

/* Pair order is HS, HUS. Caller serializes access to both owners. Each
 * operation stages both owner updates and publishes only after both validate.
 * On failure owners and ticket output are unchanged. */
bool c3_sched_timer_pair_begin(c3_sched_timer_owner_t *hs,c3_sched_timer_owner_t *hus,
 c3_timer_owner_t to,const c3_sched_timer_quiescence_t proof[2],c3_sched_timer_ticket_t tickets[2]);
bool c3_sched_timer_pair_complete(c3_sched_timer_owner_t *hs,c3_sched_timer_owner_t *hus,
 const c3_sched_timer_ticket_t tickets[2],const c3_sched_timer_quiescence_t proof[2],bool routes_verified);
