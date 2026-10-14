#include "sdkconfig.h"
#include "c3_bis_gap_sync.h"
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include "host/ble_gap.h"
#include "c3_sync_probe.h"
#include "esp_timer.h"
#include <string.h>
#if C3_CIS_RE_NATIVE_BACKEND
#include "c3_native_gap_nimble.h"
#include "esp_ble_iso_common_api.h"
#endif
int
c3_bis_gap_sync_event(c3_bis_gap_sync_t *state,struct ble_gap_event *event)
{
    if (!state || !state->owner || !state->reports || !event) return 0;
    switch (event->type) {
    case BLE_GAP_EVENT_PERIODIC_SYNC:
#if C3_CIS_RE_NATIVE_BACKEND
        esp_ble_iso_gap_app_post_event(event->type,event);
#endif
        atomic_store_explicit(&state->status,
                              (unsigned)event->periodic_sync.status,
                              memory_order_relaxed);
        if (event->periodic_sync.status == 0) {
            atomic_store_explicit(&state->owner->fragment_sequence, 0u, memory_order_relaxed);
            atomic_fetch_add_explicit(&state->owner->sync_epoch, 1u, memory_order_release);
            c3_sync_probe_set_established(true);
            atomic_store_explicit(&state->owner->sync_handle,
                                  event->periodic_sync.sync_handle,
                                  memory_order_relaxed);
            atomic_store_explicit(&state->owner->sync_established, true,
                                  memory_order_release);
        } else {
            c3_sync_probe_set_established(false);
            atomic_store_explicit(&state->owner->sync_established, false,
                                  memory_order_release);
            atomic_store_explicit(&state->owner->sync_requested, false,
                                  memory_order_release);
        }
        break;
    case BLE_GAP_EVENT_PERIODIC_REPORT:
#if C3_CIS_RE_NATIVE_BACKEND
        esp_ble_iso_gap_app_post_event(event->type,event);
#endif
        atomic_store_explicit(&state->owner->sync_handle,
                              event->periodic_report.sync_handle,
                              memory_order_relaxed);
        atomic_store_explicit(&state->last_rssi,
                              (unsigned)(uint8_t)event->periodic_report.rssi,
                              memory_order_relaxed);
        uint32_t sequence = atomic_fetch_add_explicit(&state->owner->fragment_sequence, 1u,
                                                      memory_order_relaxed) + 1u;
        if (event->periodic_report.data_status != BLE_HCI_PERIODIC_DATA_STATUS_COMPLETE &&
            event->periodic_report.data_status != BLE_HCI_PERIODIC_DATA_STATUS_INCOMPLETE)
            atomic_fetch_add_explicit(&state->report_fail_count, 1u, memory_order_relaxed);
        {
            atomic_fetch_add_explicit(&state->report_count, 1u,
                                      memory_order_relaxed);
            (void)c3_bis_periodic_reports_publish(state->reports,event,sequence,
                atomic_load_explicit(&state->owner->sync_epoch,memory_order_acquire),
                esp_timer_get_time());
        }
        break;
    case BLE_GAP_EVENT_PERIODIC_SYNC_LOST:
#if C3_CIS_RE_NATIVE_BACKEND
        esp_ble_iso_gap_app_post_event(event->type,event);
#endif
        c3_sync_probe_set_established(false);
        atomic_store_explicit(&state->owner->sync_established, false,
                              memory_order_release);
        atomic_store_explicit(&state->owner->sync_requested, false,
                              memory_order_release);
        atomic_store_explicit(&state->owner->sync_lost_pending,true,memory_order_release);
        break;
    default:
        break;
    }
    return 0;
}

int
c3_bis_gap_scan_event(c3_bis_gap_sync_t *state,struct ble_gap_event *event)
{
    if (!state || !state->owner || !state->announcements || !event) return 0;
    if (event->type != BLE_GAP_EVENT_EXT_DISC) {
        return 0;
    }
#if C3_CIS_RE_NATIVE_BACKEND
    esp_ble_iso_gap_app_post_event(event->type,event);
#endif
    atomic_fetch_add_explicit(&state->ext_report_count, 1u,
                              memory_order_relaxed);
    (void)c3_bis_announcements_publish(state->announcements,event);
    if (event->ext_disc.periodic_adv_itvl == 0u) {
        return 0;
    }
    atomic_fetch_add_explicit(&state->ext_candidate_count, 1u,
                              memory_order_relaxed);
#if C3_CIS_RE_BROADCAST_ID >= 0 || C3_CIS_RE_NATIVE_BACKEND
    /* Requested-ID mode: callback only publishes complete bounded records.
     * Task owns parsing, candidate selection and public sync requests. */
    return 0;
#else
    if (atomic_load_explicit(&state->owner->sync_requested, memory_order_acquire)) {
        return 0;
    }
    if (atomic_load_explicit(&state->owner->sync_attempts, memory_order_relaxed) >= 3u) {
        return 0;
    }

    atomic_store_explicit(&state->owner->sync_requested, true, memory_order_release);
    c3_broadcast_source_t source={.address_type=event->ext_disc.addr.type,.sid=event->ext_disc.sid};
    memcpy(source.address,event->ext_disc.addr.val,sizeof source.address);
    if (!c3_bis_sync_request_publish(&state->owner->pending,&source))
        atomic_store_explicit(&state->owner->sync_requested,false,memory_order_release);
    return 0;
#endif
}

#endif
