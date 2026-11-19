#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "c3_queue_retirement.h"
#define C3_SCHED_PROGRAM_OBSERVE_SLOTS 16u
#define C3_SCHED_PROGRAM_OBSERVE_BYTES 259u
/* Complete caller-stabilized KNOWN queue prefix (16 slots +3 header bytes).
 * NOT a claim about entire native environment size or a C native layout;
 * no hardware event descriptor, source record or backing identity is captured. */
typedef struct {uint8_t raw[C3_SCHED_PROGRAM_OBSERVE_BYTES];} c3_sched_program_snapshot_t;
typedef struct {
 uint32_t coarse_raw,callback_raw,token_raw;
 uint8_t valid_raw,opaque13,opaque14,opaque15;
} c3_sched_program_slot_t;
typedef enum {
 C3_PROGRAM_OBS_NONE=0,C3_PROGRAM_OBS_ONE,C3_PROGRAM_OBS_UNKNOWN
} c3_sched_program_change_t;
typedef struct {
 c3_sched_program_change_t change;
 uint8_t slot;
 c3_sched_program_slot_t entry;
 c3_queue_retirement_t before,after;
 /* Both headers have producer=(consumer+count)&15. False can be a valid
  * sparse native queue; the existing contiguous-only lease matcher will refuse. */
 bool contiguous;
} c3_sched_program_observation_t;
/* Copy only after caller establishes original lifetime and stable serialization.
 * Neither this copy nor a before/after comparison can exclude intervening ABA.
 * False preserves output. No native memory access or allocation. */
bool c3_sched_program_snapshot_decode(const void *,size_t,c3_sched_program_snapshot_t *);
bool c3_sched_program_snapshot_slot(const c3_sched_program_snapshot_t *,unsigned,c3_sched_program_slot_t *);
/* ONE: one exact observed push/pop, including exact callback/token/slot image.
 * NONE: complete images identical, not proof of no intermediate push/pop or RF
 * work. UNKNOWN: malformed/sparse-unexplained/multi/foreign mutation or incomplete
 * transition. No backing is inferred. Caller MUST supply controlled observation
 * scope/serialization and independently proven physical source lease.
 * Return false only for invalid/aliased arguments; output stays unchanged then.
 * For UNKNOWN, all receipt fields are zero and cannot authorize retirement. */
bool c3_sched_program_observe_publish(const c3_sched_program_snapshot_t *,
 const c3_sched_program_snapshot_t *,c3_sched_program_observation_t *);
bool c3_sched_program_observe_pop(const c3_sched_program_snapshot_t *,
 const c3_sched_program_snapshot_t *,c3_sched_program_observation_t *);

/* Exact ONE retirement by native skip's state6 branch, possibly non-head.
 * hardware_word is a caller-copied selected hardware descriptor halfword;
 * caller separately proves its identity/time and exclusive pre/post scope.
 * Supports unchanged producer OR the native two-to-one scan-end producer
 * normalization to after.consumer+1. Other callback-driven header changes and
 * complex/multiple transitions stay UNKNOWN; no native skip is called. */
bool c3_sched_program_observe_skip(const c3_sched_program_snapshot_t *,
 const c3_sched_program_snapshot_t *,unsigned selected,uint16_t hardware_word,
 c3_sched_program_observation_t *);
