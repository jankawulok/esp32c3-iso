#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "c3_bap_sink_state.h"
static void receive(esp_ble_audio_bap_stream_t *stream,const esp_ble_iso_recv_info_t *info,
    const uint8_t *data,uint16_t length)
{(void)stream;(void)info;(void)data;(void)length;assert(!"state model must not dispatch");}
static c3_bis_rx_candidate_t metadata(void)
{
    c3_bis_rx_candidate_t m={.biginfo={.num_bis=2,.phy=1,.bn=1,.irc=3,.nse=3,
        .iso_interval=8,.sdu_interval_us=10000,.max_sdu=100,.max_pdu=100,
        .sub_interval_us=1198,.bis_spacing_us=3594},.bis2_supported=true};
    m.bis1_base=(c3_base_selection_t){.bis_index=1,.total_bis=2,.sample_rate_hz=48000,
        .frame_bytes=100,.channel_allocation=1,.presentation_delay_us=40000};
    m.bis2_base=m.bis1_base;m.bis2_base.bis_index=2;m.bis2_base.channel_allocation=2;
    m.base=m.bis1_base;return m;
}
int main(void)
{
    c3_bap_sink_state_t s={0},saved;
    c3_broadcast_source_t source={.address={1,2,3,4,5,6},.address_type=1,.sid=3};
    esp_ble_audio_bap_stream_ops_t ops={.recv=receive};
    esp_ble_audio_bap_stream_t left={.ops=&ops},right={.ops=&ops};
    esp_ble_audio_bap_stream_t *streams[]={&left,&right};
    uint32_t generation=99;
    assert(c3_bap_sink_open(&s,&source,0x123456,7,&generation)==ESP_OK && generation==1);
    saved=s;
    assert(c3_bap_sink_open(&s,&source,1,8,&generation)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_arm_handoff(&s,generation)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_pa_end(&s,generation,7,true)==ESP_ERR_INVALID_STATE);
    assert(!memcmp(&s,&saved,sizeof s));
    c3_bis_rx_candidate_t m=metadata();
    m.biginfo.framed=1;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_ERR_NOT_SUPPORTED);
    assert(!memcmp(&s,&saved,sizeof s));
    m=metadata();
    assert(c3_bap_sink_offer(&s,generation,8,&m)==ESP_ERR_INVALID_STATE);
    c3_bap_sink_event_t event={.kind=C3_BAP_SINK_EVENT_METADATA,
        .generation=generation,.broadcast_id=0x123456,.pa_handle=7,.source=source,.metadata=&m};
    c3_bap_sink_event_t wrong=event;
    for(unsigned field=0;field<7;field++) {
        wrong=event;
        switch(field) {
        case 0:wrong.generation++;break;
        case 1:wrong.broadcast_id++;break;
        case 2:wrong.pa_handle++;break;
        case 3:wrong.source.address[0]++;break;
        case 4:wrong.source.address_type=0;break;
        case 5:wrong.source.sid++;break;
        default:wrong.broadcast_id|=0x1000000u;break;
        }
        assert(c3_bap_sink_dispatch(&s,&wrong)==ESP_ERR_INVALID_STATE);
        assert(!memcmp(&s,&saved,sizeof s));
    }
    wrong=event;wrong.kind=(c3_bap_sink_event_kind_t)99;
    assert(c3_bap_sink_dispatch(&s,&wrong)==ESP_ERR_INVALID_ARG);
    assert(!memcmp(&s,&saved,sizeof s));
    assert(c3_bap_sink_dispatch(&s,&event)==ESP_OK);
    assert(s.phase==C3_BAP_SINK_READY && s.available_bap_mask==6);
    saved=s;m.biginfo.framed=1;
    assert(c3_bap_sink_offer(&s,generation,7,&m)!=ESP_OK && !memcmp(&s,&saved,sizeof s));
    m=metadata();m.biginfo.payload_count=1;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_OK);
    m.biginfo.payload_count=0;saved=s;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_ERR_INVALID_STATE && !memcmp(&s,&saved,sizeof s));
    assert(c3_bap_sink_select(&s,generation,6,streams,1)==ESP_ERR_NOT_SUPPORTED);
    esp_ble_audio_bap_stream_t *duplicates[]={&left,&left};
    assert(c3_bap_sink_select(&s,generation,6,duplicates,2)==ESP_ERR_INVALID_ARG);
    right.group=&right;
    assert(c3_bap_sink_select(&s,generation,6,streams,2)==ESP_ERR_INVALID_STATE);
    right.group=NULL;
    m=metadata();m.bis2_base.subgroup_index=1;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_ERR_INVALID_STATE); /* Older than saved count1. */
    m.biginfo.payload_count=2;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_OK);
    assert(c3_bap_sink_select(&s,generation,6,streams,2)==ESP_ERR_NOT_SUPPORTED);
    m.bis2_base.subgroup_index=0;m.biginfo.payload_count=3;
    assert(c3_bap_sink_offer(&s,generation,7,&m)==ESP_OK);
    assert(c3_bap_sink_select(&s,generation,6,streams,2)==ESP_OK);
    assert(s.selection.iso_mask==3 && s.streams[0]==&left && s.streams[1]==&right);
    assert(!left.iso && !left.ep && !left.group && !right.iso);
    assert(s.profiles[0].bis_index==1 && s.profiles[1].bis_index==2);
    assert(c3_bap_sink_connected(&s,generation)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_arm_handoff(&s,generation)==ESP_OK);
    event.kind=C3_BAP_SINK_EVENT_HANDOFF_RELEASED;
    saved=s;
    assert(c3_bap_sink_dispatch(&s,&event)==ESP_ERR_INVALID_ARG);
    assert(!memcmp(&s,&saved,sizeof s));
    event.metadata=NULL;
    assert(c3_bap_sink_dispatch(&s,&event)==ESP_OK);
    saved=s;
    assert(c3_bap_sink_dispatch(&s,&event)==ESP_ERR_INVALID_STATE);
    assert(!memcmp(&s,&saved,sizeof s));
    assert(!s.pa_active && s.phase==C3_BAP_SINK_PENDING && s.streams[1]==&right);
    m=s.metadata;m.biginfo.payload_count++;m.biginfo.offset++;
    assert(c3_bap_sink_refresh_released(&s,generation,&m)==ESP_OK);
    saved=s;
    for(unsigned field=0;field<9;field++) {
        c3_bis_rx_candidate_t changed=m;
        switch(field) {
        case 0:changed.bis1_base.sample_rate_hz=24000;break;
        case 1:changed.bis2_base.frame_bytes=120;break;
        case 2:changed.bis1_base.presentation_delay_us++;break;
        case 3:changed.bis2_base.channel_allocation=1;break;
        case 4:changed.bis2_base.subgroup_index++;break;
        case 5:changed.bis2_supported=false;break;
        case 6:changed.biginfo.seed_access_address++;break;
        case 7:changed.biginfo.payload_count--;break;
        default:changed.bis1_base.total_bis=1;break;
        }
        assert(c3_bap_sink_refresh_released(&s,generation,&changed)!=ESP_OK);
        assert(!memcmp(&s,&saved,sizeof s));
    }
    assert(c3_bap_sink_connected(&s,generation)==ESP_OK && s.phase==C3_BAP_SINK_ACTIVE);
    assert(c3_bap_sink_retire(&s,generation,true)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_stop(&s,generation)==ESP_OK);
    saved=s;
    assert(c3_bap_sink_retire(&s,generation,false)==ESP_FAIL && !memcmp(&s,&saved,sizeof s));
    uint32_t next=0;
    assert(c3_bap_sink_open(&s,&source,1,7,&next)==ESP_ERR_INVALID_STATE && next==0);
    assert(c3_bap_sink_retire(&s,generation,true)==ESP_OK);
    assert(!s.streams[0] && !s.streams[1] && s.phase==C3_BAP_SINK_RETIRED);
    assert(c3_bap_sink_open(&s,&source,0x654321,7,&next)==ESP_OK && next==2);
    saved=s;
    assert(c3_bap_sink_pa_end(&s,generation,7,false)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_stop(&s,generation)==ESP_ERR_INVALID_STATE && !memcmp(&s,&saved,sizeof s));
    /* Real PA loss, even while handoff is armed, must retain streams and stop. */
    m=metadata();assert(c3_bap_sink_offer(&s,next,7,&m)==ESP_OK);
    assert(c3_bap_sink_select(&s,next,4,streams,1)==ESP_OK);
    assert(s.selection.count==1 && s.selection.bis[0]==2 && s.profiles[0].bis_index==2);
    assert(c3_bap_sink_arm_handoff(&s,next)==ESP_OK);
    event=(c3_bap_sink_event_t){.kind=C3_BAP_SINK_EVENT_PA_LOST,
        .generation=next,.broadcast_id=0x654321,.pa_handle=7,.source=source};
    assert(c3_bap_sink_dispatch(&s,&event)==ESP_OK && s.phase==C3_BAP_SINK_STOPPING);
    assert(s.streams[0]==&left && !s.handoff_armed);
    assert(c3_bap_sink_connected(&s,next)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_retire(&s,next,true)==ESP_OK);
    /* Counter exhaustion cannot recycle stale asynchronous generations. */
    s.generation=UINT32_MAX;saved=s;
    assert(c3_bap_sink_open(&s,&source,1,7,&next)==ESP_ERR_INVALID_STATE && !memcmp(&s,&saved,sizeof s));
    assert(c3_bap_sink_open(&s,&source,1,UINT16_MAX,&next)==ESP_ERR_INVALID_ARG);
    assert(c3_bap_sink_offer(NULL,1,7,&m)==ESP_ERR_INVALID_STATE);
    assert(c3_bap_sink_offer(&s,1,7,NULL)==ESP_ERR_INVALID_ARG);
    puts("BAP sink state: handoff/loss, profile, streams, stale receipts and retained cleanup PASS");
}
