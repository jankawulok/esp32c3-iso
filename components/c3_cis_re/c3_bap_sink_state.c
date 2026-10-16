#include "c3_bap_sink_state.h"
static bool current(const c3_bap_sink_state_t *s,uint32_t generation)
{
    return s && generation && s->generation==generation &&
        s->phase!=C3_BAP_SINK_EMPTY && s->phase!=C3_BAP_SINK_RETIRED;
}
esp_err_t c3_bap_sink_dispatch(c3_bap_sink_state_t *s,const c3_bap_sink_event_t *event)
{
    if(!event)return ESP_ERR_INVALID_ARG;
    if(!current(s,event->generation) || s->pa_handle!=event->pa_handle ||
        !c3_broadcast_source_match(event->broadcast_id,&event->source,
            s->broadcast_id,&s->source))return ESP_ERR_INVALID_STATE;
    switch(event->kind) {
    case C3_BAP_SINK_EVENT_METADATA:
        return c3_bap_sink_offer(s,event->generation,event->pa_handle,event->metadata);
    case C3_BAP_SINK_EVENT_PA_LOST:
    case C3_BAP_SINK_EVENT_HANDOFF_RELEASED:
        if(event->metadata)return ESP_ERR_INVALID_ARG;
        return c3_bap_sink_pa_end(s,event->generation,event->pa_handle,
            event->kind==C3_BAP_SINK_EVENT_HANDOFF_RELEASED);
    default:
        return ESP_ERR_INVALID_ARG;
    }
}
esp_err_t c3_bap_sink_open(c3_bap_sink_state_t *s,const c3_broadcast_source_t *source,
    uint32_t id,uint16_t handle,uint32_t *generation)
{
    if(!s || !source || !generation || id>0xffffffu || handle==UINT16_MAX ||
        source->address_type>1 || source->sid>15)return ESP_ERR_INVALID_ARG;
    if((s->phase!=C3_BAP_SINK_EMPTY && s->phase!=C3_BAP_SINK_RETIRED) ||
        s->generation==UINT32_MAX)return ESP_ERR_INVALID_STATE;
    c3_bap_sink_state_t next={.phase=C3_BAP_SINK_PA,.generation=s->generation+1,
        .broadcast_id=id,.pa_handle=handle,.source=*source,.pa_active=true};
    *s=next;*generation=next.generation;
    return ESP_OK;
}
esp_err_t c3_bap_sink_offer(c3_bap_sink_state_t *s,uint32_t generation,uint16_t handle,
    const c3_bis_rx_candidate_t *metadata)
{
    if(!metadata)return ESP_ERR_INVALID_ARG;
    if(!current(s,generation) || !s->pa_active || s->pa_handle!=handle ||
        (s->phase!=C3_BAP_SINK_PA && s->phase!=C3_BAP_SINK_READY))return ESP_ERR_INVALID_STATE;
    if(!metadata->biginfo.num_bis || metadata->biginfo.num_bis>2)return ESP_ERR_NOT_SUPPORTED;
    if(s->phase==C3_BAP_SINK_READY &&
        !c3_biginfo_not_older(&s->metadata.biginfo,&metadata->biginfo))return ESP_ERR_INVALID_STATE;
    uint32_t available=0;
    c3_bis_profile_t profile;
    if(metadata->bis1_base.bis_index==1 && c3_bis_profile_select(&metadata->biginfo,
        &metadata->bis1_base,200,&profile))available|=2u;
    if(metadata->bis2_supported && metadata->bis2_base.bis_index==2 &&
        c3_bis_profile_select(&metadata->biginfo,&metadata->bis2_base,200,&profile))available|=4u;
    if(!available)return ESP_ERR_NOT_SUPPORTED;
    s->metadata=*metadata;s->available_bap_mask=available;s->phase=C3_BAP_SINK_READY;
    return ESP_OK;
}
esp_err_t c3_bap_sink_select(c3_bap_sink_state_t *s,uint32_t generation,uint32_t requested,
    esp_ble_audio_bap_stream_t *const streams[],uint8_t capacity)
{
    if(!streams)return ESP_ERR_INVALID_ARG;
    if(!current(s,generation) || s->phase!=C3_BAP_SINK_READY || !s->pa_active)
        return ESP_ERR_INVALID_STATE;
    c3_bap_rx_selection_t selection;
    esp_err_t rc=c3_bap_rx_select(requested,s->available_bap_mask,capacity,&selection);
    if(rc!=ESP_OK)return rc;
    for(unsigned i=0;i<selection.count;i++) {
        if(!streams[i] || !streams[i]->ops || !streams[i]->ops->recv ||
            (i && streams[i]==streams[0]))return ESP_ERR_INVALID_ARG;
        if(streams[i]->group || streams[i]->ep || streams[i]->iso || streams[i]->conn)
            return ESP_ERR_INVALID_STATE;
    }
    c3_bis_profile_t profiles[2]={0};
    if(selection.count==2) {
        if(!c3_bis_profile_dual_select(&s->metadata.biginfo,&s->metadata,100,profiles))
            return ESP_ERR_NOT_SUPPORTED;
    } else {
        const c3_base_selection_t *base=selection.bis[0]==1?&s->metadata.bis1_base:&s->metadata.bis2_base;
        if(!c3_bis_profile_select(&s->metadata.biginfo,base,200,&profiles[0]))return ESP_ERR_NOT_SUPPORTED;
    }
    s->selection=selection;
    for(unsigned i=0;i<selection.count;i++){s->profiles[i]=profiles[i];s->streams[i]=streams[i];}
    s->phase=C3_BAP_SINK_PENDING;
    return ESP_OK;
}
esp_err_t c3_bap_sink_arm_handoff(c3_bap_sink_state_t *s,uint32_t generation)
{
    if(!current(s,generation) || s->phase!=C3_BAP_SINK_PENDING ||
        !s->pa_active || s->handoff_armed)return ESP_ERR_INVALID_STATE;
    s->handoff_armed=true;return ESP_OK;
}
static bool same_base(const c3_base_selection_t *a,const c3_base_selection_t *b)
{
    return a->presentation_delay_us==b->presentation_delay_us &&
        a->sample_rate_hz==b->sample_rate_hz && a->channel_allocation==b->channel_allocation &&
        a->frame_bytes==b->frame_bytes && a->bis_index==b->bis_index &&
        a->total_bis==b->total_bis && a->subgroup_index==b->subgroup_index;
}
esp_err_t c3_bap_sink_refresh_released(c3_bap_sink_state_t *s,uint32_t generation,
    const c3_bis_rx_candidate_t *metadata)
{
    if(!metadata)return ESP_ERR_INVALID_ARG;
    if(!current(s,generation) || s->phase!=C3_BAP_SINK_PENDING || s->pa_active ||
        s->handoff_armed)return ESP_ERR_INVALID_STATE;
    for(unsigned i=0;i<s->selection.count;i++) {
        bool second=s->selection.bis[i]==2;
        if((second && !metadata->bis2_supported) || !same_base(
            second?&s->metadata.bis2_base:&s->metadata.bis1_base,
            second?&metadata->bis2_base:&metadata->bis1_base))return ESP_ERR_INVALID_STATE;
    }
    c3_bap_sink_state_t next=*s;
    next.phase=C3_BAP_SINK_READY;next.pa_active=true;
    esp_err_t rc=c3_bap_sink_offer(&next,generation,s->pa_handle,metadata);
    if(rc!=ESP_OK)return rc;
    s->metadata=next.metadata;s->available_bap_mask=next.available_bap_mask;
    return ESP_OK;
}
esp_err_t c3_bap_sink_pa_end(c3_bap_sink_state_t *s,uint32_t generation,uint16_t handle,bool handoff)
{
    if(!current(s,generation) || !s->pa_active || handle!=s->pa_handle ||
        (handoff && (!s->handoff_armed || s->phase!=C3_BAP_SINK_PENDING)))return ESP_ERR_INVALID_STATE;
    s->pa_active=s->handoff_armed=false;
    if(!handoff)s->phase=C3_BAP_SINK_STOPPING;
    return ESP_OK;
}
esp_err_t c3_bap_sink_connected(c3_bap_sink_state_t *s,uint32_t generation)
{
    if(!current(s,generation) || s->phase!=C3_BAP_SINK_PENDING || s->pa_active || s->handoff_armed)
        return ESP_ERR_INVALID_STATE;
    s->phase=C3_BAP_SINK_ACTIVE;return ESP_OK;
}
esp_err_t c3_bap_sink_stop(c3_bap_sink_state_t *s,uint32_t generation)
{
    if(!current(s,generation) || s->phase==C3_BAP_SINK_STOPPING)return ESP_ERR_INVALID_STATE;
    s->handoff_armed=false;s->phase=C3_BAP_SINK_STOPPING;return ESP_OK;
}
esp_err_t c3_bap_sink_retire(c3_bap_sink_state_t *s,uint32_t generation,bool clean)
{
    if(!current(s,generation) || s->phase!=C3_BAP_SINK_STOPPING)return ESP_ERR_INVALID_STATE;
    if(!clean)return ESP_FAIL;
    *s=(c3_bap_sink_state_t){.phase=C3_BAP_SINK_RETIRED,.generation=generation};
    return ESP_OK;
}
