#pragma once
#include "c3_sched_callback_owner.h"
#include "c3_sched_program_capture.h"
typedef struct {
 c3_sched_engine_t *engine;
 c3_sched_program_capture_t *capture;
 c3_sched_callback_request_t request;
 c3_sched_program_capture_image_t before,after;
 uint8_t descriptor[32],verify[36];
 uintptr_t backing;
 uint32_t pushes;
 bool bound,armed,busy,observed,uncertain,retired;
} c3_sched_program_guard_t;
/* Pure exact publication comparison against the known common32-byte input and
 * selected hardware image. No backing is inferred by the pure checker. */
bool c3_sched_program_guard_publication(const uint8_t descriptor[32],
 const c3_sched_program_capture_image_t *before,const c3_sched_program_capture_image_t *after);
/* Default-OFF TASK binding of one permanent guard. Returns the a0-input push
 * thunk target for independently verified IP+6c8/linker interception. No route
 * is changed here. All reachable push paths must be intercepted before use. */
bool c3_sched_program_guard_native_bind(c3_sched_program_guard_t *,uint32_t *target);
/* Task-only with MIE clear and all push producers independently frozen.
 * Release the idle singleton. Keep its storage until route restoration. */
bool c3_sched_program_guard_native_release(c3_sched_program_guard_t *);
typedef enum {
 C3_SCHED_PUSH_UNBOUND=0,C3_SCHED_PUSH_CONFIRMED,C3_SCHED_PUSH_REFUSED
} c3_sched_guard_push_result_t;
/* Controller-serialized adapter for component callbacks that normally call
 * the native programmer directly. Only UNBOUND permits stock submission. */
c3_sched_guard_push_result_t c3_sched_program_guard_submit(void *descriptor);
/* Identifies the installed guard thunk without calling it. */
bool c3_sched_program_guard_is_target(uintptr_t target);
/* TASK-only discovery for frozen pre-handover route staging, no arm/install. */
bool c3_sched_program_guard_native_target(uint32_t *);
/* Native-engine source provider. Before call proves exact owner/prefix and arms
 * the guard; after call requires the guarded pre-write lease check and exact
 * one-publication receipt. No publication closes with backing0. If a producer
 * pushes twice per logical event, fault BEFORE its second packer call; that
 * profile needs separate child-event identities, never unsafe shared backing. */
bool c3_sched_program_guard_native_source(void *,const c3_sched_callback_request_t *,bool after,
 const c3_sched_program_capture_image_t *,uintptr_t *backing);
