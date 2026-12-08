#pragma once
#include "c3_sched_slice.h"
/* Raw register adapter for seven pinned C3 slice entries; component signatures,
 * not native function declarations. No address dereference or route installation.
 * INIT is deliberately absent: importing parameter limits/reset reason needs a
 * separately qualified lifecycle transaction. */
typedef enum {
 C3_SLICE_ENTRY_COMPUTE=1,C3_SLICE_ENTRY_BG_ADD,C3_SLICE_ENTRY_BG_REMOVE,
 C3_SLICE_ENTRY_FG_ADD,C3_SLICE_ENTRY_FG_REMOVE,
 C3_SLICE_ENTRY_PER_ADD,C3_SLICE_ENTRY_PER_REMOVE
} c3_sched_slice_entry_operation_t;
typedef struct {
 c3_sched_slice_result_t result;
 uint32_t generation,before_revision,after_revision;
 uint16_t route_offset;
 /* All seven native entries have no supported return-value contract. This is
  * success of our adapter, never an invented native a0 status. */
 bool mutated;
} c3_sched_slice_entry_receipt_t;
/* Caller supplies serialized state and a0..a3 raw snapshots, all RV32-width.
 * Background IDs0..7, foreground type2, periodic type3/4 and backed rows only.
 * Full raw type/index values are checked BEFORE narrowing; periodic duration
 * intentionally keeps the evidenced low16(a3). Unused registers are ignored
 * after width validation. False preserves state and receipt. On success the
 * caller must publish the new slice image; scan_restart must be serviced by a
 * qualified native route before the native FG_REMOVE entry can return.
 * Never clear/undo a committed model after uncertain publication. */
bool c3_sched_slice_entry_apply(c3_sched_slice_t *,c3_sched_slice_entry_operation_t,
 const uintptr_t registers[4],c3_sched_slice_entry_receipt_t *);
