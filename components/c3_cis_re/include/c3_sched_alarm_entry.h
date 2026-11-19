#pragma once
#include "c3_sched_engine.h"
/* Component service, not native ABI. SET consumes a captured 12-byte node
 * prefix; CLEAR uses identity only; PROGRAM has no input node. */
typedef enum {C3_ALARM_ENTRY_SET=1,C3_ALARM_ENTRY_CLEAR,C3_ALARM_ENTRY_PROGRAM} c3_sched_alarm_entry_operation_t;
typedef struct {void *context;bool (*guard)(void *);bool (*publish)(void *);} c3_sched_alarm_entry_driver_t;
typedef struct {
 uint32_t raw_status,id,confirmed_coarse;
 bool rearmed;
} c3_sched_alarm_entry_receipt_t;
typedef struct {
 c3_sched_engine_t *engine;
 const c3_sched_alarm_service_t *hs;
 c3_sched_alarm_entry_driver_t driver;
 c3_sched_alarm_t stage;
 c3_sched_alarm_prefix_t prefix;
 c3_sched_alarm_entry_receipt_t receipt;
 uint32_t generation,hs_epoch,hus_epoch,revision,completed;
 bool initialized,busy,uncertain;
} c3_sched_alarm_entry_t;
typedef enum {C3_ALARM_ENTRY_FAULT=-1,C3_ALARM_ENTRY_REFUSED=0,C3_ALARM_ENTRY_DONE=1} c3_sched_alarm_entry_result_t;
/* Fresh fixed storage and separately acquired timer/source ownership only.
 * Both source/driver and all callback lifetimes must outlive use. */
bool c3_sched_alarm_entry_init(c3_sched_alarm_entry_t *,c3_sched_engine_t *,const c3_sched_alarm_service_t *,const c3_sched_alarm_entry_driver_t *);
/* Output receipt is published only after independent native publication/timer
 * readback. SET and PROGRAM have no native return-value contract; raw_status
 * is meaningful only for CLEAR (0 removed,2 absent). CLEAR-last does not disable
 * HS; explicit empty PROGRAM does. Null CLEAR returns0 on an empty pending list
 * (native pop-front returnsNULL),2 on nonempty list, without dereferencingNULL. No callback invocation or allocation.
 * Failed writes/readback/reentry retain state and fault owner; no rollback. */
c3_sched_alarm_entry_result_t c3_sched_alarm_entry_run(c3_sched_alarm_entry_t *,
 c3_sched_alarm_entry_operation_t,uintptr_t cookie,const void *snapshot,size_t,c3_sched_alarm_entry_receipt_t *);
