#pragma once
#include "c3_sched_program_finish.h"
#include "c3_sched_frame_native.h"
typedef struct {
 c3_sched_program_capture_t *capture;
 c3_sched_frame_native_t *callback;
} c3_sched_finish_native_io_t;
/* Component-owned shared driver composition, no native function prototype.
 * Both contexts are independently prepared and immutable; actual native
 * exclusion/awake/source gate qualification is still required. Default OFF.
 * Runs only in the existing ISR/MIE-clear RT context. No hook is installed. */
bool c3_sched_finish_native_ready(const c3_sched_finish_native_io_t *,const c3_sched_engine_t *);
c3_sched_finish_result_t c3_sched_finish_native_run(c3_sched_finish_t *,
 c3_sched_engine_t *,c3_sched_finish_kind_t,const c3_sched_finish_native_io_t *);
