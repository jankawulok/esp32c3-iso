#pragma once
#include "c3_sched_callback_owner.h"
#include "c3_sched_rt_clock.h"
/* Component capture storage, NOT native layouts. Requires fresh zeroed context,
 * preallocated DRAM and independently established native entry/awake/ownership.
 * Fixed copied native ranges: ACL156, radio90, software259, hardware256 bytes. */
typedef struct {
 c3_acl_timing_snapshot_t source;
 uint8_t environment[156],radio[90];
 c3_sched_program_snapshot_t software;
 uint8_t hardware[256];
} c3_sched_acl_capture_image_t;
typedef struct {uint32_t start,cancel,frame;} c3_sched_acl_capture_routes_t;
typedef struct {
 c3_sched_rt_clock_t clock;
 const c3_sched_engine_t *engine;
 uintptr_t ip,plf,options,manager,environment,radio,hardware;
 uint32_t lifetime_epoch;
 c3_sched_acl_capture_routes_t routes;
 uint8_t id,count;
} c3_sched_acl_capture_binding_t;
typedef struct {
 c3_sched_acl_capture_binding_t binding;
 c3_sched_acl_capture_image_t image;
 c3_coex_identity_t metadata;
 uint8_t verify_environment[156],verify_radio[90],verify_software[259],verify_hardware[256];
 bool bound,busy,uncertain;
} c3_sched_acl_capture_t;
/* Pure decoder for copied native ranges plus independently captured manager/
 * address/list metadata. Does not read pointers or authenticate that metadata.
 * Derives radio/queue fields from copied bytes; ignores stale metadata versions
 * of those fields. False preserves out. out may be image.source, but must not
 * overlap copied ranges or metadata. No hardware/lifetime/ownership claim. */
bool c3_sched_acl_capture_decode(const c3_sched_acl_capture_image_t *,
 const c3_coex_identity_t *metadata,uint32_t frame_callback,uint32_t epoch,
 uint32_t coarse,uint32_t fine,c3_acl_timing_snapshot_t *out);
/* Default OFF. Task-only preparation uses the existing read-only task observer
 * plus exact SDK mapper/options getters. expected is independently qualified
 * same-image ACL start/cancel/frame targets, NOT arbitrary live table adoption.
 * No route installed, no callback invoked, no backing leased. False preserves ctx.
 * Allocation ticket coverage, actual awake state and native ownership remain
 * caller obligations. Bind once; no reset/rebind of stale or uncertain state. */
bool c3_sched_acl_capture_native_prepare(c3_sched_acl_capture_t *,const c3_sched_engine_t *,
 const c3_sched_rt_clock_t *,uint8_t internal_id,c3_sched_acl_capture_routes_t expected);
/* ISR-only/MIE=0 candidate, before the selected ACL START/CANCEL callback.
 * Double samples complete copied ranges and checks both epoch domains, native
 * routes/mapping and current engine/source geometry. False preserves output;
 * scratch may change. Inconsistent captures can be retried in a still-qualified
 * scope; changed binding/owner/lifetime latches uncertainty. Never grants a
 * backing lease or native invocation permission; no default/runtime caller. */
bool c3_sched_acl_capture_native_read(c3_sched_acl_capture_t *,
 const c3_sched_callback_request_t *,c3_sched_acl_capture_image_t *);
