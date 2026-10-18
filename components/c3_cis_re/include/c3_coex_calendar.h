#pragma once
#include "c3_split_reservation.h"
/* Component-owned, read-only geometry. Neither a native ABI nor permission to
 * run an ACL. One concrete BIG only: canceled copies never recur next period. */
#define C3_COEX_GAP_CAPACITY 8u
typedef struct {
    c3_split_plan_t plan;
    uint64_t payload_count;
    uint32_t generation,captured_coarse,captured_fine;
    uint16_t bis_counter;
    uint8_t canceled_mask;
} c3_coex_calendar_snapshot_t;
typedef struct {uint32_t begin_hus,end_hus;} c3_coex_gap_t;
typedef struct {
    c3_coex_gap_t gap[C3_COEX_GAP_CAPACITY];
    uint64_t payload_count;
    uint32_t generation,base_coarse,base_fine;
    int32_t captured_offset_hus;
    uint32_t total_free_hus,largest_free_hus;
    uint8_t count,canceled_mask;
} c3_coex_calendar_t;
/* Caller chooses guards; zero is ideal geometry, never a safe hardware bound.
 * Setup expands each remaining BIS reservation backwards, including the NEXT
 * BIG's first reservation. Tail expands forwards. Duration of a query must
 * already include that activity's own setup/end overhead. Transactional failure.
 * Snapshot cancellation mask must come from confirmed native removal/release. */
bool c3_coex_calendar_build(const c3_coex_calendar_snapshot_t *,uint32_t setup_hus,
    uint32_t tail_hus,c3_coex_calendar_t *);
typedef enum {
    C3_COEX_FIT, C3_COEX_CONFLICT, C3_COEX_TOO_SOON, C3_COEX_OUTSIDE, C3_COEX_STALE, C3_COEX_ARGUMENT
} c3_coex_fit_t;
/* Exact generation/full counter, explicit publication lead from capture time,
 * one10ms horizon. Lead0 checks geometry for an already-programmed activity.
 * Even FIT is only geometry; no scheduler insertion or ownership authorization. */
c3_coex_fit_t c3_coex_calendar_query(const c3_coex_calendar_t *,uint32_t generation,
    uint64_t payload_count,uint32_t coarse,uint32_t fine,uint32_t duration_hus,uint32_t publication_lead_hus);
