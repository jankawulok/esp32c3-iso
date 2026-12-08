#pragma once
#include "c3_sched_bridge.h"
#include "c3_sched_timer_readback.h"
/* Component service interface, NOT native ABI. No native binding is supplied.
 * set=false can mean a partial write; it is always treated as UNKNOWN. */
typedef struct {
 void *context;
 bool (*now)(void *,uint32_t *,uint32_t *);
 bool (*set)(void *,c3_iso_timer_target_t);
 bool (*read)(void *,c3_sched_timer_readback_t *);
} c3_sched_timer_service_t;
typedef struct {bool busy,uncertain;} c3_sched_timer_command_t;
typedef enum {C3_TIMER_COMMAND_REFUSED=0,C3_TIMER_COMMAND_CONFIRMED,C3_TIMER_COMMAND_UNKNOWN} c3_sched_timer_command_result_t;
/* Serialized task-side service orchestration. Command storage is initially zero,
 * unique per actual timer owner, and cannot be reset after uncertainty. Owner
 * state and driver must be independently bound to actual routes/serialization.
 * Samples fresh time and validates calendar before calling set. After set, reads
 * back and revalidates fresh time/calendar/ownership. Any unconfirmed outcome
 * latches uncertainty in command AND owner; no retry/rollback/native fallback.
 * REFUSED makes no setter call and preserves owner/output. No heap/global state.
 * CONFIRMED is service-level consistency, not RF/IRQ/sleep qualification. */
c3_sched_timer_command_result_t c3_sched_timer_service_apply(
 const c3_sched_bridge_t *,c3_sched_timer_owner_t *,uint32_t owner_epoch,
 uint8_t prog_delay,c3_sched_timer_command_t *,const c3_sched_timer_service_t *,
 c3_iso_timer_target_t *confirmed);
