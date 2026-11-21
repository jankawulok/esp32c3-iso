#pragma once
#include "c3_sched_remove_native.h"
typedef enum {C3_INIT_ENTRY_ARB=1,C3_INIT_ENTRY_PLAN,C3_INIT_ENTRY_ALARM,C3_INIT_ENTRY_SLICE} c3_sched_init_operation_t;
/* Own capture, NOT an rwip_param structure. Original caller initializes a
 * one-byte length to2 and a zeroed two-byte destination; ignores returned length.
 * Verified means independently qualified source/target/call, not a boolean which
 * authenticates itself. Nonzero raw status selects22500HUS fallback. */
typedef struct {uint32_t status;uint16_t value;uint8_t length;bool verified;} c3_sched_init_parameter_t;
typedef struct {uint16_t offset,max_hus;uint32_t generation,before_revision,after_revision;uint8_t reason;bool changed;} c3_sched_init_receipt_t;
/* Native reasons use low8(a0-1)<=1. No-op reasons do not require empty state.
 * Supported initializing boundary is ALL component work empty/quiescent: never
 * erases live records, programmer/callback leases or uncertain owners. Software
 * ID high-water marks survive; generation/owner epochs never reset here.
 * Pure application only; no native memory/timer/parameter call. False preserves
 * engine/out. Caller separately proves actual controller lifecycle/quiescence. */
bool c3_sched_init_entry_apply(c3_sched_engine_t *,c3_sched_init_operation_t,uintptr_t raw_reason,
 const c3_sched_init_parameter_t *,c3_sched_init_receipt_t *);
bool c3_sched_init_entry_empty(const c3_sched_engine_t *);
/* Logical model storage only: excludes live work/commands but deliberately
 * does not assert timer ownership. For frozen bootstrap staging, never a
 * substitute for empty() or permission to run/initialize native entries. */
bool c3_sched_init_entry_idle(const c3_sched_engine_t *);
/* Exact canonical archive default body; captured bytes, no target dereference.
 * This is profile evidence, not a route/lifetime authentication mechanism. */
bool c3_sched_init_default_hook(uintptr_t target,uintptr_t body_target,const uint8_t body[4]);
typedef enum {
 C3_SCHED_INSERT_HOOK_UNKNOWN=0,
 C3_SCHED_INSERT_HOOK_CANONICAL,
 C3_SCHED_INSERT_HOOK_PINNED_ROM_ZERO
} c3_sched_insert_hook_profile_t;
/* A zero ROM body identifies the measured profile. It grants no permission
 * to call, replace or preserve a reachable hook. */
c3_sched_insert_hook_profile_t c3_sched_insert_hook_profile(uintptr_t target,
 uintptr_t body_target,const uint8_t body[4]);
typedef struct {uint32_t arb,plan,alarm,slice,insert_hook;} c3_sched_init_entry_targets_t;
typedef struct {
 c3_sched_remove_native_t *owner;
 void *context;
 /* Actual frozen producers, disabled timers, quiescent IRQs/callbacks and
  * known reset generation. Driver is bounded/resident and outputs independently
  * captured evidence for both timers. Called before and after native writes. */
 bool (*lifecycle)(void *,const c3_sched_engine_t *,c3_sched_init_operation_t,uint8_t,
                   c3_sched_timer_quiescence_t *hs,c3_sched_timer_quiescence_t *hus);
 uint32_t parameter_getter,original_insert_hook;
 /* Prepared mode: independently captured tag23 getter result from zeroed16
  * destination/requested length2; immutable while bound. lifecycle must verify
  * configuration/source generation unchanged. Allows a FLASH getter identity
  * without executing it from an excluded/ISR path. No automatic fallback. */
 c3_sched_init_parameter_t parameter,parameter_observed;
 c3_sched_init_receipt_t receipt;
 c3_sched_timer_quiescence_t hs,hus;
 c3_sched_aux_image_t before,after,verify;
 uint8_t arb_before[20],arb_after[20],arb_verify[20],hook_body[4];
 bool parameter_prepared;
 /* Separate capability; absent/unknown baseline hook never blocks4INIT paths. */
 bool insert_hook_enabled;
 bool bound,busy,uncertain,retired;
} c3_sched_init_entry_native_t;
/* Default OFF TASK-only target discovery/bind. Entry saves/restores MIE and
 * inherits shared owner's ISR/default or explicitly qualified task-excluded
 * policy. Initializing reasons require empty state plus independent lifecycle
 * evidence; other reasons preserve state. No timer setter or blind owner reset.
 * Native init publication is specialized because slice init intentionally clears
 * opaque bytes which the ordinary auxiliary publisher must preserve. Cached
 * expected images update only after full independent readback. Native plan-init
 * conflict scalar is preserved exactly, including a cached stale opaque value;
 * it is not dereferenced or treated as a callback/source lifetime proof.
 * Unknown/partial native execution traps rather than inventing a return value.
 * No native routes installed, reset/wake hook supplied or firmware flashed. */
bool c3_sched_init_entry_native_targets(c3_sched_init_entry_targets_t *);
/* Task-only, MIE clear, with independently frozen entry producers.
 * Release an idle binding once. Storage stays pinned until stock readback. */
bool c3_sched_init_entry_native_release(c3_sched_init_entry_native_t *);
bool c3_sched_init_entry_native_bind(c3_sched_init_entry_native_t *,c3_sched_init_entry_targets_t *);
