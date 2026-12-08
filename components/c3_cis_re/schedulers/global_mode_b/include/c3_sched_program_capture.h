#pragma once
#include "c3_sched_engine.h"
#include "c3_sched_rt_clock.h"
/* Known copied ranges only, NOT a native environment/descriptor declaration. */
typedef struct {
 c3_sched_program_snapshot_t software;
 uint8_t hardware[256];
} c3_sched_program_capture_image_t;
/* Pure double-image stability/geometry check; false preserves out. Equal
 * images cannot exclude intervening ABA or prove hardware/source ownership. */
bool c3_sched_program_capture_stable(const c3_sched_program_capture_image_t *,
 const c3_sched_program_capture_image_t *,c3_sched_program_capture_image_t *);
/* Exact selected live slot control halfword from independently stabilized
 * evidence; no inferred backing identity or RF/state interpretation. */
bool c3_sched_program_capture_control(const c3_sched_program_capture_image_t *,
 unsigned slot,uint16_t *out);
typedef struct {
 const c3_sched_engine_t *engine;
 c3_sched_rt_clock_t clock;
 uintptr_t plf,hardware;
} c3_sched_program_capture_binding_t;
typedef struct {
 c3_sched_program_capture_binding_t binding;
 c3_sched_program_capture_image_t image,verify;
 void *context;
 /* Required independently qualified read-only IRQ verifier: native producers
  * excluded for the entire capture, controller initialized/awake, mapping and
  * source allocation alive. MIE=0/owner epochs alone do not prove all of this. */
 bool (*verify_context)(void *,const c3_sched_program_capture_binding_t *);
 uint32_t captures;
 bool bound,busy,uncertain;
} c3_sched_program_capture_t;
/* Read-only mapper preflight in a task with MIE clear. The caller proves
 * controller exclusion and an awake/cache-on window. Returns zero on refusal.
 * This checks the mapped span and mapper identity, without taking ownership. */
uintptr_t c3_sched_program_capture_native_mapping(void);
/* Default OFF, excluded TASK preparation with MIE clear. Uses exact SDK mapper symbol and pinned
 * PLF slot188; no arbitrary mapper/table/address adoption. Fresh zeroed DRAM
 * context; clock independently handed over. No route or native queue writes. */
bool c3_sched_program_capture_native_prepare(c3_sched_program_capture_t *,
 const c3_sched_engine_t *,const c3_sched_rt_clock_t *,void *context,
 bool (*verify_context)(void *,const c3_sched_program_capture_binding_t *));
/* ISR/MIE-clear read-only candidate. Two complete fenced captures; checks
 * binding and verifier before/after. Inconsistent images refuse; changed
 * binding/source latches uncertainty. False preserves output; scratch changes.
 * Caller must capture exactly at each retirement boundary, not after a scan. */
bool c3_sched_program_capture_native_read(c3_sched_program_capture_t *,c3_sched_program_capture_image_t *);
bool c3_sched_program_capture_native_read_software(c3_sched_program_capture_t *,c3_sched_program_snapshot_t *);
/* c3_sched_frame_driver_t.capture adapter, same qualification requirements.
 * OFF preserves both outputs and never calls the verifier or mapper. */
bool c3_sched_program_capture_native_frame(void *,c3_sched_program_snapshot_t *,bool *exclusive);
/* Separate default-OFF mutation candidate. Exact planned native software-byte
 * stores only, with full live pre/post capture and selected control comparison.
 * No hardware descriptor writes or speculative rollback. See finish contract. */
struct c3_sched_finish_plan;
bool c3_sched_program_capture_native_commit(c3_sched_program_capture_t *,const struct c3_sched_finish_plan *);
/* Read-only retirement snapshot in an explicitly excluded task. Requires
 * EXCLUDED_TASK_ENTRY, saved MIE clear, a verifier that proves this task's
 * producer exclusion and a matching empty engine programmer. Changes
 * component scratch only. Other read and write paths remain ISR-only. */
bool c3_sched_program_capture_native_observe_empty(c3_sched_program_capture_t *);
bool c3_sched_program_capture_native_idle(c3_sched_program_capture_t *);
