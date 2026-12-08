#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Component state, NOT a native struct. Backed native region is96 bytes:
 * bitmap+0, foreground+4, periodic mask+8, ten8-byte rows+12, max HUS+92. */
#define C3_SCHED_SLICE_ROWS 10u
typedef struct {uint32_t period_raw;uint16_t duration_hus,opaque16;} c3_sched_slice_row_t;
typedef struct {
 c3_sched_slice_row_t rows[C3_SCHED_SLICE_ROWS];
 uint32_t generation,revision,foreground_raw,periodic_mask;
 uint16_t max_hus,opaque94;
 uint8_t background_mask,configured_rows,opaque1[3];
} c3_sched_slice_t;
typedef struct {uint32_t deadline_raw;uint16_t max_hus;bool scan_restart;} c3_sched_slice_result_t;
/* Fresh/quiescent storage only; configuration is explicit, not inferred from a
 * source symbol name. Imported raw values remain data, never live native state. */
bool c3_sched_slice_init(c3_sched_slice_t *,uint32_t generation,uint8_t configured_rows,uint16_t max_hus);
bool c3_sched_slice_import(const void *stable_env,size_t,uint32_t generation,uint8_t configured_rows,c3_sched_slice_t *);
bool c3_sched_slice_valid(const c3_sched_slice_t *);
bool c3_sched_slice_compute(const c3_sched_slice_t *,c3_sched_slice_result_t *);
/* Serialized task/offline component operations, atomic refusal and no callbacks,
 * MMIO, native pointers or allocation. Supported bg IDs0..7, fg type2,
 * periodic types3/4 with backed configured row index. Unsupported native assert/
 * truncated out-of-bounds cases refuse BEFORE mutation. scan_restart is intent
 * only, corresponding to fg-remove's conditional IP+42c call. */
bool c3_sched_slice_background(c3_sched_slice_t *,uint8_t id,bool add,c3_sched_slice_result_t *);
bool c3_sched_slice_foreground_add(c3_sched_slice_t *,uint8_t type,uint32_t deadline_raw,c3_sched_slice_result_t *);
bool c3_sched_slice_foreground_remove(c3_sched_slice_t *,uint8_t type,c3_sched_slice_result_t *);
bool c3_sched_slice_periodic_add(c3_sched_slice_t *,uint8_t type,uint8_t row,uint32_t period_raw,uint32_t duration_hus,c3_sched_slice_result_t *);
bool c3_sched_slice_periodic_remove(c3_sched_slice_t *,uint8_t type,uint8_t row,c3_sched_slice_result_t *);
