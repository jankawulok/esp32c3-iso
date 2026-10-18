#pragma once
#include "c3_radio_jobs.h"

/* Component plan only. Native ownership is supplied separately by the backend.
 * Durations include setup/end guards; no packet copies are removed. */
#define C3_SPLIT_COUNT 7u
typedef struct {
    uint32_t coarse,fine,duration_hus;
    uint8_t activity,bis_index,copy_index;
} c3_split_window_t;
typedef struct {
    c3_split_window_t window[C3_SPLIT_COUNT];
    uint32_t reserved_hus,envelope_hus,gap_hus;
} c3_split_plan_t;
bool c3_split_plan_build(const c3_radio_job_spec_t specs[C3_SPLIT_COUNT],
    uint32_t pre_hus,uint32_t audio_duration_hus,uint32_t control_duration_hus,
    c3_split_plan_t *out);
/* Move the first reservation to a future timestamp, preserving exact spacing.
 * Does not insert anything or authorize an old object to be reused. */
bool c3_split_plan_rebase(c3_split_plan_t *plan,uint32_t coarse,uint32_t fine);

/* No-radio scheduler preflight after clean playback retirement. Not a receiver. */
#if C3_CIS_RE_SPLIT_RESERVATION_PROBE
bool c3_split_reservation_probe_run(void);
#endif
