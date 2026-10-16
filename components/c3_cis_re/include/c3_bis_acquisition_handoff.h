#pragma once
#include "c3_bis_acquisition.h"
#include "c3_bis_handoff.h"
/* Receiver owner only, after confirmed selection. Callback bridge allows native
 * announcement/BIG request before PA release and queued PA-loss drain after it.
 * No decoder, RX scheduling, allocation, or implicit cleanup on failure.
 * A failed release/reset retains state and the stage for analysis. */
typedef enum {
    C3_BIS_HANDOFF_ARGUMENT, C3_BIS_HANDOFF_REQUEST, C3_BIS_HANDOFF_RELEASE,
    C3_BIS_HANDOFF_NOTIFY, C3_BIS_HANDOFF_REFRESH, C3_BIS_HANDOFF_PREPARE,
    C3_BIS_HANDOFF_READY
} c3_bis_acquisition_handoff_stage_t;
typedef struct {
    c3_bis_acquisition_t *acquisition;
    bool (*before_release)(const c3_biginfo_t *,const c3_bis_rx_candidate_t *,uint16_t,void *);
    bool (*after_release)(void *);
    /* Optional final snapshot admission after drain, before controller reset.
     * False retains released state; no radio preparation follows. */
    bool (*after_refresh)(const c3_biginfo_t *,const c3_bis_rx_candidate_t *,void *);
    bool (*acl_idle)(void *);
    void *context;
    uint32_t lead_hus;
} c3_bis_acquisition_handoff_t;
typedef struct {
    c3_bis_acquisition_handoff_stage_t stage;
    uint32_t coarse,fine;
} c3_bis_acquisition_handoff_result_t;
bool c3_bis_acquisition_handoff_run(const c3_bis_acquisition_handoff_t *,
    c3_biginfo_t *,c3_bis_plan_t *,c3_bis_rx_candidate_t *,
    c3_bis_acquisition_handoff_result_t *);
