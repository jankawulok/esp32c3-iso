#include "c3_bap_stream_binding.h"
#include "c3_native_iso_contract.h"
#include "c3_native_iso_relay.h"
#include "c3_bis_receiver.h"
#include "freertos/task.h"
#include <stddef.h>
_Static_assert(offsetof(c3_bap_stream_slot_t,channel)==0,"own callback container");
static bool owner(const c3_bap_stream_binding_t *b)
{
    return b && b->in_use && !xPortInIsrContext() && xTaskGetCurrentTaskHandle()==b->task &&
        b->sink && b->generation==b->sink->generation;
}
static c3_bap_stream_slot_t *slot_for(esp_ble_iso_chan_t *channel)
{
    c3_bap_stream_slot_t *slot=(c3_bap_stream_slot_t *)channel;
    return slot && owner(slot->owner) && slot->index<slot->owner->count &&
        &slot->owner->slots[slot->index]==slot ? slot : NULL;
}
static void fail(c3_bap_stream_binding_t *b,esp_err_t error)
{
    if(b->error==ESP_OK)b->error=error;
    (void)c3_bap_sink_stop(b->sink,b->generation);
    (void)c3_bis_receiver_request_retire();
}
static void connected(esp_ble_iso_chan_t *channel)
{
    c3_bap_stream_slot_t *slot=slot_for(channel);
    if(!slot)return;
    c3_bap_stream_binding_t *b=slot->owner;
    uint8_t bit=1u<<slot->index;
    if(!b->accepted || b->in_callback || (b->connected_mask&bit))return;
    if(b->sink->phase==C3_BAP_SINK_PENDING &&
        c3_bap_sink_connected(b->sink,b->generation)!=ESP_OK) {fail(b,ESP_ERR_INVALID_STATE);return;}
    if(b->sink->phase!=C3_BAP_SINK_ACTIVE)return;
    b->connected_mask|=bit;b->in_callback=true;
    if(slot->stream->ops->connected)slot->stream->ops->connected(slot->stream);
    if(b->sink->phase!=C3_BAP_SINK_ACTIVE) {
        fail(b,ESP_ERR_INVALID_STATE);b->in_callback=false;return;
    }
    esp_ble_iso_chan_path_t path;
    esp_err_t rc=c3_bap_rx_path(&slot->codec,&path);
    if(rc==ESP_OK)rc=esp_ble_iso_setup_data_path(channel,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path);
    if(rc==ESP_OK) {
        b->started_mask|=bit;
        if(slot->stream->ops->started)slot->stream->ops->started(slot->stream);
    } else fail(b,rc);
    b->in_callback=false;
}
static void receive(esp_ble_iso_chan_t *channel,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    c3_bap_stream_slot_t *slot=slot_for(channel);
    if(!slot)return;
    c3_bap_stream_binding_t *b=slot->owner;
    uint8_t bit=1u<<slot->index;
    if(!b->accepted || b->in_callback || !(b->started_mask&bit) || (b->stopped_mask&bit) ||
        b->sink->phase!=C3_BAP_SINK_ACTIVE)return;
    unsigned flags=info ? info->flags & ~ESP_BLE_ISO_FLAGS_TS : UINT32_MAX;
    if(!info || (flags==ESP_BLE_ISO_FLAGS_VALID ? (!payload || length!=slot->rx.sdu) :
        (flags!=ESP_BLE_ISO_FLAGS_LOST || payload || length))) {fail(b,ESP_ERR_INVALID_ARG);return;}
    b->in_callback=true;
    slot->stream->ops->recv(slot->stream,info,payload,length);
    b->in_callback=false;
}
static void disconnected(esp_ble_iso_chan_t *channel,uint8_t reason)
{
    c3_bap_stream_slot_t *slot=slot_for(channel);
    if(!slot)return;
    c3_bap_stream_binding_t *b=slot->owner;
    uint8_t bit=1u<<slot->index;
    if(!b->accepted || b->in_callback || (b->stopped_mask&bit))return;
    (void)c3_bap_sink_stop(b->sink,b->generation);
    b->stopped_mask|=bit;b->in_callback=true;
    if(slot->stream->ops->disconnected)slot->stream->ops->disconnected(slot->stream,reason);
    /* Inspected BAP sink notifies stopped after disconnected, including an
     * accepted stream that never started. Never free storage in this callback. */
    if(slot->stream->ops->stopped)slot->stream->ops->stopped(slot->stream,reason);
    b->in_callback=false;
}
static esp_ble_iso_chan_ops_t iso_ops={.connected=connected,.recv=receive,.disconnected=disconnected};
static uint8_t frequency(uint32_t hz)
{
    switch(hz) {
    case 16000:return ESP_BLE_AUDIO_CODEC_CFG_FREQ_16KHZ;
    case 24000:return ESP_BLE_AUDIO_CODEC_CFG_FREQ_24KHZ;
    case 32000:return ESP_BLE_AUDIO_CODEC_CFG_FREQ_32KHZ;
    case 48000:return ESP_BLE_AUDIO_CODEC_CFG_FREQ_48KHZ;
    default:return 0;
    }
}
static void codec_data(uint8_t data[19],uint8_t freq,uint32_t location,uint16_t bytes)
{
    const uint8_t value[19]={2,ESP_BLE_AUDIO_CODEC_CFG_FREQ,freq,
        2,ESP_BLE_AUDIO_CODEC_CFG_DURATION,ESP_BLE_AUDIO_CODEC_CFG_DURATION_10,
        5,ESP_BLE_AUDIO_CODEC_CFG_CHAN_ALLOC,location,location>>8,location>>16,location>>24,
        3,ESP_BLE_AUDIO_CODEC_CFG_FRAME_LEN,bytes,bytes>>8,
        2,ESP_BLE_AUDIO_CODEC_CFG_FRAME_BLKS_PER_SDU,1};
    for(unsigned i=0;i<19;i++)data[i]=value[i];
}
esp_err_t c3_bap_stream_binding_prepare(c3_bap_stream_binding_t *b,c3_bap_sink_state_t *s,
    uint32_t generation,uint16_t timeout)
{
    if(!b || !s)return ESP_ERR_INVALID_ARG;
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle() || b->in_use || !generation ||
        generation!=s->generation || s->phase!=C3_BAP_SINK_PENDING || !s->pa_active || s->handoff_armed ||
        !s->selection.count || s->selection.count>2)return ESP_ERR_INVALID_STATE;
    for(unsigned i=0;i<s->selection.count;i++) {
        esp_ble_audio_bap_stream_t *stream=s->streams[i];
        if(!stream || !stream->ops || !stream->ops->recv || !frequency(s->profiles[i].sample_rate_hz))
            return ESP_ERR_INVALID_ARG;
        if(stream->iso || stream->group || stream->ep || stream->conn)return ESP_ERR_INVALID_STATE;
    }
    *b=(c3_bap_stream_binding_t){.sink=s,.generation=generation,.count=s->selection.count,
        .task=xTaskGetCurrentTaskHandle(),.in_use=true};
    for(unsigned i=0;i<b->count;i++) {
        c3_bap_stream_slot_t *slot=&b->slots[i];
        const c3_bis_profile_t *p=&s->profiles[i];
        const c3_base_selection_t *base=s->selection.bis[i]==1?&s->metadata.bis1_base:&s->metadata.bis2_base;
        slot->owner=b;slot->index=i;slot->stream=s->streams[i];
        slot->saved_codec=slot->stream->codec_cfg;slot->saved_qos=slot->stream->qos;
        codec_data(slot->codec_data,frequency(p->sample_rate_hz),base->channel_allocation,p->frame_bytes);
        slot->codec=(esp_ble_audio_codec_cfg_t){.path_id=ESP_BLE_ISO_DATA_PATH_HCI,
            .id=BT_HCI_CODING_FORMAT_LC3,.data_len=sizeof slot->codec_data,.data=slot->codec_data};
        slot->qos=(esp_ble_audio_bap_qos_cfg_t){.pd=p->timing.presentation_delay_us,
            .framing=ESP_BLE_AUDIO_BAP_QOS_CFG_FRAMING_UNFRAMED,.phy=ESP_BLE_ISO_PHY_2M,
            .sdu=p->sdu_bytes,.interval=10000,.max_pdu=s->metadata.biginfo.max_pdu,
            .burst_number=1,.num_subevents=3};
        slot->rx=(esp_ble_iso_chan_io_qos_t){.sdu=p->sdu_bytes,.phy=ESP_BLE_ISO_PHY_2M,
            .max_pdu=s->metadata.biginfo.max_pdu,.burst_number=1};
        slot->iso_qos=(esp_ble_iso_chan_qos_t){.rx=&slot->rx,.num_subevents=3};
        slot->channel=(esp_ble_iso_chan_t){.qos=&slot->iso_qos,.ops=&iso_ops};
        b->channels[i]=&slot->channel;
    }
    b->request=(esp_ble_iso_big_sync_param_t){.bis_channels=b->channels,.num_bis=b->count,
        .bis_bitfield=s->selection.iso_mask,.mse=3,.sync_timeout=timeout};
    esp_err_t rc=c3_native_iso_validate_big_sync(&b->request);
    if(rc!=ESP_OK){*b=(c3_bap_stream_binding_t){0};return rc;}
    for(unsigned i=0;i<b->count;i++) {
        c3_bap_stream_slot_t *slot=&b->slots[i];
        slot->stream->codec_cfg=&slot->codec;slot->stream->qos=&slot->qos;slot->stream->iso=&slot->channel;
    }
    return ESP_OK;
}
esp_err_t c3_bap_stream_binding_sync(c3_bap_stream_binding_t *b)
{
    if(!owner(b) || b->in_callback || b->accepted || b->sink->phase!=C3_BAP_SINK_PENDING ||
        !b->sink->pa_active || b->sink->handoff_armed || !c3_native_iso_relay_owner_ready())return ESP_ERR_INVALID_STATE;
    esp_err_t rc=esp_ble_iso_big_sync(b->sink->pa_handle,&b->request,&b->big);
    if(rc==ESP_OK)b->accepted=true;
    return rc;
}
typedef struct {
    c3_bap_stream_binding_t *binding;
    const c3_bis_acquisition_handoff_t *base;
} binding_handoff_t;
static bool handoff_arm(const c3_biginfo_t *info,const c3_bis_rx_candidate_t *candidate,
    uint16_t handle,void *context)
{
    binding_handoff_t *h=context;
    c3_bap_stream_binding_t *b=h->binding;
    return owner(b) && b->accepted && candidate && handle==b->sink->pa_handle &&
        c3_biginfo_not_older(&b->sink->metadata.biginfo,info) &&
        c3_bap_sink_arm_handoff(b->sink,b->generation)==ESP_OK;
}
static bool handoff_released(void *context)
{
    binding_handoff_t *h=context;
    c3_bap_stream_binding_t *b=h->binding;
    if(!owner(b))return false;
    const c3_bap_sink_event_t event={.kind=C3_BAP_SINK_EVENT_HANDOFF_RELEASED,
        .generation=b->generation,.broadcast_id=b->sink->broadcast_id,
        .source=b->sink->source,.pa_handle=b->sink->pa_handle};
    if(c3_bap_sink_dispatch(b->sink,&event)!=ESP_OK)return false;
    return !h->base->after_release || h->base->after_release(h->base->context);
}
static bool handoff_refreshed(const c3_biginfo_t *info,
    const c3_bis_rx_candidate_t *candidate,void *context)
{
    binding_handoff_t *h=context;
    c3_bap_stream_binding_t *b=h->binding;
    if(!owner(b) || !candidate || !c3_biginfo_not_older(info,&candidate->biginfo) ||
        !c3_biginfo_not_older(&candidate->biginfo,info) ||
        c3_bap_sink_refresh_released(b->sink,b->generation,candidate)!=ESP_OK)return false;
    return !h->base->after_refresh ||
        h->base->after_refresh(info,candidate,h->base->context);
}
static bool handoff_idle(void *context)
{
    binding_handoff_t *h=context;
    return h->base->acl_idle(h->base->context);
}
bool c3_bap_stream_binding_handoff(c3_bap_stream_binding_t *b,
    const c3_bis_acquisition_handoff_t *base,c3_biginfo_t *info,c3_bis_plan_t *plan,
    c3_bis_rx_candidate_t *candidate,c3_bis_acquisition_handoff_result_t *result)
{
    if(!result)return false;
    *result=(c3_bis_acquisition_handoff_result_t){.stage=C3_BIS_HANDOFF_ARGUMENT};
    if(!owner(b) || b->in_callback || !b->accepted || !base || base->before_release ||
        !base->acl_idle || !info || !plan || !candidate ||
        b->sink->phase!=C3_BAP_SINK_PENDING || !b->sink->pa_active || b->sink->handoff_armed)
        return false;
    binding_handoff_t context={.binding=b,.base=base};
    const c3_bis_acquisition_handoff_t handoff={.acquisition=base->acquisition,
        .before_release=handoff_arm,.after_release=handoff_released,
        .after_refresh=handoff_refreshed,.acl_idle=handoff_idle,
        .context=&context,.lead_hus=base->lead_hus};
    return c3_bis_acquisition_handoff_run(&handoff,info,plan,candidate,result);
}
esp_err_t c3_bap_stream_binding_release(c3_bap_stream_binding_t *b,bool clean)
{
    if(!owner(b) || b->in_callback || b->sink->phase!=C3_BAP_SINK_STOPPING)return ESP_ERR_INVALID_STATE;
    if(!clean)return ESP_FAIL;
    if(b->accepted && (b->stopped_mask!=(1u<<b->count)-1u ||
        c3_native_iso_relay_channel_count()))return ESP_ERR_INVALID_STATE;
    for(unsigned i=0;i<b->count;i++) {
        c3_bap_stream_slot_t *slot=&b->slots[i];
        if(slot->channel.state!=BT_ISO_STATE_DISCONNECTED || slot->channel.iso ||
            slot->stream->iso!=&slot->channel || slot->stream->codec_cfg!=&slot->codec ||
            slot->stream->qos!=&slot->qos)return ESP_ERR_INVALID_STATE;
    }
    esp_err_t rc=c3_bap_sink_retire(b->sink,b->generation,true);
    if(rc!=ESP_OK)return rc;
    for(unsigned i=0;i<b->count;i++) {
        c3_bap_stream_slot_t *slot=&b->slots[i];
        slot->stream->codec_cfg=slot->saved_codec;slot->stream->qos=slot->saved_qos;slot->stream->iso=NULL;
    }
    *b=(c3_bap_stream_binding_t){0};
    return ESP_OK;
}
