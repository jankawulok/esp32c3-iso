#pragma once
#include "c3_sched_frame.h"
#include "c3_sched_program_capture.h"
typedef enum {C3_FINISH_END=1,C3_FINISH_SKIP,C3_FINISH_NORMALIZE} c3_sched_finish_kind_t;
typedef struct c3_sched_finish_plan {
 c3_sched_program_snapshot_t before,after;
 c3_sched_finish_kind_t kind;
 unsigned slot;
 uint16_t control;
 uint8_t status;
} c3_sched_finish_plan_t;
/* Pinned end/skip software transitions. No native structure casts/writes.
 * Refuses malformed/unexplained transient queue geometry. NORMALIZE changes
 * only the producer for the evidenced scan-end one-survivor case. Output is
 * preallocated staging scratch and may change on failure. */
bool c3_sched_finish_plan(const c3_sched_program_capture_image_t *,
 c3_sched_finish_kind_t,unsigned selected,c3_sched_finish_plan_t *);
/* Exact plan validator; software-only staging write for host/caller-owned RAM.
 * Never pass native memory here. Native commit is a separate default-OFF API. */
bool c3_sched_finish_plan_valid(const c3_sched_finish_plan_t *);
bool c3_sched_finish_apply_owned(const c3_sched_finish_plan_t *,
 c3_sched_program_snapshot_t *owned);
typedef struct {
 void *context;
 bool (*capture)(void *,c3_sched_program_capture_image_t *);
 c3_sched_frame_result_t (*invoke)(void *,const c3_sched_frame_request_t *);
 /* true only after the exact software-byte transition is read back. False may
  * mean a partial write; the owner stops and never rolls back/reuses a lease. */
 bool (*commit)(void *,const c3_sched_finish_plan_t *);
 bool (*idle)(void *); /* native sleep-prevent clear(512), only for empty queue */
 bool (*capture_software)(void *,c3_sched_program_snapshot_t *);
} c3_sched_finish_driver_t;
typedef struct {
 c3_sched_frame_command_t frame;
 c3_sched_program_capture_image_t image;
 c3_sched_finish_plan_t plan;
 c3_sched_finish_driver_t driver;
 c3_sched_engine_t *engine;
 uint32_t completed;
 bool busy,uncertain;
} c3_sched_finish_t;
typedef enum {C3_FINISH_REFUSED=0,C3_FINISH_IDLE,C3_FINISH_RETIRED,
 C3_FINISH_SCAN_DONE,C3_FINISH_UNCONFIRMED} c3_sched_finish_result_t;
/* One END or full bounded SKIP scan (at most16 positions). Captures each
 * individual retirement; no aggregate scan receipt or native skip call.
 * Callers serialize the whole service; no route automatically invokes it. */
c3_sched_finish_result_t c3_sched_finish_run(c3_sched_finish_t *,c3_sched_engine_t *,
 c3_sched_finish_kind_t,const c3_sched_finish_driver_t *);
