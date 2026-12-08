#pragma once
#include "c3_sched_engine.h"
/* Component-only serialized operation. Drivers are prequalified and bounded;
 * publish must perform independent native readback. rearm must confirm the HUS
 * timer, including disabled sentinel when removing the last pending head. */
typedef struct {
 void *context;
 bool (*guard)(void *);
 bool (*publish)(void *);
 bool (*rearm)(void *);
} c3_sched_remove_driver_t;
typedef struct {
 c3_sched_engine_t *engine;
 c3_sched_remove_driver_t driver;
 c3_sched_remove_result_t receipt;
 uint32_t generation,hs_epoch,hus_epoch,revision,completed;
 bool initialized,busy,uncertain;
} c3_sched_remove_service_t;
typedef enum {C3_REMOVE_SERVICE_FAULT=-1,C3_REMOVE_SERVICE_REFUSED=0,C3_REMOVE_SERVICE_DONE=1} c3_sched_remove_service_result_t;
/* Fresh preallocated storage, both actual component timer owners/epochs already
 * acquired. No native driver call or route installation at initialization. */
bool c3_sched_remove_service_init(c3_sched_remove_service_t *,c3_sched_engine_t *,const c3_sched_remove_driver_t *);
/* RV32 raw cookie/mode, no pointer dereference or silent narrowing. Completed
 * operation emits only native0/2, independently of physical programmer lifetime.
 * Invalid input refuses without driver calls/output writes. Partial publication,
 * failed rearm, reentry or model drift faults the owner, preserves output and
 * retains uncertainty; no rollback, force-release or fabricated native status. */
c3_sched_remove_service_result_t c3_sched_remove_service_run(c3_sched_remove_service_t *,
 uintptr_t cookie,uintptr_t mode,uint32_t *raw_return);
