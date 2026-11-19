#pragma once
#include "c3_sched_callback_owner.h"
#include "c3_sched_program_capture.h"
#include "c3_sched_publication.h"
#include "c3_sched_aux_publication.h"
typedef struct {
 c3_sched_engine_t *engine;
 const c3_sched_rt_clock_t *clock;
 c3_sched_program_capture_t *capture;
 c3_sched_publication_t *publication;
 const c3_sched_publication_driver_t *publisher;
 c3_sched_aux_publication_t *aux;
 const c3_sched_aux_driver_t *aux_publisher;
 void *context;
 bool (*verify_context)(void *,const c3_sched_callback_request_t *);
 /* Before START, prove source backing/lifetime or arm the common pre-packer
  * guard (zero backing). Must reject referenced backing
  * BEFORE native packet programming can overwrite it. After START, validate
  * exactly one publication against that same backing or the guard's protected
  * pre-write receipt. Called after every START, including no publication, to
  * close guard lifetime. For example ACL can use
  * existing source/capture/publication predicates. Not an address-only proof. */
 bool (*source)(void *,const c3_sched_callback_request_t *,bool after,
   const c3_sched_program_capture_image_t *,uintptr_t *backing);
 c3_sched_callback_native_state_t callback;
 c3_sched_program_capture_image_t before,after;
 uintptr_t backing;
 c3_sched_callback_request_t request;
 bool busy,uncertain;
} c3_sched_engine_native_t;
/* Default-OFF TASK-only driver binding; bound callbacks are ISR-only. Context already prepared, actual routes
 * handed over and all source providers qualified. No initialization/ownership
 * transfer, route patch or native call happens in bind. All invocations publish
 * model list/active transitions BEFORE invoking the selected native callback. */
bool c3_sched_engine_native_bind(c3_sched_engine_native_t *,c3_sched_engine_driver_t *);
