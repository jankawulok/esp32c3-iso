#pragma once
#include "c3_sched_slice_entry.h"
/* Serialized operation -> publication -> optional restart transaction. Driver
 * signatures are ours. publish must establish independently read-back native
 * state; restart must preserve/revalidate slice state and service arbiter routes.
 * Caller owns serialization and all object/code lifetimes. */
typedef struct {
 void *context;
 bool (*guard)(void *);
 bool (*publish)(void *);
 bool (*restart)(void *);
} c3_sched_slice_service_driver_t;
typedef struct {
 c3_sched_slice_t *slice;
 c3_sched_slice_service_driver_t driver;
 c3_sched_slice_t before,stage;
 c3_sched_slice_entry_receipt_t receipt;
 uint32_t generation,completed;
 bool initialized,busy,uncertain;
} c3_sched_slice_service_t;
typedef enum {C3_SLICE_SERVICE_FAULT=-1,C3_SLICE_SERVICE_REFUSED=0,C3_SLICE_SERVICE_DONE=1} c3_sched_slice_service_result_t;
/* Fresh preallocated storage only. No driver called, native state touched or
 * assumed safe by init. Driver and slice must be disjoint from output. */
bool c3_sched_slice_service_init(c3_sched_slice_service_t *,c3_sched_slice_t *,const c3_sched_slice_service_driver_t *);
/* No callbacks on invalid raw input. Scratch may change on refusal. All uncertain
 * publication/restart/reentry faults are sticky; committed state is not rolled
 * back or released. A failed source/guard can fault even before model commit. */
c3_sched_slice_service_result_t c3_sched_slice_service_run(c3_sched_slice_service_t *,
 c3_sched_slice_entry_operation_t,const uintptr_t registers[4]);
