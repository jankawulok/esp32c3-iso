#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component-owned observation, NOT a native controller structure. Caller must
 * obtain/serialize fresh reads, hold ACL/PA/scan admission and recheck before use. */
typedef struct {
    uint8_t count,states[10],consumer,producer;
    uint16_t valid_entries;
    uint32_t scan_env,arb_head,arb_active,arb_secondary;
} c3_handoff_idle_snapshot_t;
/* Only the evidenced stopped scan configuration in logical slot0 is admitted.
 * This predicate does not reserve records or authorize concurrent ACL/BIS. */
bool c3_handoff_retained_scan_idle(const c3_handoff_idle_snapshot_t *);
