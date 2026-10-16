#include "bap_frontend.h"
#include "c3_native_gap_nimble.h"
#include <string.h>
static c3_bap_sink_state_t sink;
static c3_bap_stream_binding_t binding;
static esp_ble_audio_bap_stream_t streams[C3_ISO_RECEIVER_CHANNELS];
static struct {
    bool valid;
    c3_broadcast_source_t source;
    uint32_t id;
} announcements[4];
static unsigned cursor;
static bool pa_ready;
static uint16_t pa_handle;
static c3_broadcast_source_t pa_source;
static uint32_t pa_id,pa_generation;
static esp_err_t error;
static void receive(esp_ble_audio_bap_stream_t *s,const esp_ble_iso_recv_info_t *info,
    const uint8_t *data,uint16_t length)
{
    /* Borrowed encoded SDU: no decoder/output in this example. */
    (void)s;(void)info;(void)data;(void)length;
}
static esp_ble_audio_bap_stream_ops_t ops={.recv=receive};
bool example_bap_prepare(void)
{
    if(binding.in_use || (sink.phase!=C3_BAP_SINK_EMPTY && sink.phase!=C3_BAP_SINK_RETIRED))return false;
    memset(announcements,0,sizeof announcements);cursor=0;pa_ready=false;pa_generation=0;error=ESP_OK;
    for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++)streams[i]=(esp_ble_audio_bap_stream_t){.ops=&ops};
    return true;
}
esp_ble_iso_chan_t *example_bap_channel(unsigned i)
{return binding.in_use && i<binding.count?binding.channels[i]:NULL;}
esp_err_t example_bap_error(void)
{return error!=ESP_OK?error:binding.error;}
void example_bap_gap(esp_ble_iso_gap_app_event_t *event)
{
    if(!event)return;
    if(event->type==ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV) {
        uint32_t id;
        if(!event->ext_scan_recv.per_adv_itvl || ((event->ext_scan_recv.event_type>>5)&3u))return;
        if(c3_broadcast_find_ad(event->ext_scan_recv.data,event->ext_scan_recv.data_len,&id)!=C3_BASE_OK)return;
        c3_broadcast_source_t source={.address_type=event->ext_scan_recv.addr.type,.sid=event->ext_scan_recv.sid};
        memcpy(source.address,event->ext_scan_recv.addr.val,6);
        if(source.address_type>1 || source.sid>15)return;
        unsigned slot=4;
        for(unsigned i=0;i<4;i++)if(announcements[i].valid &&
            c3_broadcast_source_match(announcements[i].id,&source,announcements[i].id,&announcements[i].source)) {slot=i;break;}
        if(slot==4)slot=cursor++%4;
        announcements[slot].valid=true;announcements[slot].source=source;announcements[slot].id=id;
    } else if(event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC && !event->pa_sync.status) {
        pa_ready=false;pa_handle=event->pa_sync.sync_handle;
        pa_source=(c3_broadcast_source_t){.address_type=event->pa_sync.addr.type,.sid=event->pa_sync.sid};
        memcpy(pa_source.address,event->pa_sync.addr.val,6);
        for(unsigned i=0;i<4;i++)if(announcements[i].valid &&
            c3_broadcast_source_match(announcements[i].id,&pa_source,announcements[i].id,&announcements[i].source)) {
            pa_id=announcements[i].id;pa_ready=true;break;
        }
    } else if(event->type==ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST && event->pa_sync_lost.sync_handle==pa_handle) {
        pa_ready=false;
        /* Binding consumes the positive local release receipt BEFORE draining
         * this event. An armed but unreleased PA loss is always a real loss. */
        if(sink.pa_active) {
            const c3_bap_sink_event_t lost={.kind=C3_BAP_SINK_EVENT_PA_LOST,
                .generation=pa_generation,.broadcast_id=pa_id,
                .source=pa_source,.pa_handle=pa_handle};
            error=c3_bap_sink_dispatch(&sink,&lost);
            (void)c3_bis_receiver_request_retire();
        }
    }
}
static bool released(void *context)
{(void)context;return c3_native_receiver_discovery_release_notify();}
esp_err_t example_bap_acquire(const c3_native_acquire_t *a,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,c3_native_acquire_result_t *out,void *context)
{
    (void)context;
    if(!out)return ESP_ERR_INVALID_ARG;
    *out=(c3_native_acquire_result_t){.selection=C3_BIS_ACQUISITION_FAILED,
        .discovery_stage=C3_NATIVE_DISCOVERY_ARGUMENT,.handoff.stage=C3_BIS_HANDOFF_ARGUMENT};
    if(!a || !a->discovery || !a->discovery->acquisition || !a->big || !info || !plan || !candidate)
        return ESP_ERR_INVALID_ARG;
    out->selection=c3_native_receiver_discovery_wait(a->discovery,a->timeout_ms,
        info,plan,candidate,&out->discovery_stage);
    if(out->selection==C3_BIS_ACQUISITION_TIMEOUT)return ESP_ERR_TIMEOUT;
    if(out->selection!=C3_BIS_ACQUISITION_READY)return ESP_ERR_INVALID_STATE;
    if(!c3_native_gap_nimble_drain_pa() || !pa_ready ||
        atomic_load_explicit(&a->discovery->acquisition->owner.sync_handle,memory_order_acquire)!=pa_handle ||
        !atomic_load_explicit(&a->discovery->acquisition->owner.sync_established,memory_order_acquire))
        return ESP_ERR_INVALID_STATE;
    uint32_t generation;
    esp_err_t rc=c3_bap_sink_open(&sink,&pa_source,pa_id,pa_handle,&generation);
    if(rc!=ESP_OK)return rc;
    pa_generation=generation;
    const c3_bap_sink_event_t metadata={.kind=C3_BAP_SINK_EVENT_METADATA,
        .generation=generation,.broadcast_id=pa_id,.source=pa_source,
        .pa_handle=pa_handle,.metadata=candidate};
    rc=c3_bap_sink_dispatch(&sink,&metadata);
    esp_ble_audio_bap_stream_t *selected[C3_ISO_RECEIVER_CHANNELS];
    for(unsigned i=0;i<C3_ISO_RECEIVER_CHANNELS;i++)selected[i]=&streams[i];
    if(rc==ESP_OK)rc=c3_bap_sink_select(&sink,generation,C3_ISO_RECEIVER_CHANNELS==2?6u:2u,
        selected,C3_ISO_RECEIVER_CHANNELS);
    if(rc==ESP_OK)rc=c3_bap_stream_binding_prepare(&binding,&sink,generation,100);
    /* Publish verified transport through the existing official BIGInfo callback;
     * this frontend's GAP callback does not issue a competing BIG request. */
    if(rc==ESP_OK)rc=c3_native_receiver_announcement(pa_handle,info);
    if(rc==ESP_OK)rc=c3_bap_stream_binding_sync(&binding);
    if(rc!=ESP_OK)return rc;
    *a->big=binding.big;
    const c3_bis_acquisition_handoff_t handoff={.acquisition=a->discovery->acquisition,
        .after_release=released,.acl_idle=a->discovery->acl_idle,
        .context=a->discovery->context,.lead_hus=a->lead_hus};
    return c3_bap_stream_binding_handoff(&binding,&handoff,info,plan,candidate,&out->handoff)?ESP_OK:ESP_FAIL;
}
bool example_bap_complete(bool clean)
{
    if(!clean)return false;
    if(binding.in_use)return c3_bap_stream_binding_release(&binding,true)==ESP_OK;
    return sink.phase==C3_BAP_SINK_EMPTY || sink.phase==C3_BAP_SINK_RETIRED;
}
