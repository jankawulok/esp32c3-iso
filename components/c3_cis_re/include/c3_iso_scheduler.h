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
    C3_ISO_JOB_BLOCKED,C3_ISO_JOB_DISPATCHED,C3_ISO_JOB_UNCERTAIN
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
/* Native split start receipt. Multiple dispatched jobs may retain independent
 * descriptor leases. Caller verifies native dispatch identity and exclusion. */
bool c3_iso_scheduler_dispatch(c3_iso_scheduler_t *,uint32_t generation,uint32_t token);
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

/* Component representation of recovered C3 arbiter timer policy; NOT a native
 * ABI and does not program any timer. coarse=UINT32_MAX,fine=0 disables it.
 * Native policy clamps a pending preparation time to now+400HUS (200us),
 * subtracting prog_delay in coarse625HUS ticks. This is separate from native
 * insertion lead and RF reservation. Output unchanged on invalid input. */
typedef struct {uint32_t coarse,fine;} c3_iso_timer_target_t;
bool c3_iso_scheduler_native_timer_target(uint32_t now_coarse,uint32_t now_fine,
    bool pending,uint32_t pending_coarse,uint32_t pending_fine,uint8_t prog_delay,
    c3_iso_timer_target_t *out);

/* Recovered six-way C3 conflict relation, for shadow arbitration only.
 * Values match the native conflict-check return on valid nonambiguous times;
 * these are our request records, NOT native node declarations. Exact half-wrap
 * coarse separation is rejected. No priority, list or hardware state is changed. */
typedef enum {
    C3_ISO_REL_BEFORE=0,        /* A ends at/before B starts. */
    C3_ISO_REL_OVERLAP_RIGHT=1, /* A starts before B, ends inside/at B end. */
    C3_ISO_REL_CONTAINS=2,      /* A starts before B and ends after B. */
    C3_ISO_REL_CONTAINED=3,     /* B starts at/before A and ends at/after A. */
    C3_ISO_REL_OVERLAP_LEFT=4,  /* B starts at/before A, ends inside A. */
    C3_ISO_REL_AFTER=5          /* B ends at/before A starts. */
} c3_iso_native_relation_t;
bool c3_iso_scheduler_native_conflict(const c3_iso_sched_request_t *a,
    const c3_iso_sched_request_t *b,c3_iso_native_relation_t *out);

/* One comparison within native insertion, for shadow analysis only. Does not
 * implement deadline checks, list splicing, hooks, callbacks or radio admission.
 * option_mode is exactly the raw node+20 upper2bits, not a public BLE flag.
 * existing_active means identity with native arbiter+8, not software job state. */
typedef enum {
    C3_ISO_PAIR_STOP_BEFORE=0,C3_ISO_PAIR_WALK_AFTER,
    C3_ISO_PAIR_DISPLACE_STOP,C3_ISO_PAIR_DISPLACE_WALK,
    C3_ISO_PAIR_SHIFT,C3_ISO_PAIR_ACTIVE_STOP,C3_ISO_PAIR_ACTIVE_WALK,
    C3_ISO_PAIR_REFUSE
} c3_iso_native_pair_action_t;
bool c3_iso_scheduler_native_pair_action(c3_iso_native_relation_t relation,
    uint8_t candidate_priority,uint8_t existing_priority,bool existing_active,
    uint8_t option_mode,c3_iso_native_pair_action_t *out);
