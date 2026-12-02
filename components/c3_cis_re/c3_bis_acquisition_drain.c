#include "sdkconfig.h"
#include "c3_bis_acquisition_drain.h"
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include "host/ble_gap.h"
#include "c3_sync_probe.h"
#include "c3_bis_rx_candidate.h"
#include "c3_bis_receiver.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#if C3_CIS_RE_NATIVE_BACKEND
#include "c3_native_gap_nimble.h"
#endif
static int drain_sync_event(struct ble_gap_event *event,void *arg)
{ return c3_bis_gap_sync_event(arg,event); }
bool c3_bis_acquisition_drain_poll(c3_bis_acquisition_drain_t *state)
{
    if (!state || !state->gap || !state->gap->owner || !state->gap->reports ||
        !state->gap->announcements || !state->assembly || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    if (atomic_exchange_explicit(&state->gap->owner->reset_request, false, memory_order_acquire)) {
        bool reset_ok = !atomic_load_explicit(&state->gap->owner->sync_established, memory_order_acquire) &&
            !ble_gap_disc_active() && c3_sync_probe_reset_candidate();
        if (reset_ok) {
            /* This task owns all drains/assembly/publication. Producers have
             * stopped; discard old records before allowing fresh discovery. */
            atomic_store(&state->gap->reports->tail, atomic_load(&state->gap->reports->head));
            atomic_store(&state->gap->announcements->tail, atomic_load(&state->gap->announcements->head));
            c3_bis_sync_request_reset(&state->gap->owner->pending);
            atomic_store(&state->gap->owner->sync_requested, false);
            c3_bis_rx_candidate_reset();
            atomic_store(&state->gap->owner->sync_attempts, 0u);
            atomic_store(&state->gap->owner->sync_lost_pending,false);
            atomic_fetch_add(&state->gap->owner->sync_epoch, 1u);
            memset(state->assembly, 0, sizeof *state->assembly);
            state->scan_cancelled = false;
        }
        atomic_store_explicit(&state->gap->owner->reset_receipt, reset_ok ? 1u : 2u, memory_order_release);
    }
    if (atomic_exchange_explicit(&state->gap->owner->pause_request,false,memory_order_acquire))
        atomic_store_explicit(&state->gap->owner->pause_receipt,true,memory_order_release);
    c3_sync_probe_drain();
    c3_broadcast_source_t request_source;
    if (c3_bis_sync_request_take(&state->gap->owner->pending,&request_source) &&
        atomic_load_explicit(&state->gap->owner->enabled, memory_order_acquire)) {
        const struct ble_gap_periodic_sync_params params = {
            .skip = 0,
            /* Public API units10ms. Continuous discovery tolerates2s
             * PA silence before GAP reports lost sync and main reacquires. */
            .sync_timeout = C3_CIS_RE_RX_SESSIONS == 0 ? 200 : 1000,
            .reports_disabled = 0,
        };
        /* Stock C3 sync creation installs a scan acceptance context.
         * Keep scanning until SyncInfo arrives and sync is established;
         * see examples/bluetooth/nimble/ble_periodic_sync/main/main.c.
         */
        ble_addr_t request_addr={.type=request_source.address_type};
        memcpy(request_addr.val,request_source.address,sizeof request_addr.val);
        int rc = ble_gap_periodic_adv_sync_create(&request_addr,
                                  request_source.sid, &params,
                                  drain_sync_event, state->gap);
        if (rc != 0) {
            atomic_store_explicit(&state->gap->owner->sync_requested, false,
                                  memory_order_release);
            atomic_store_explicit(&state->callback_error, (unsigned)rc,
                                  memory_order_relaxed);
        }
        atomic_fetch_add_explicit(&state->gap->owner->sync_attempts, 1u,
                                  memory_order_relaxed);
    }
    bool established = atomic_load_explicit(&state->gap->owner->sync_established,
                                            memory_order_acquire);
    if (established && !state->scan_cancelled) {
#if C3_CIS_RE_NATIVE_BACKEND
        int rc = c3_native_gap_scan_stop();
#else
        int rc = ble_gap_disc_cancel();
#endif
        state->scan_cancelled = rc == 0 || rc == BLE_HS_EALREADY;
        if (!state->scan_cancelled) {
            atomic_store_explicit(&state->callback_error, (unsigned)rc,
                                  memory_order_relaxed);
        }
    }
    return true;
}

bool c3_bis_acquisition_parse_report(c3_bis_acquisition_drain_t *state,
    const c3_bis_periodic_report_t *record,c3_bis_rx_candidate_result_t *result,
    c3_bis_rx_candidate_t *candidate)
{
    if (!state || !state->gap || !state->gap->owner || !state->assembly ||
        !record || !result || !candidate || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    const uint8_t *assembled=NULL;size_t length=0;
    c3_adv_result_t assembly=c3_adv_sync_assembly_feed(state->assembly,
        atomic_load_explicit(&state->gap->owner->sync_epoch,memory_order_acquire),
        record->epoch,record->handle,record->sequence,(uint64_t)record->timestamp_us,
        record->status,record->length==record->copied ? record->data : NULL,
        record->length,&assembled,&length);
    if (assembly!=C3_ADV_COMPLETE || !length) return false;
    c3_biginfo_t info;c3_bis_plan_t plan;
    if (!c3_sync_probe_get_bis_candidate_security(&info,&plan,NULL)) return false;
    *result=c3_bis_rx_candidate_offer(assembled,length,&info,candidate);
    return true;
}
bool c3_bis_acquisition_select_source(c3_bis_acquisition_drain_t *state,
    const c3_bis_announcement_t *record,uint32_t *broadcast_id,bool *selected)
{
    if (!state || !state->gap || !state->gap->owner || !record || !broadcast_id ||
        !selected || xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    uint32_t id;
    if (!record->copied || record->copied>sizeof record->data ||
        c3_broadcast_find_ad(record->data,record->copied,&id)!=C3_BASE_OK) return false;
    *broadcast_id=id;*selected=false;
#if C3_CIS_RE_BROADCAST_ID >= 0 || C3_CIS_RE_NATIVE_BACKEND || C3_CIS_RE_FIRST_BROADCAST
    c3_broadcast_source_t source={.address_type=record->address_type,.sid=record->sid};
    memcpy(source.address,record->address,sizeof source.address);
    c3_bis_acquisition_owner_t *owner=state->gap->owner;
    if (atomic_load_explicit(&owner->enabled,memory_order_acquire) &&
        c3_bis_receiver_source_matches(id,&source) && record->periodic_interval &&
        record->sid<=15u && !atomic_load_explicit(&owner->sync_requested,memory_order_acquire) &&
        (C3_CIS_RE_RX_SESSIONS==0 || atomic_load_explicit(&owner->sync_attempts,memory_order_relaxed)<3u)) {
        atomic_store_explicit(&owner->sync_requested,true,memory_order_release);
        *selected=c3_bis_sync_request_publish(&owner->pending,&source);
        if (!*selected) atomic_store_explicit(&owner->sync_requested,false,memory_order_release);
    }
#endif
    return true;
}

bool c3_bis_acquisition_drain_records(c3_bis_acquisition_drain_t *state,
    const c3_bis_acquisition_observers_t *observers,void *context)
{
    if (!state || !state->gap || !state->gap->owner || !state->assembly ||
        !state->gap->reports || !state->gap->announcements || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    c3_bis_periodic_reports_t *reports=state->gap->reports;
    unsigned tail=atomic_load_explicit(&reports->tail,memory_order_relaxed);
    unsigned head=atomic_load_explicit(&reports->head,memory_order_acquire);
    while(tail!=head) {
        const c3_bis_periodic_report_t *record=&reports->records[tail&3u];
        if(observers && observers->report) observers->report(record,context);
        c3_bis_rx_candidate_t candidate;c3_bis_rx_candidate_result_t result;
        if(c3_bis_acquisition_parse_report(state,record,&result,&candidate) &&
            observers && observers->candidate)
            observers->candidate(result,result==C3_BIS_RX_CANDIDATE_ACCEPTED ? &candidate : NULL,context);
        atomic_store_explicit(&reports->tail,++tail,memory_order_release);
    }
    c3_bis_announcements_t *announcements=state->gap->announcements;
    tail=atomic_load_explicit(&announcements->tail,memory_order_relaxed);
    head=atomic_load_explicit(&announcements->head,memory_order_acquire);
    while(tail!=head) {
        const c3_bis_announcement_t *record=&announcements->records[tail&3u];
        if(observers && observers->announcement) observers->announcement(record,context);
        uint32_t id;bool selected;
        if(c3_bis_acquisition_select_source(state,record,&id,&selected) &&
            observers && observers->source) observers->source(record,id,selected,context);
        atomic_store_explicit(&announcements->tail,++tail,memory_order_release);
    }
    return true;
}
#endif
