#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Internal component scheduler; applications keep using official ISO headers.
 * NOT a native ABI. Caller provides serialization.
 * Experimental split dispatch uses IRAM code under controller serialization;
 * callback WCET/stack bounds and general ACL coexistence remain unqualified.
 * Planning only: no MMIO, callbacks, native scheduler calls or allocation.
 * Clock is modulo (625 << 28) half-microseconds. Horizons must be < half-wrap.
 * Native ACL ranges are protected; this core never preempts or moves them.
 * Durations are restricted to the recovered625..400000HUS native range. */
#define C3_ISO_SCHED_CAPACITY 8u
#define C3_ISO_SCHED_BLOCKS 2u
#define C3_ISO_SCHED_WRAP (UINT64_C(625) << 28)
typedef enum {
    C3_ISO_JOB_PENDING=1,C3_ISO_JOB_PUBLISHED,C3_ISO_JOB_ACTIVE,
    C3_ISO_JOB_RETIRED,C3_ISO_JOB_EXPIRED,C3_ISO_JOB_CANCELED,
    C3_ISO_JOB_BLOCKED,C3_ISO_JOB_UNCERTAIN
} c3_iso_job_state_t;
typedef struct {
    uint64_t start_hus,payload_count;
    uint32_t duration_hus,token;
    uint8_t bis,copy,priority; /* bis0=control;bis1/2=audio;copy0..2 */
} c3_iso_sched_request_t;
typedef struct {uint64_t start_hus;uint32_t duration_hus;} c3_iso_sched_block_t;
typedef struct {c3_iso_sched_request_t request;c3_iso_job_state_t state;} c3_iso_sched_entry_t;
typedef struct {
    c3_iso_sched_entry_t entries[C3_ISO_SCHED_CAPACITY];
    uint32_t generation;
    uint8_t count;
} c3_iso_scheduler_t;

/* Statically initialize with {0}. Load is transactional; unresolved published,
 * active or uncertain jobs prohibit replacement. Tokens must be nonzero and
 * distinct in a batch. Generation must advance; stale callbacks supply it. */
bool c3_iso_scheduler_load(c3_iso_scheduler_t *,uint32_t generation,
    const c3_iso_sched_request_t *,unsigned count,
    const c3_iso_sched_block_t *,unsigned blocks,uint64_t now,uint32_t lead_hus);
/* Same transaction with caller-owned fixed scratch, avoiding a whole scheduler
 * object on the ISR stack. Scratch may change on failure; target does not.
 * Scratch must not overlap target, request array or protected-block array. */
bool c3_iso_scheduler_load_workspace(c3_iso_scheduler_t *,uint32_t generation,
    const c3_iso_sched_request_t *,unsigned count,
    const c3_iso_sched_block_t *,unsigned blocks,uint64_t now,uint32_t lead_hus,
    c3_iso_scheduler_t *workspace);
/* Expires only unsubmitted jobs. Picks earliest eligible request, then priority
 * and token for ties. Does not publish or transfer native ownership. */
bool c3_iso_scheduler_peek(c3_iso_scheduler_t *,uint64_t now,uint32_t lead_hus,
    c3_iso_sched_request_t *out);
bool c3_iso_scheduler_publish(c3_iso_scheduler_t *,uint32_t generation,uint32_t token);
/* Backend gate: refresh time immediately before submission. A late pending job
 * expires without consuming later copies. Success reserves software ownership
 * conservatively; backend refusal needs an independent retirement receipt or
 * UNCERTAIN state. No native submission or ownership proof occurs here. */
bool c3_iso_scheduler_publish_at(c3_iso_scheduler_t *,uint32_t generation,
    uint32_t token,uint64_t now,uint32_t lead_hus);
bool c3_iso_scheduler_activate(c3_iso_scheduler_t *,uint32_t generation,uint32_t token);
/* A backend refusal whose ownership is not yet proven stays UNCERTAIN. */
bool c3_iso_scheduler_uncertain(c3_iso_scheduler_t *,uint32_t generation,uint32_t token);
/* Receipt is supplied only after the backend independently proves quiescence.
 * This function does not verify a native queue or authorize any radio write. */
bool c3_iso_scheduler_retire(c3_iso_scheduler_t *,uint32_t generation,uint32_t token,bool receipt);
bool c3_iso_scheduler_cancel(c3_iso_scheduler_t *,uint32_t generation,uint32_t token);
/* Discard only an unsubmitted model batch. Does not prove native absence;
 * backend must separately prove it made zero submission calls. */
bool c3_iso_scheduler_abandon(c3_iso_scheduler_t *,uint32_t generation);
unsigned c3_iso_scheduler_cancel_copies(c3_iso_scheduler_t *,uint32_t generation,
    uint8_t bis,uint64_t payload_count);
/* Exact recovered native insert reference arithmetic; not sufficient for
 * admission (priority/conflicts/hooks/ownership still apply). */
bool c3_iso_scheduler_native_earliest(uint32_t coarse,uint32_t fine,
    uint8_t prog_delay,uint64_t *out);

/* Refresh independently captured protected intervals before publication.
 * Only PENDING jobs may become BLOCKED. A conflict with PUBLISHED, ACTIVE or
 * UNCERTAIN ownership rejects the whole update without changing the model.
 * BLOCKED jobs are not revived by a later snapshot. Geometry only: caller must
 * validate ACL identity/freshness and serialize refresh with native submission. */
bool c3_iso_scheduler_protect(c3_iso_scheduler_t *,uint32_t generation,
    const c3_iso_sched_block_t *,unsigned blocks,uint64_t now);

/* Seven-job split adapter contract: ordered BIS1 copies0..2, BIS2 copies0..2,
 * then control. Before any native submission, select pending jobs and record
 * never-submitted terminal omissions. Requires a receive opportunity per BIS
 * and control. Does not change state or authorize native ownership release. */
bool c3_iso_scheduler_split_selection(const c3_iso_scheduler_t *,uint32_t generation,
    uint8_t *first,uint8_t *omitted);
