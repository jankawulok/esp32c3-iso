#pragma once
#include "c3_sched_engine.h"
#include "c3_sched_arb_native.h"
typedef struct {
 void *context;
 bool (*guard)(void *);
 bool (*now)(void *,uint32_t *,uint32_t *);
 bool (*publish)(void *);
 /* Exact candidate lifetime/address, expected36 bytes and coarse-only write
  * plus independent readback; original raw input here is a component copy. */
 bool (*write_candidate)(void *,uintptr_t,const uint8_t expected[36],const uint8_t proposed[36]);
 bool (*rearm)(void *);
 bool (*request_sw)(void *);
} c3_sched_insert_driver_t;
typedef struct {
 c3_sched_engine_t *engine;
 c3_sched_insert_driver_t driver;
 c3_iso_sched_request_t pending[C3_ISO_SCHED_CAPACITY];
 c3_sched_arb_native_insert_t translated;
 c3_sched_arb_hook_t hook;
 c3_sched_native_event_t decoded;
 c3_sched_retry_result_t retry;
 c3_sched_key_t admitted;
 uint8_t prefix[36];
 uint32_t generation,hs_epoch,hus_epoch,revision,completed;
 uint8_t prog_delay;
 bool initialized,busy,uncertain;
} c3_sched_insert_service_t;
typedef enum {C3_INSERT_SERVICE_FAULT=-1,C3_INSERT_SERVICE_REFUSED=0,C3_INSERT_SERVICE_DONE=1} c3_sched_insert_service_result_t;
/* Fresh fixed storage; qualified external source/route/lifetime proof and actual
 * timer ownership required separately. No native route/callback at init. */
bool c3_sched_insert_service_init(c3_sched_insert_service_t *,c3_sched_engine_t *,const c3_sched_insert_driver_t *,uint8_t prog_delay);
/* Serialized captured-prefix insertion. Family, cookie and hook profile come
 * from independent producer/code evidence, NOT callback-name guessing. Raw0/1
 * is emitted only for completed original-policy behavior; internal capacity,
 * lifetime or unsupported retry failure is not silently mapped to raw1.
 * Refusal-time coarse writeback still completes before returning raw1.
 * Success publishes candidate/victims, rearms only new head, then retries only
 * when insertion displaced victims, matching the original call ordering.
 * Remaining deferred work requests a software interrupt, never callbacks here.
 * Driver failure/reentry/model drift is terminal; no rollback/forced release.
 * All outputs/state disjoint; scratch may change on input refusal. */
c3_sched_insert_service_result_t c3_sched_insert_service_run(c3_sched_insert_service_t *,
 c3_sched_family_t,uintptr_t cookie,const void *stable_prefix,size_t,const c3_sched_arb_hook_t *,uint32_t *raw_return);
