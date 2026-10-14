#pragma once
#include "c3_bis_acquisition_owner.h"
#include "c3_bis_periodic_reports.h"
/* Fixed callback adapter. Zero counters and bind address-stable owner/queue
 * before registering GAP callbacks. GAP host is sole producer. Owner lifecycle
 * and drain remain external; no allocation/logging in this adapter. */
typedef struct {
    c3_bis_acquisition_owner_t *owner;
    c3_bis_periodic_reports_t *reports;
    c3_bis_announcements_t *announcements;
    atomic_uint status,report_count,report_fail_count,last_rssi;
    atomic_uint ext_report_count,ext_candidate_count;
} c3_bis_gap_sync_t;
int c3_bis_gap_sync_event(c3_bis_gap_sync_t *,struct ble_gap_event *);
int c3_bis_gap_scan_event(c3_bis_gap_sync_t *,struct ble_gap_event *);
