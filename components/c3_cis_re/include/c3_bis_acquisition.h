#pragma once
#include "c3_bis_acquisition_task.h"
#include "c3_bis_crypto.h"
#include "c3_bis_plan.h"
#include "c3_bis_rx_candidate.h"
/* One fixed acquisition instance. Zero initialize before init; keep address
 * stable for host/drain/receiver lifetime. Copying after init invalidates its
 * bindings. Init is task-only, once before NimBLE callbacks/tasks can use it.
 * Resident drain has no teardown API yet. Internal fields are exposed for
 * transitional owner/diagnostic adapters; normal startup uses init/begin. */
typedef struct {
    c3_bis_acquisition_owner_t owner;
    c3_bis_periodic_reports_t reports;
    c3_bis_announcements_t announcements;
    c3_adv_sync_assembly_t assembly;
    c3_bis_gap_sync_t gap;
    c3_bis_acquisition_drain_t drain;
    c3_bis_acquisition_task_t task;
    bool bound;
} c3_bis_acquisition_t;
bool c3_bis_acquisition_init(c3_bis_acquisition_t *);
/* Read-only task-owner binding validation, including self-pointer integrity.
 * Call before acquiring native attachment; no host/controller reads. */
bool c3_bis_acquisition_bindings_valid(const c3_bis_acquisition_t *);
int c3_bis_acquisition_begin(c3_bis_acquisition_t *,
    const c3_bis_acquisition_observers_t *,void *context,void (*tick)(void *),
    uint8_t own_addr_type,bool duplicates);

/* Receiver owner only, serialized against handoff/recovery. These preserve
 * existing raw acquisition ownership gates/receipts. False retains state. */
bool c3_bis_acquisition_cancel_owned(c3_bis_acquisition_t *);
bool c3_bis_acquisition_release_owned(c3_bis_acquisition_t *);
bool c3_bis_acquisition_recover_owned(c3_bis_acquisition_t *,
    bool (*acl_idle)(void *),bool (*start_scan)(void *),void *context);
bool c3_bis_acquisition_rearm_owned(c3_bis_acquisition_t *,bool acl_idle,
    bool (*start_scan)(void *),void *context);
bool c3_bis_acquisition_disable(c3_bis_acquisition_t *);
/* Clear scan-start cache only with host scan inactive, PA released and host
 * sync-established receipt false. Does not issue any controller command. */
bool c3_bis_acquisition_prepare_rescan(c3_bis_acquisition_t *);

/* Task-only bounded host synchronization wait (0..3000 ms), then begin and
 * confirm active discovery. Native attachment must already be established.
 * Failure retains acquisition/attachment state; no implicit teardown. */
int c3_bis_acquisition_begin_ready(c3_bis_acquisition_t *,
    const c3_bis_acquisition_observers_t *,void *context,void (*tick)(void *),
    uint8_t own_addr_type,bool duplicates,uint32_t host_wait_ms);

/* Task snapshot: optional candidate requires accepted BASE; NULL allows only
 * transport diagnostics. Outputs commit together after epoch/sync recheck. */
bool c3_bis_acquisition_selected(c3_bis_acquisition_t *,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *);
bool c3_bis_acquisition_selected_security(c3_bis_acquisition_t *,c3_biginfo_t *,
    c3_bis_plan_t *,c3_bis_rx_candidate_t *,c3_biginfo_security_t *);
/* Bounded250ms opportunity for a subsequent announcement. Does not replace
 * selected snapshot or guarantee freshness. Returns observed progress/change;
 * false includes expiry/invalid state. Revalidate after PA release for handoff. */
bool c3_bis_acquisition_wait_progress(c3_bis_acquisition_t *,
    const c3_biginfo_t *,uint32_t wait_ms);

/* Blocking owner-task selection loop. service executes once per pass and must
 * return WAITING, CANCELLED or FAILED. It may service recovery/native commands;
 * never reenter this wait. timeout_ms=0 waits continuously; max bound10000ms.
 * Cancellation returns before selection; caller owns cancellation receipts. */
typedef enum {
    C3_BIS_ACQUISITION_WAITING, C3_BIS_ACQUISITION_READY,
    C3_BIS_ACQUISITION_CANCELLED, C3_BIS_ACQUISITION_FAILED,
    C3_BIS_ACQUISITION_TIMEOUT
} c3_bis_acquisition_wait_result_t;
c3_bis_acquisition_wait_result_t c3_bis_acquisition_wait_selected(
    c3_bis_acquisition_t *,c3_biginfo_t *,c3_bis_plan_t *,c3_bis_rx_candidate_t *,
    uint32_t timeout_ms,c3_bis_acquisition_wait_result_t (*service)(void *),void *);

/* Stop only the caller-specified owned advertising set before reacquisition
 * reset; confirm NimBLE inactive state. This backend admits only instance0.
 * Failure retains state; caller must analyze before retrying/resetting. */
bool c3_bis_acquisition_rearm_advertising_owned(c3_bis_acquisition_t *,
    uint8_t instance,bool acl_idle,bool (*restart)(void *),void *context);
