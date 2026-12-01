#include "c3_controller_poll_probe.h"
#include "c3_native_receiver.h"
#include "c3_native_receiver_profile.h"
#include "c3_native_receiver_rx.h"
#include "c3_native_receiver_router.h"
#include "c3_native_receiver_encoded.h"
#include "c3_rx_param_probe.h"
#include "c3_sync_probe.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "c3_native_gap.h"
#include "c3_native_iso_relay.h"
#include "c3_bis_sdu_queue.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
static _Atomic(TaskHandle_t) owner;
static esp_ble_iso_chan_t *attached_channel;
static bool persistent_common;
static bool session_registered_gap;

esp_err_t c3_native_receiver_get_capabilities(c3_native_receiver_capabilities_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    c3_native_receiver_capabilities_t value={
        .max_sdu_bytes=155u,.max_bis=1u,.max_channels=2u,
        .phy=BT_GAP_LE_PHY_2M,.num_subevents=3u,
    };
#if C3_CIS_RE_RX_LONG_PDU_PROBE
    value.max_sdu_bytes=C3_BIS_SDU_BYTES;
    value.long_pdu_min_subinterval_us=1130u;
#if C3_CIS_RE_RX_TIGHT_SPACING_DIAGNOSTIC
    /* Diagnostic admits unqualified timing; never hide that from applications. */
    value.long_pdu_min_subinterval_us=0u;
    value.timing_diagnostic=true;
#endif
#endif
#if C3_CIS_RE_DUAL_BIS_BACKEND
    value.max_bis=2u;
#endif
    *out=value;
    return ESP_OK;
}

/* Restricted C3 common layer: existing static receiver task services queues.
 * No stock ISO host/controller startup, scan, or channel binding occurs here. */
esp_err_t esp_ble_iso_common_init(esp_ble_iso_init_info_t *info)
{
    if (!info || !info->gap_cb) return ESP_ERR_INVALID_ARG;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        atomic_load(&owner) || persistent_common) return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_IDLE) return ESP_ERR_INVALID_STATE;
    esp_err_t rc=c3_native_gap_register(info->gap_cb);
    if(rc==ESP_OK) persistent_common=true;
    return rc;
}

static esp_err_t prepare_session(const esp_ble_iso_init_info_t *info,
                                    esp_ble_iso_chan_t *channel)
{
    if (!info || !info->gap_cb) return ESP_ERR_INVALID_ARG;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if (status.state!=C3_BIS_RECEIVER_IDLE && status.state!=C3_BIS_RECEIVER_START_PENDING &&
        status.state!=C3_BIS_RECEIVER_ACQUIRING) return ESP_ERR_INVALID_STATE;
    TaskHandle_t expected=NULL;
    if (!atomic_compare_exchange_strong(&owner,&expected,xTaskGetCurrentTaskHandle()))
        return ESP_ERR_INVALID_STATE;
    esp_ble_iso_chan_t *channels[]={channel};
    esp_ble_iso_big_sync_param_t validation={.bis_channels=channels,.num_bis=1,
        .bis_bitfield=1,.sync_timeout=100,.mse=3};
    esp_err_t rc=channel ? c3_native_iso_validate_big_sync(&validation) : ESP_OK;
    if(rc==ESP_OK) rc=c3_native_iso_relay_bind(persistent_common ? NULL : channel);
    if (rc==ESP_OK) {
        session_registered_gap=!persistent_common;
        rc=persistent_common ?
            (c3_native_gap_matches(info->gap_cb) ? ESP_OK : ESP_ERR_INVALID_STATE) :
            c3_native_gap_register(info->gap_cb);
        if (rc!=ESP_OK) c3_native_iso_relay_unbind();
    }
    if (rc!=ESP_OK) {
        atomic_store_explicit(&owner,NULL,memory_order_release);
        return rc;
    }
    attached_channel=channel;
    return ESP_OK;
}
esp_err_t c3_native_receiver_prepare(const esp_ble_iso_init_info_t *info)
{
    if(!persistent_common) return ESP_ERR_INVALID_STATE;
    return prepare_session(info,NULL);
}
esp_err_t c3_native_receiver_attach(const esp_ble_iso_init_info_t *info,
                                    esp_ble_iso_chan_t *channel)
{
    if(!channel) return ESP_ERR_INVALID_ARG;
    return prepare_session(info,channel);
}
esp_err_t c3_native_receiver_detach(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        atomic_load_explicit(&owner,memory_order_acquire)!=xTaskGetCurrentTaskHandle())
        return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    esp_ble_iso_chan_t *channel=c3_native_iso_relay_channel();
    if ((status.state!=C3_BIS_RECEIVER_IDLE && status.state!=C3_BIS_RECEIVER_START_PENDING) ||
        (channel && channel->state!=BT_ISO_STATE_DISCONNECTED))
        return ESP_ERR_INVALID_STATE;
    esp_err_t rc=c3_native_gap_drain();
    if (rc!=ESP_OK) return rc;
    if(session_registered_gap) {
        rc=c3_native_gap_clear();
        if (rc!=ESP_OK) return rc;
    }
    session_registered_gap=false;
    c3_native_iso_relay_unbind();
    attached_channel=NULL;
    atomic_store_explicit(&owner,NULL,memory_order_release);
    return ESP_OK;
}

esp_err_t c3_native_receiver_application_init(c3_native_receiver_application_t *application,
    bt_le_gap_app_cb gap_callback,const esp_ble_iso_chan_ops_t *ops,uint16_t max_pdu)
{
    if (!application || !gap_callback || !ops || !ops->recv) return ESP_ERR_INVALID_ARG;
    if (max_pdu>251u) return ESP_ERR_NOT_SUPPORTED;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
        atomic_load_explicit(&owner,memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if (status.state!=C3_BIS_RECEIVER_IDLE) return ESP_ERR_INVALID_STATE;
    /* All self-references target the final application-owned location, never
     * this temporary normal-task value. Commit only after validation. */
    c3_native_receiver_application_t value={
        .rx={.sdu=C3_BIS_SDU_BYTES,.phy=BT_GAP_LE_PHY_2M,.max_pdu=max_pdu},
        .qos={.rx=&application->rx,.num_subevents=3},
        .ops=*ops,
        .channel={.qos=&application->qos,.ops=&application->ops},
        .info={.gap_cb=gap_callback},
    };
    *application=value;
    return ESP_OK;
}

static bool session_owner(void)
{
    return !xPortInIsrContext() && xTaskGetCurrentTaskHandle() &&
        atomic_load_explicit(&owner,memory_order_acquire)==xTaskGetCurrentTaskHandle();
}
esp_err_t c3_native_receiver_announcement(uint16_t handle,const c3_biginfo_t *info)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    if (!info) return ESP_ERR_INVALID_ARG;
    /* Application may call standard big_sync inside BIGInfo callback. Publish
     * the verified PA capability before dispatch, not after callback returns. */
    c3_native_iso_relay_publish_sync(handle);
    return c3_native_gap_biginfo(handle,info);
}
esp_err_t c3_native_receiver_request_sync(uint16_t handle,esp_ble_iso_big_t **big)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    if (!big) return ESP_ERR_INVALID_ARG;
    if (!attached_channel) return ESP_ERR_INVALID_STATE;
    esp_ble_iso_chan_t *channels[]={attached_channel};
    esp_ble_iso_big_sync_param_t param={.bis_channels=channels,.num_bis=1,
        .bis_bitfield=1,.sync_timeout=100,.mse=3};
    c3_native_iso_relay_publish_sync(handle);
    esp_ble_iso_big_t *result=NULL;
    esp_err_t rc=esp_ble_iso_big_sync(handle,&param,&result);
    if (rc==ESP_OK) *big=result;
    return rc;
}
esp_err_t c3_native_receiver_configure(const c3_biginfo_t *info)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    if (!info) return ESP_ERR_INVALID_ARG;
    return c3_native_iso_relay_configure(info);
}
esp_err_t c3_native_receiver_prepare_profile(const c3_biginfo_t *info,
    const c3_bis_plan_t *plan,const c3_base_selection_t *base,c3_bis_profile_t *out,
    c3_native_profile_result_t *result)
{
    if(!result) return ESP_ERR_INVALID_ARG;
    *result=(c3_native_profile_result_t){.stage=C3_NATIVE_PROFILE_ARGUMENT,
        .radio_stage=C3_BIS_RX_PREPARE_ARGUMENT};
    if(!info || !plan || !base || !out) return ESP_ERR_INVALID_ARG;
    /* Check ownership/channel BEFORE any radio backing operation. */
    if(!session_owner() || !c3_native_iso_relay_prepare_ready()) return ESP_ERR_INVALID_STATE;
    result->stage=C3_NATIVE_PROFILE_ADMISSION;
    c3_bis_profile_t selected;
    if(base->bis_index!=c3_native_iso_relay_bis_index() || plan->bis_index!=base->bis_index ||
       !c3_bis_rx_profile_select(info,base,C3_BIS_SDU_BYTES,&selected)) return ESP_ERR_NOT_SUPPORTED;
    esp_err_t admitted=c3_native_iso_relay_check_transport_size(info,selected.sdu_bytes);
    if(admitted!=ESP_OK) return admitted;
    result->stage=C3_NATIVE_PROFILE_RADIO;
    if(!c3_bis_rx_prepare(info,plan,base,&selected,&result->radio_stage)) return ESP_FAIL;
    result->stage=C3_NATIVE_PROFILE_TRANSPORT;
    esp_err_t rc=c3_native_iso_relay_configure_size(info,selected.sdu_bytes);
    if(rc!=ESP_OK) return rc;
    *out=selected;
    result->stage=C3_NATIVE_PROFILE_READY;
    return ESP_OK;
}
esp_err_t c3_native_receiver_start_rx(const c3_bis_timing_t *timing,c3_dtm_payload_fn sink,
    void *sink_context,bool (*acl_idle)(void *),void *acl_context,c3_native_rx_receipt_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    *out=(c3_native_rx_receipt_t){.stage=C3_NATIVE_RX_ARGUMENT};
    if(!timing || !sink || !acl_idle) return ESP_ERR_INVALID_ARG;
    if(!session_owner() || !c3_native_iso_relay_start_ready()) return ESP_ERR_INVALID_STATE;
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE && CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    out->stage=C3_NATIVE_RX_HOST;
    if(status.state!=C3_BIS_RECEIVER_ACQUIRING || !ble_hs_synced() ||
        ble_gap_disc_active() || !c3_sync_probe_activity_released() ||
        !acl_idle(acl_context)) return ESP_ERR_INVALID_STATE;
    /* A failed open can leave the fixed worker/output queue owned. Reject a
     * second bootstrap BEFORE probe setup, preserving that state for analysis.
     * Same task-owner requirement as the worker start below. */
    if(!c3_bis_sdu_task_restart_ready()) return ESP_ERR_INVALID_STATE;
    (void)c3_controller_poll_probe_mark(C3_POLL_RX_PREPARE);
    out->stage=C3_NATIVE_RX_PROBE;
    out->probe_rc=c3_rx_param_probe_init();
    if(out->probe_rc!=ESP_OK) return out->probe_rc;
    out->stage=C3_NATIVE_RX_WORKER;
    out->worker_rc=c3_bis_rx_sdu_start(timing);
    if(out->worker_rc!=ESP_OK) return out->worker_rc;
    out->worker_started=true;
    c3_dtm_probe_set_sink(sink,sink_context);
    out->sink_installed=true;
    out->stage=C3_NATIVE_RX_OPEN;
    if(!c3_bis_rx_open(19u,2u,&out->open)) return ESP_FAIL;
    out->stage=C3_NATIVE_RX_READY;
    (void)c3_controller_poll_probe_mark(C3_POLL_RX_RUNNING);
    return ESP_OK;
#else
    (void)sink_context;(void)acl_context;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}
esp_err_t c3_native_receiver_frame(const c3_bis_receiver_frame_t *frame)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    if (!frame) return ESP_ERR_INVALID_ARG;
    c3_native_iso_relay_frame(frame);
    return ESP_OK;
}
esp_err_t c3_native_receiver_poll(int64_t now_us)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    return c3_native_iso_relay_poll(now_us);
}
esp_err_t c3_native_receiver_service(int64_t now_us,c3_native_receiver_service_t *out)
{
    if(!out) return ESP_ERR_INVALID_ARG;
    *out=(c3_native_receiver_service_t){.poll_rc=ESP_ERR_INVALID_ARG};
    if(now_us<0) return ESP_ERR_INVALID_ARG;
    out->poll_rc=c3_native_receiver_poll(now_us);
    out->retirement_pending=out->poll_rc==ESP_ERR_TIMEOUT;
    return out->retirement_pending ? ESP_OK : out->poll_rc;
}
esp_err_t c3_native_receiver_disconnected(uint8_t reason)
{
    if (!session_owner()) return ESP_ERR_INVALID_STATE;
    c3_native_iso_relay_disconnected(reason);
    return ESP_OK;
}

uint32_t c3_native_receiver_timeout_ms(void)
{ return c3_native_iso_relay_timeout_ms(); }

esp_err_t c3_native_receiver_retire(bool radio_clean,uint8_t reason)
{
    if (!radio_clean || !session_owner()) return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if (status.state!=C3_BIS_RECEIVER_IDLE &&
        status.state!=C3_BIS_RECEIVER_START_PENDING) return ESP_ERR_INVALID_STATE;
    esp_err_t rc=c3_native_receiver_disconnected(reason);
    return rc==ESP_OK ? c3_native_receiver_detach() : rc;
}

esp_err_t c3_native_receiver_prepare_candidate(const c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_bis_profile_t *out,
    c3_native_profile_result_t *result)
{
    if(!result)return ESP_ERR_INVALID_ARG;
    *result=(c3_native_profile_result_t){.stage=C3_NATIVE_PROFILE_ARGUMENT,
        .radio_stage=C3_BIS_RX_PREPARE_ARGUMENT};
    if(!info || !plan || !candidate || !out)return ESP_ERR_INVALID_ARG;
    if(!session_owner() || !c3_native_iso_relay_prepare_ready())return ESP_ERR_INVALID_STATE;
    result->stage=C3_NATIVE_PROFILE_ADMISSION;
    uint8_t index=c3_native_iso_relay_bis_index();
    c3_bis_plan_t selected_plan=*plan;
    c3_bis_rx_candidate_t selected_candidate=*candidate;
    if(!c3_bis_rx_candidate_select(&selected_candidate,index) ||
       !c3_bis_plan_reselect(info,&selected_plan,index))return ESP_ERR_NOT_SUPPORTED;
#if C3_CIS_RE_DUAL_BIS_BACKEND
    if(c3_native_iso_relay_channel_count()==2u) {
        c3_bis_profile_t dual[2];
        if(index!=1u || !c3_bis_profile_dual_select(info,&selected_candidate,C3_BIS_SDU_BYTES,dual))
            return ESP_ERR_NOT_SUPPORTED;
    }
#endif
    c3_bis_profile_t profile;
    esp_err_t rc=c3_native_receiver_prepare_profile(info,&selected_plan,&selected_candidate.base,&profile,result);
    if(rc!=ESP_OK)return rc;
    *plan=selected_plan;*candidate=selected_candidate;*out=profile;
    return ESP_OK;
}
esp_err_t c3_native_receiver_pair(const c3_bis_dual_pair_t *pair,
    const c3_bis_timing_t *timing,c3_bis_receiver_frame_t views[2])
{
    if(!session_owner() || c3_native_iso_relay_channel_count()!=2u)return ESP_ERR_INVALID_STATE;
    if(!views || !c3_bis_dual_view(pair,timing,views))return ESP_ERR_INVALID_ARG;
    unsigned first=views[0].valid?0u:1u;
    c3_native_iso_relay_frame_bis((uint8_t)(first+1u),&views[first]);
    c3_native_iso_relay_frame_bis((uint8_t)((first^1u)+1u),&views[first^1u]);
    return ESP_OK;
}

static bool router_publish_map(const c3_big_channel_map_ind_t *map,uint8_t cssn,void *context)
{
    (void)context;
    return c3_rx_param_probe_publish_map(map,cssn);
}
esp_err_t c3_native_receiver_router_init(c3_bis_packet_router_t *router,uint16_t bytes,
    bool (*admit)(const c3_big_control_packet_t *,void *),void *context)
{
    if(!session_owner() || !c3_native_iso_relay_start_ready())return ESP_ERR_INVALID_STATE;
#if C3_CIS_RE_BIG_CONTROL_RX_PROBE
    uint8_t slot=C3_CIS_RE_DUAL_BIS_RECOVERY?6u:C3_CIS_RE_BIG_CONTROL_FOUR_JOBS?3u:2u;
    return c3_bis_packet_router_init(router,c3_native_iso_relay_bis_index(),
        (uint8_t)c3_native_iso_relay_channel_count(),bytes,slot,router_publish_map,admit,context)?
        ESP_OK:ESP_ERR_INVALID_ARG;
#else
    (void)router;(void)bytes;(void)admit;(void)context;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}
esp_err_t c3_native_receiver_route(c3_bis_packet_router_t *router,uint8_t slot,
    uint16_t counter,uint8_t header,const uint8_t *payload,uint16_t bytes,c3_bis_packet_result_t *out)
{
    if(!session_owner())return ESP_ERR_INVALID_STATE;
    if(!router || !router->ready || !out)return ESP_ERR_INVALID_ARG;
    const c3_bis_packet_t packet={.slot=slot,.counter=counter,.header=header,.payload=payload,
        .length=bytes,.bis_index=c3_dtm_probe_current_bis(),.copy_index=c3_dtm_probe_current_copy()};
    (void)c3_bis_packet_route(router,&packet,out);
    return ESP_OK;
}

static bool encoded_worker_submit(uint16_t counter,uint64_t anchor,uint8_t copy,
    const uint8_t *payload,uint8_t bytes,void *context)
{
    (void)context;
    return c3_bis_sdu_task_submit(counter,anchor,copy,payload,bytes);
}
esp_err_t c3_native_receiver_encoded_init(c3_bis_encoded_t *s,const c3_bis_timing_t *timing,
    uint16_t bytes,c3_bis_dual_t *dual)
{
    if(!session_owner() || !c3_native_iso_relay_start_ready())return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_ACQUIRING || !c3_bis_sdu_task_restart_ready())
        return ESP_ERR_INVALID_STATE;
    uint8_t channels=(uint8_t)c3_native_iso_relay_channel_count();
    return c3_bis_encoded_init(s,c3_native_iso_relay_bis_index(),channels,bytes,timing,
        C3_CIS_RE_SDU_DELAY_US,dual,channels==1u?encoded_worker_submit:NULL,NULL)?ESP_OK:ESP_ERR_INVALID_ARG;
}
esp_err_t c3_native_receiver_encoded_offer(c3_bis_encoded_t *s,uint16_t counter,
    uint64_t anchor,uint64_t now,const uint8_t *payload,uint16_t bytes,c3_bis_encoded_offer_t *out)
{
    if(!session_owner())return ESP_ERR_INVALID_STATE;
    if(!s || !s->ready || !out)return ESP_ERR_INVALID_ARG;
    *out=c3_bis_encoded_offer(s,c3_dtm_probe_current_bis(),counter,anchor,now,
        c3_dtm_probe_current_copy(),payload,bytes);
    return ESP_OK;
}
esp_err_t c3_native_receiver_encoded_deliver(c3_bis_encoded_t *s,
    const c3_bis_sdu_delivery_t *delivery,c3_bis_sequence_result_t *result,uint16_t *missing)
{
    if(!session_owner())return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_frame_t frame;
    if(!c3_bis_encoded_admit(s,delivery,&frame,result,missing))return ESP_ERR_INVALID_ARG;
    if(*result==C3_BIS_SEQUENCE_FORWARD) {
        c3_native_iso_relay_frame(&frame);
        c3_bis_receiver_dispatch(delivery);
    }
    return ESP_OK;
}
esp_err_t c3_native_receiver_encoded_pair(c3_bis_encoded_t *s,uint64_t now,
    c3_bis_dual_pair_t *pair,c3_bis_receiver_frame_t views[2],bool *available)
{
    if(!session_owner())return ESP_ERR_INVALID_STATE;
    if(!s || !s->ready || s->channels!=2u || !pair || !views || !available || now>=C3_BIS_SDU_CLOCK_WRAP)
        return ESP_ERR_INVALID_ARG;
    *available=c3_bis_encoded_pair_take(s,now,pair);
    return *available?c3_native_receiver_pair(pair,&s->timing,views):ESP_OK;
}

bool c3_native_receiver_owned(void){return session_owner();}
