#pragma once
#include "c3_sched_dispatch.h"
#include "c3_sched_kick.h"
/* Component runtime services; caller separately qualifies IRQ/cache/source
 * contracts and native hooks. No native ABI is declared by these callbacks. */
typedef struct {
 void *context;
 bool (*guard)(void *); /* actual route/exclusion/awake/reset-generation check */
 bool (*deliver)(void *,c3_sched_dispatch_t *,const c3_sched_engine_t *,c3_sched_dispatch_ticket_t);
 bool (*publish)(void *);
 c3_sched_kick_result_t (*kick)(void *,c3_sched_dispatch_t *,c3_sched_engine_t *,c3_sched_dispatch_ticket_t,uint32_t);
 c3_sched_engine_driver_t callbacks;
 const c3_sched_alarm_service_t *hs;
 const c3_sched_timer_service_t *hus;
 uint8_t prog_delay;
} c3_sched_runtime_driver_t;
typedef struct {
 c3_sched_dispatch_t dispatch;
 c3_sched_dispatch_ticket_t ticket;
 c3_sched_dispatch_result_t result;
 c3_sched_dispatch_timers_t timers;
 c3_sched_engine_t *engine;
 c3_sched_runtime_driver_t driver;
 uint32_t passes;
 bool initialized,busy,paused,uncertain;
} c3_sched_runtime_t;
typedef enum {C3_RUNTIME_REFUSED=0,C3_RUNTIME_IDLE,C3_RUNTIME_PROGRESS,
 C3_RUNTIME_KICK_HELD,C3_RUNTIME_UNCONFIRMED} c3_sched_runtime_result_t;
/* Init AFTER independent complete native handover; never performs it. */
bool c3_sched_runtime_init(c3_sched_runtime_t *,c3_sched_engine_t *,const c3_sched_runtime_driver_t *);
/* One bounded native-order dispatch pass, full kick/skip barrier, publication
 * and timer intents. All state/results preallocated. No automatic activation. */
c3_sched_runtime_result_t c3_sched_runtime_run(c3_sched_runtime_t *,unsigned budget);
/* Sleep/reset preparation: accept only completely empty modeled work and
 * independent actual timer/IRQ/native-producer quiescence. Pausing does not
 * disable native timers/routes or synthesize that evidence. Resume revalidates
 * guard/owner epochs; any unplanned reset/source change faults, never recycles.
 * Binding replacement and in-flight reset require explicit drain/reinit. */
bool c3_sched_runtime_pause(c3_sched_runtime_t *,const c3_sched_timer_quiescence_t *hs,
 const c3_sched_timer_quiescence_t *hus);
bool c3_sched_runtime_resume(c3_sched_runtime_t *);
