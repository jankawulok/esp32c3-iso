#include "sdkconfig.h"
#include "c3_bis_acquisition.h"
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TEST
#include "host/ble_gap.h"
#include "c3_sync_probe.h"
bool c3_bis_acquisition_bindings_valid(const c3_bis_acquisition_t *state)
{
    return state && state->bound && state->gap.owner==&state->owner &&
        state->gap.reports==&state->reports && state->gap.announcements==&state->announcements &&
        state->drain.gap==&state->gap && state->drain.assembly==&state->assembly;
}
bool c3_bis_acquisition_init(c3_bis_acquisition_t *state)
{
    if (!state || state->bound || state->task.handle || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    state->gap.owner=&state->owner;
    state->gap.reports=&state->reports;state->gap.announcements=&state->announcements;
    state->drain.gap=&state->gap;state->drain.assembly=&state->assembly;
    state->bound=true;
    return true;
}
int c3_bis_acquisition_begin(c3_bis_acquisition_t *state,
    const c3_bis_acquisition_observers_t *observers,void *context,void (*tick)(void *),
    uint8_t own_addr_type,bool duplicates)
{
    if (!c3_bis_acquisition_bindings_valid(state)) return BLE_HS_EINVAL;
    return c3_bis_acquisition_start(&state->task,&state->drain,observers,context,
                                  tick,own_addr_type,duplicates);
}

bool c3_bis_acquisition_cancel_owned(c3_bis_acquisition_t *state)
{
    if (!c3_bis_acquisition_bindings_valid(state)) return false;
    const c3_bis_acquisition_state_t view=c3_bis_acquisition_owner_state(&state->owner);
    return c3_bis_acquisition_cancel(&view);
}
bool c3_bis_acquisition_release_owned(c3_bis_acquisition_t *state)
{
    if (!c3_bis_acquisition_bindings_valid(state)) return false;
    return c3_bis_acquisition_release_for_rx(&state->owner.enabled,
        &state->owner.sync_established,&state->owner.sync_handle);
}
bool c3_bis_acquisition_recover_owned(c3_bis_acquisition_t *state,
    bool (*acl_idle)(void *),bool (*start_scan)(void *),void *context)
{
    if (!c3_bis_acquisition_bindings_valid(state)) return false;
    return c3_bis_acquisition_recover(&state->owner.enabled,
        &state->owner.reset_request,&state->owner.reset_receipt,acl_idle,start_scan,context);
}
bool c3_bis_acquisition_rearm_owned(c3_bis_acquisition_t *state,bool acl_idle,
    bool (*start_scan)(void *),void *context)
{
    if (!c3_bis_acquisition_bindings_valid(state)) return false;
    return c3_bis_reacquire(acl_idle,&state->owner.reset_request,
        &state->owner.reset_receipt,start_scan,context);
}
bool c3_bis_acquisition_disable(c3_bis_acquisition_t *state)
{
    if (!c3_bis_acquisition_bindings_valid(state) || xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return false;
    atomic_store_explicit(&state->owner.enabled,false,memory_order_release);
    return true;
}
bool c3_bis_acquisition_prepare_rescan(c3_bis_acquisition_t *state)
{
    if (!c3_bis_acquisition_bindings_valid(state) || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        !ble_hs_synced() || ble_gap_disc_active() || !c3_sync_probe_activity_released() ||
        atomic_load_explicit(&state->owner.sync_established,memory_order_acquire) ||
        atomic_load_explicit(&state->task.failed,memory_order_acquire)) return false;
    state->task.scan_started=false;
    return true;
}
int c3_bis_acquisition_begin_ready(c3_bis_acquisition_t *state,
    const c3_bis_acquisition_observers_t *observers,void *context,void (*tick)(void *),
    uint8_t own_addr_type,bool duplicates,uint32_t host_wait_ms)
{
    if (!c3_bis_acquisition_bindings_valid(state) || host_wait_ms>3000u ||
        own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT) return BLE_HS_EINVAL;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return BLE_HS_EOS;
    const TickType_t budget=pdMS_TO_TICKS(host_wait_ms);
    const TickType_t started=xTaskGetTickCount();
    while (!ble_hs_synced()) {
        TickType_t elapsed=xTaskGetTickCount()-started;
        if (elapsed>=budget) return BLE_HS_ENOTSYNCED;
        TickType_t delay=pdMS_TO_TICKS(10);
        if (!delay) delay=1;
        if (delay>budget-elapsed) delay=budget-elapsed;
        vTaskDelay(delay);
    }
    int rc=c3_bis_acquisition_begin(state,observers,context,tick,own_addr_type,duplicates);
    if (rc) return rc;
    return ble_hs_synced() && ble_gap_disc_active() ? 0 : BLE_HS_EOS;
}
bool c3_bis_acquisition_selected_security(c3_bis_acquisition_t *state,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_biginfo_security_t *security)
{
    if (!c3_bis_acquisition_bindings_valid(state) || !info || !plan || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    unsigned epoch=atomic_load_explicit(&state->owner.sync_epoch,memory_order_acquire);
    if (!atomic_load_explicit(&state->owner.sync_established,memory_order_acquire)) return false;
    c3_biginfo_t selected_info;
    c3_bis_plan_t selected_plan;
    c3_bis_rx_candidate_t selected_candidate;
    c3_biginfo_security_t selected_security={0};
    if (!c3_sync_probe_get_bis_candidate_security(&selected_info,&selected_plan,&selected_security)) return false;
    if (candidate && (!c3_bis_rx_candidate_get(&selected_candidate) ||
        !c3_bis_rx_candidate_refresh(&selected_candidate,&selected_info,&selected_candidate))) return false;
    if (!atomic_load_explicit(&state->owner.sync_established,memory_order_acquire) ||
        epoch!=atomic_load_explicit(&state->owner.sync_epoch,memory_order_acquire)) return false;
    *info=selected_info;*plan=selected_plan;
    if (candidate) *candidate=selected_candidate;
    if (security) *security=selected_security;
    return true;
}
bool c3_bis_acquisition_selected(c3_bis_acquisition_t *state,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate)
{
    c3_biginfo_security_t sec={0};
    if (!c3_bis_acquisition_selected_security(state,info,plan,candidate,&sec)) return false;
    return !sec.encrypted;
}
bool c3_bis_acquisition_wait_progress(c3_bis_acquisition_t *state,
    const c3_biginfo_t *selected,uint32_t wait_ms)
{
    if (!c3_bis_acquisition_bindings_valid(state) || !selected || wait_ms>250u || xPortInIsrContext() ||
        !xTaskGetCurrentTaskHandle()) return false;
    TickType_t begin=xTaskGetTickCount(),budget=pdMS_TO_TICKS(wait_ms);
    for (;;) {
        c3_biginfo_t recent;c3_bis_plan_t ignored;
        if (c3_bis_acquisition_selected(state,&recent,&ignored,NULL) &&
            (!c3_biginfo_same_transport(selected,&recent) ||
             (c3_biginfo_not_older(selected,&recent) && recent.payload_count!=selected->payload_count))) return true;
        TickType_t elapsed=xTaskGetTickCount()-begin;
        if (elapsed>=budget) return false;
        TickType_t delay=pdMS_TO_TICKS(10);
        if (!delay) delay=1;
        if (delay>budget-elapsed) delay=budget-elapsed;
        vTaskDelay(delay);
    }
}
c3_bis_acquisition_wait_result_t c3_bis_acquisition_wait_selected(
    c3_bis_acquisition_t *state,c3_biginfo_t *info,c3_bis_plan_t *plan,
    c3_bis_rx_candidate_t *candidate,uint32_t timeout_ms,
    c3_bis_acquisition_wait_result_t (*service)(void *),void *context)
{
    if (!c3_bis_acquisition_bindings_valid(state) || !info || !plan || !service || timeout_ms>10000u ||
        xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return C3_BIS_ACQUISITION_FAILED;
    TickType_t begin=xTaskGetTickCount(),budget=pdMS_TO_TICKS(timeout_ms);
    if (timeout_ms && !budget) return C3_BIS_ACQUISITION_FAILED;
    for (;;) {
        c3_bis_acquisition_wait_result_t result=service(context);
        if (result==C3_BIS_ACQUISITION_CANCELLED || result==C3_BIS_ACQUISITION_FAILED) return result;
        if (result!=C3_BIS_ACQUISITION_WAITING) return C3_BIS_ACQUISITION_FAILED;
        if (c3_bis_acquisition_selected(state,info,plan,candidate)) return C3_BIS_ACQUISITION_READY;
        if (timeout_ms && (TickType_t)(xTaskGetTickCount()-begin)>=budget)
            return C3_BIS_ACQUISITION_TIMEOUT;
        TickType_t delay=pdMS_TO_TICKS(10);
        if (!delay) delay=1;
        vTaskDelay(delay);
    }
}
/* Application explicitly supplies its owned advertising instance. */
bool c3_bis_acquisition_rearm_advertising_owned(c3_bis_acquisition_t *state,
    uint8_t instance,bool acl_idle,bool (*restart)(void *),void *context)
{
    if(!acl_idle || instance!=0u || !c3_bis_acquisition_bindings_valid(state) || xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return false;
#if CONFIG_BT_NIMBLE_EXT_ADV
    if(ble_gap_ext_adv_active(instance)) {
        if(ble_gap_ext_adv_stop(instance) || ble_gap_ext_adv_active(instance))return false;
    }
#if C3_CIS_RE_HANDOFF_NO_RESET
    /* Stopping advertising retains its native configuration (state1). Remove
     * this explicitly owned instance through NimBLE, not a logical-state poke. */
    int remove_rc=ble_gap_ext_adv_remove(instance);
    if(remove_rc && remove_rc!=BLE_HS_EALREADY)return false;
#endif
#else
    if(instance!=0u)return false;
    if(ble_gap_adv_active()) {
        if(ble_gap_adv_stop() || ble_gap_adv_active())return false;
    }
#endif
    return c3_bis_acquisition_rearm_owned(state,acl_idle,restart,context);
}
#endif
