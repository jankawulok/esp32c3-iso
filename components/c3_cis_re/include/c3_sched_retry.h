#pragma once
#include "c3_sched_bridge.h"
/* Component staging protocol, NOT a native ABI or installer. */
typedef struct {
 c3_sched_key_t key;
 uint16_t options; /* recovered node+20 */
 uint32_t latest_coarse; /* recovered node+12 */
} c3_sched_retry_metadata_t;
typedef struct {
 c3_sched_key_t key;
 uint16_t options;
 uint32_t coarse;
 uint8_t priority;
 bool reinserted;
} c3_sched_retry_update_t;
typedef struct {
 c3_sched_retry_update_t updates[C3_ISO_SCHED_CAPACITY];
 uint8_t count,reinserted;
 bool software_interrupt_needed;
} c3_sched_retry_result_t;
typedef struct {
 c3_sched_bridge_t bridge;
 c3_iso_shadow_retry_node_t pending[C3_ISO_SCHED_CAPACITY];
 c3_iso_shadow_retry_node_t deferred[C3_ISO_SCHED_CAPACITY];
 c3_iso_shadow_retry_pass_t pass;
 c3_iso_sched_request_t blockers[C3_ISO_SCHED_CAPACITY];
 c3_sched_retry_result_t result;
} c3_sched_retry_workspace_t;
typedef enum {C3_SCHED_RETRY_PASS_UNKNOWN=0,C3_SCHED_RETRY_PASS_ROM_REV3=1}
 c3_sched_retry_evidence_t;
typedef enum {C3_SCHED_RETRY_INVALID=0,C3_SCHED_RETRY_OK,
 C3_SCHED_RETRY_UNSUPPORTED} c3_sched_retry_status_t;
/* Serialized transaction. Metadata must cover EXACTLY the pending suffix
 * starting at inserted plus the original deferred FIFO, uniquely by key.
 * The prefix and active/programmed/callback records are preserved. All affected
 * records require sole arbiter ownership. Pending cancellation dispatch refuses.
 * Success publishes bridge and per-deferred-key updates together; caller must
 * apply every update, including aging of entries that remain deferred.
 * Unknown instruction profile refuses explicitly. Scratch may change on error;
 * target and result do not. All four regions must be disjoint. No native writes,
 * interrupt request, callback, pointer dereference or allocation occurs. */
c3_sched_retry_status_t c3_sched_retry_apply(c3_sched_bridge_t *,c3_sched_key_t inserted,
 const c3_sched_retry_metadata_t *,unsigned metadata_count,c3_sched_retry_evidence_t,
 c3_sched_retry_result_t *,c3_sched_retry_workspace_t *);
