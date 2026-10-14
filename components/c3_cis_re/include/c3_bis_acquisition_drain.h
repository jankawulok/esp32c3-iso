#pragma once
#include "c3_bis_gap_sync.h"
#include "c3_adv_reassembly.h"
#include "c3_bis_rx_candidate.h"
/* Address-stable, zero initialized then bound before task startup. Sole drain
 * task calls poll: reset/pause receipts, recovered acquisition drain, pending
 * public CreateSync and post-sync scan cancellation. No waits/allocations/logs
 * added by this adapter. Host calls themselves retain existing behavior. */
typedef struct {
    c3_bis_gap_sync_t *gap;
    c3_adv_sync_assembly_t *assembly;
    atomic_uint callback_error;
    bool scan_cancelled;
} c3_bis_acquisition_drain_t;
bool c3_bis_acquisition_drain_poll(c3_bis_acquisition_drain_t *);

/* Sole drain task, while queue record is borrowed. False means no complete
 * AdvData/BIGInfo pair; result and candidate outputs remain unchanged. */
bool c3_bis_acquisition_parse_report(c3_bis_acquisition_drain_t *,
    const c3_bis_periodic_report_t *,c3_bis_rx_candidate_result_t *,
    c3_bis_rx_candidate_t *);
/* Parses announcement and applies existing source selection. True supplies ID
 * and selected receipt; false leaves both outputs unchanged. No host command. */
bool c3_bis_acquisition_select_source(c3_bis_acquisition_drain_t *,
    const c3_bis_announcement_t *,uint32_t *broadcast_id,bool *selected);

/* Optional task-side observers. Borrowed records/results valid only during call.
 * Observers must return promptly and must not reenter acquisition/reset/drain. */
typedef struct {
    void (*report)(const c3_bis_periodic_report_t *,void *);
    void (*candidate)(c3_bis_rx_candidate_result_t,const c3_bis_rx_candidate_t *,void *);
    void (*announcement)(const c3_bis_announcement_t *,void *);
    void (*source)(const c3_bis_announcement_t *,uint32_t,bool,void *);
} c3_bis_acquisition_observers_t;
/* Drain each queue's current head snapshot, at most four records per queue.
 * Sole drain task; tail released only after parser and observers return. */
bool c3_bis_acquisition_drain_records(c3_bis_acquisition_drain_t *,
    const c3_bis_acquisition_observers_t *,void *context);
