#pragma once
#include "c3_radio_jobs.h"

/* Component-owned reservation policy, not a controller object layout.
 * All operations require the same serialization as c3_radio_jobs. */
typedef struct {
    uint32_t token[C3_RADIO_JOB_CAPACITY];
    uint8_t eof_mask, retired_mask, count;
    bool prepared, reservation_owned, blocked;
} c3_radio_group_t;

/* Snapshot an already-prepared pair or three-job set; does not publish either job. */
bool c3_radio_group_begin(c3_radio_group_t *group, const c3_radio_jobs_t *pool);
/* Backend supplies a verified matching active-dispatch receipt. */
bool c3_radio_group_acquire(c3_radio_group_t *group, bool dispatch_matches);
/* Per-job EOF is distinct from shared arbiter release. The backend must first
 * drain/retire matching RX descriptors. Only raw EOF0/1 is accepted. */
bool c3_radio_group_eof(c3_radio_group_t *group, c3_radio_jobs_t *pool,
                        uint32_t token, uint32_t raw_status);
/* Called AFTER the native end handler; ambiguous receipt blocks the group. */
bool c3_radio_group_retire(c3_radio_group_t *group, c3_radio_jobs_t *pool,
                           uint32_t token, bool receipt_confirmed);
bool c3_radio_group_can_release(const c3_radio_group_t *group,
                                const c3_radio_jobs_t *pool);
/* Backend releases arbiter only after can_release, then supplies the observed
 * active-object→zero transition. A return0 alone is not sufficient. */
bool c3_radio_group_released(c3_radio_group_t *group,
                             const c3_radio_jobs_t *pool, bool dispatch_cleared);
/* Stop receipt after release: all exact job generations retired and the
 * backend observed its own dispatch clear and deliberately did not requeue.
 * Unrelated controller queue entries need not disappear. No native reads. */
bool c3_radio_group_stop_retired(const c3_radio_group_t *group,
    const c3_radio_jobs_t *pool,bool dispatch_cleared,bool not_requeued);

/* Explicit first/middle layout; default begin retains first/third validation. */
bool c3_radio_group_begin_adjacent(c3_radio_group_t *group, const c3_radio_jobs_t *pool);

/* Observed skip4 terminal only; no native retirement/reuse is implied. */
bool c3_radio_group_skipped(c3_radio_group_t *group, c3_radio_jobs_t *pool, uint32_t token, uint32_t raw_status);

/* Future copy omitted before native publication. Backend must first prove its
 * pending reservation was removed. This cannot cancel PUBLISHING/QUEUED work
 * or an RX claim. No EOF/native retirement is fabricated for published work.
 * Caller serializes reservation receipt, publication and this transition. */
bool c3_radio_group_cancel_unpublished(c3_radio_group_t *group,
    c3_radio_jobs_t *pool,uint32_t token,bool reservation_removed);

/* Candidate mask only, after caller accepted the exact source packet. Never
 * includes control, another payload/BIS or any entry whose publication began. */
uint8_t c3_radio_group_cancel_candidates(const c3_radio_group_t *,
    const c3_radio_jobs_t *,uint32_t accepted_source_token);
