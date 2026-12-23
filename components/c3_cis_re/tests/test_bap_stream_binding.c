/* Real source bridge + ISO relay. OS/time are simulated; no radio execution. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_bap_stream_binding.h"
#include "c3_native_iso_relay.h"
#include "c3_bap_receiver.h"
#include "../../../examples/iso_receiver/main/bap_frontend.h"
static int owner_task,other_task,isr;
static TaskHandle_t task=&owner_task;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return task;}
int xPortInIsrContext(void){return isr;}
void vTaskDelay(TickType_t ticks){(void)ticks;}
int64_t esp_timer_get_time(void){return 1000;}
/* Simulated acquisition receipts exercise bridge callbacks, not hardware gates. */
static unsigned released,refreshed;
static bool release_failure,refresh_failure,frontend_loss;
static bool idle(void *p){assert(p==&released);return true;}
static bool release_note(void *p){assert(p==&released);released++;return true;}
static bool refresh_note(const c3_biginfo_t *i,const c3_bis_rx_candidate_t *m,void *p)
{assert(p==&released && i->payload_count==m->biginfo.payload_count);refreshed++;return true;}
bool c3_bis_acquisition_handoff_run(const c3_bis_acquisition_handoff_t *h,
    c3_biginfo_t *info,c3_bis_plan_t *plan,c3_bis_rx_candidate_t *candidate,
    c3_bis_acquisition_handoff_result_t *result)
{
    (void)plan;
    result->stage=C3_BIS_HANDOFF_REQUEST;
    assert(h->acl_idle(h->context));
    if(frontend_loss) {
        esp_ble_iso_gap_app_event_t lost={.type=ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST};
        lost.pa_sync_lost.sync_handle=1;example_bap_gap(&lost);
    }
    if(!h->before_release(info,candidate,1,h->context))return false;
    result->stage=C3_BIS_HANDOFF_RELEASE;
    if(release_failure)return false;
    result->stage=C3_BIS_HANDOFF_NOTIFY;
    if(!h->after_release(h->context))return false;
    candidate->biginfo.payload_count++;*info=candidate->biginfo;
    if(refresh_failure)candidate->bis2_base.frame_bytes++;
    result->stage=C3_BIS_HANDOFF_REFRESH;
    if(!h->after_refresh(info,candidate,h->context))return false;
    result->stage=C3_BIS_HANDOFF_READY;
    return true;
}
static c3_bap_stream_binding_t binding;
static c3_bap_sink_state_t sink;
static esp_ble_audio_bap_stream_t streams[2];
static unsigned connects[2],starts[2],receives[2],disconnects[2],stops[2];
static esp_ble_iso_recv_info_t last[2];
static unsigned channel_count=2,first_bis=1,expected_sdu=100;
static unsigned index_of(esp_ble_audio_bap_stream_t *s)
{assert(s==&streams[0] || s==&streams[1]);return s==&streams[1];}
static void connected(esp_ble_audio_bap_stream_t *s)
{
    unsigned i=index_of(s);
    assert(!starts[i] && ++connects[i]==1 && sink.phase==C3_BAP_SINK_ACTIVE);
    assert(s->iso==binding.channels[i] && s->codec_cfg==&binding.slots[i].codec);
    assert(s->qos->sdu==expected_sdu && s->qos->interval==10000 && s->qos->pd==40000);
    assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE);
}
static void started(esp_ble_audio_bap_stream_t *s)
{
    unsigned i=index_of(s);assert(connects[i]==1 && ++starts[i]==1);
    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(s->iso,&info)==ESP_OK && info.sync_receiver.bis_number==first_bis+i);
}
static void receive(esp_ble_audio_bap_stream_t *s,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    unsigned i=index_of(s);
    for(unsigned c=0;c<channel_count;c++)assert(starts[c]==1);
    assert(!stops[i]);
    assert((payload && length==expected_sdu && payload[0]==i+1) || (!payload && !length));
    assert(info->flags & ESP_BLE_ISO_FLAGS_TS);
    ++receives[i];last[i]=*info;
}
static void disconnected(esp_ble_audio_bap_stream_t *s,uint8_t reason)
{
    (void)reason;unsigned i=index_of(s);
    assert(!stops[i] && ++disconnects[i]==1 && sink.phase==C3_BAP_SINK_STOPPING);
    assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE);
}
static void stopped(esp_ble_audio_bap_stream_t *s,uint8_t reason)
{(void)reason;unsigned i=index_of(s);assert(disconnects[i]==1 && ++stops[i]==1);}
static esp_ble_audio_bap_stream_ops_t ops={.connected=connected,.started=started,
    .recv=receive,.disconnected=disconnected,.stopped=stopped};
static c3_bis_rx_candidate_t candidate(void)
{
    c3_bis_rx_candidate_t m={.biginfo={.num_bis=2,.phy=1,.bn=1,.irc=3,.nse=3,
        .iso_interval=8,.sdu_interval_us=10000,.max_sdu=100,.max_pdu=100,
        .sub_interval_us=1198,.bis_spacing_us=3594},.bis2_supported=true};
    m.bis1_base=(c3_base_selection_t){.bis_index=1,.total_bis=2,.sample_rate_hz=48000,
        .frame_bytes=100,.channel_allocation=1,.presentation_delay_us=40000};
    m.bis2_base=m.bis1_base;m.bis2_base.bis_index=2;m.bis2_base.channel_allocation=2;
    m.base=m.bis1_base;return m;
}
static void run(const char *scenario)
{
    memset(connects,0,sizeof connects);memset(starts,0,sizeof starts);
    memset(receives,0,sizeof receives);memset(disconnects,0,sizeof disconnects);memset(stops,0,sizeof stops);
    esp_ble_audio_codec_cfg_t saved_codec={0};esp_ble_audio_bap_qos_cfg_t saved_qos={0};
    for(unsigned i=0;i<2;i++) {
        streams[i]=(esp_ble_audio_bap_stream_t){.codec_cfg=&saved_codec,.qos=&saved_qos};
        assert(esp_ble_audio_bap_stream_cb_register(&streams[i],&ops)==ESP_OK);
    }
    c3_broadcast_source_t source={.sid=1};uint32_t generation;
    assert(c3_bap_sink_open(&sink,&source,0x123456,1,&generation)==ESP_OK);
    c3_bis_rx_candidate_t m=candidate();
    assert(c3_bap_sink_offer(&sink,generation,1,&m)==ESP_OK);
    esp_ble_audio_bap_stream_t *list[]={&streams[0],&streams[1]};
    assert(c3_bap_sink_select(&sink,generation,6,list,2)==ESP_OK);
    assert(c3_bap_stream_binding_prepare(&binding,&sink,generation,0)==ESP_ERR_INVALID_ARG);
    assert(streams[0].codec_cfg==&saved_codec && !streams[0].iso);
    assert(c3_bap_stream_binding_prepare(&binding,&sink,generation,100)==ESP_OK);
    assert(c3_bap_stream_binding_prepare(&binding,&sink,generation,100)==ESP_ERR_INVALID_STATE);
    /* Wire configuration round-trips through our existing BASE parser. */
    const uint8_t expected[19]={2,1,8,2,2,1,5,3,1,0,0,0,3,4,100,0,2,5,1};
    assert(!memcmp(streams[0].codec_cfg->data,expected,sizeof expected));
    assert(streams[1].codec_cfg->data[8]==2 && streams[1].codec_cfg->data_len==19);
    uint8_t base[33]={0x40,0x9c,0,1,1,6,0,0,0,0,19};
    memcpy(base+11,streams[0].codec_cfg->data,19);base[31]=1;
    c3_base_selection_t decoded;
    assert(c3_base_select(base,sizeof base,1,1,&decoded)==C3_BASE_OK);
    assert(decoded.sample_rate_hz==48000 && decoded.frame_bytes==100 && decoded.channel_allocation==1);

    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_bap_stream_binding_sync(&binding)==ESP_ERR_INVALID_STATE);
    assert(c3_native_iso_relay_bind(NULL)==ESP_OK);
    assert(c3_native_iso_relay_owner_ready() && c3_native_iso_relay_timeout_ms()==0);
    bool failed_sync=!strcmp(scenario,"failed_sync");
    c3_native_iso_relay_publish_sync(failed_sync?2:1);
    if(failed_sync) {
        assert(c3_bap_stream_binding_sync(&binding)==ESP_ERR_NOT_FOUND && !binding.accepted);
        assert(c3_bap_sink_stop(&sink,generation)==ESP_OK);
        c3_native_iso_relay_unbind();
    } else {
        assert(c3_bap_stream_binding_sync(&binding)==ESP_OK && binding.accepted);
        assert(c3_bap_stream_binding_sync(&binding)==ESP_ERR_INVALID_STATE);
        bool pending=!strcmp(scenario,"pending");
        if(!pending) {
            if(!strcmp(scenario,"foreign")) {
                task=&other_task;
                assert(c3_bap_stream_binding_sync(&binding)==ESP_ERR_INVALID_STATE);
                binding.channels[0]->ops->connected(binding.channels[0]);
                task=&owner_task;isr=1;
                binding.channels[0]->ops->connected(binding.channels[0]);isr=0;
                assert(!connects[0] && !binding.connected_mask);
            }
            assert(c3_bap_sink_arm_handoff(&sink,generation)==ESP_OK);
            assert(c3_bap_sink_pa_end(&sink,generation,1,true)==ESP_OK);
            assert(c3_native_iso_relay_configure_size(&m.biginfo,100)==ESP_OK);
            c3_bis_receiver_receiving();
            if(!strcmp(scenario,"path_error"))binding.slots[0].codec.ctlr_transcode=true;
            uint8_t payload[2][100]={{1},{2}};
            c3_bis_receiver_frame_t frame={.valid=true,.payload=payload[0],.length=100,
                .event_counter=65535,.anchor_hus=C3_BIS_SDU_CLOCK_WRAP-10000};
            c3_native_iso_relay_frame_bis(1,&frame);
            if(!strcmp(scenario,"path_error")) {
                assert(binding.error==ESP_ERR_NOT_SUPPORTED && !starts[0] && !receives[0]);
                assert(c3_bis_receiver_stop_requested());
            } else {
                frame.payload=payload[1];c3_native_iso_relay_frame_bis(2,&frame);
                assert(receives[0]==1 && receives[1]==1 && last[0].ts==last[1].ts);
                if(!strcmp(scenario,"bad_frame")) {
                    frame.payload=payload[0];frame.event_counter=0;frame.anchor_hus=10000;frame.length=99;
                    c3_native_iso_relay_frame_bis(1,&frame);
                    assert(binding.error==ESP_ERR_INVALID_ARG && receives[0]==1);
                } else {
                    frame.payload=NULL;frame.length=0;frame.valid=false;
                    frame.event_counter=0;frame.anchor_hus=10000;
                    c3_native_iso_relay_frame_bis(1,&frame);
                    frame.payload=payload[1];frame.length=100;frame.valid=true;frame.selected_subevent=2;
                    c3_native_iso_relay_frame_bis(2,&frame);
                    assert(receives[0]==2 && receives[1]==2 && last[0].seq_num==1 && last[1].seq_num==1);
                    assert(last[0].ts==last[1].ts && !binding.error);
                }
            }
        }
        if(!c3_bis_receiver_stop_requested())assert(esp_ble_iso_big_terminate(binding.big)==ESP_OK);
        assert(!stops[0] && !stops[1]);
        c3_native_iso_relay_disconnected(0x08);
        assert(stops[0]==1 && stops[1]==1);
        assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE); /* Still attached, including pending. */
        c3_native_iso_relay_unbind();
    }
    assert(c3_bap_stream_binding_release(&binding,false)==ESP_FAIL && binding.in_use && sink.streams[0]);
    if(!strcmp(scenario,"mutation")) {
        streams[0].iso=NULL;
        assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE && binding.in_use);
        streams[0].iso=binding.channels[0];
    }
    assert(c3_bap_stream_binding_release(&binding,true)==ESP_OK);
    assert(!binding.in_use && sink.phase==C3_BAP_SINK_RETIRED);
    for(unsigned i=0;i<2;i++)assert(!streams[i].iso && streams[i].codec_cfg==&saved_codec && streams[i].qos==&saved_qos);
    assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE);
    c3_bis_receiver_finish(true);
}
static void single_bis2(const char *scenario)
{
    bool freq32=!strcmp(scenario,"freq32");
    release_failure=!strcmp(scenario,"handoff_release_fail");
    refresh_failure=!strcmp(scenario,"handoff_refresh_fail");
    channel_count=1;first_bis=2;expected_sdu=freq32?80:60;
    streams[0]=(esp_ble_audio_bap_stream_t){.ops=&ops};
    c3_broadcast_source_t source={.sid=1};uint32_t generation;
    assert(c3_bap_sink_open(&sink,&source,1,1,&generation)==ESP_OK);
    c3_bis_rx_candidate_t m=candidate();
    m.bis2_base.sample_rate_hz=freq32?32000:24000;
    m.bis2_base.frame_bytes=expected_sdu;
    assert(c3_bap_sink_offer(&sink,generation,1,&m)==ESP_OK);
    esp_ble_audio_bap_stream_t *list[]={&streams[0]};
    assert(c3_bap_sink_select(&sink,generation,4,list,1)==ESP_OK);
    assert(c3_bap_stream_binding_prepare(&binding,&sink,generation,100)==ESP_OK);
    assert(streams[0].codec_cfg->data[2]==(freq32?ESP_BLE_AUDIO_CODEC_CFG_FREQ_32KHZ:ESP_BLE_AUDIO_CODEC_CFG_FREQ_24KHZ));
    assert(streams[0].codec_cfg->data[8]==2 && streams[0].codec_cfg->data[14]==expected_sdu);
    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_native_iso_relay_bind(NULL)==ESP_OK);c3_native_iso_relay_publish_sync(1);
    assert(c3_bap_stream_binding_sync(&binding)==ESP_OK);
    const c3_bis_acquisition_handoff_t h={.acl_idle=idle,.after_release=release_note,
        .after_refresh=refresh_note,.context=&released};
    c3_bis_acquisition_handoff_result_t receipt;c3_bis_plan_t plan={0};
    c3_biginfo_t info=m.biginfo;
    if(release_failure || refresh_failure) {
        assert(!c3_bap_stream_binding_handoff(&binding,&h,&info,&plan,&m,&receipt));
        assert(receipt.stage==(release_failure?C3_BIS_HANDOFF_RELEASE:C3_BIS_HANDOFF_REFRESH));
        assert(binding.in_use && binding.accepted && sink.phase==C3_BAP_SINK_PENDING);
        assert(sink.pa_active==release_failure && sink.handoff_armed==release_failure);
        assert(refreshed==0 && released==(refresh_failure?1u:0u));
        assert(c3_bap_stream_binding_release(&binding,true)==ESP_ERR_INVALID_STATE);
        assert(esp_ble_iso_big_terminate(binding.big)==ESP_OK);
        c3_native_iso_relay_disconnected(0x16);c3_native_iso_relay_unbind();
        assert(stops[0]==1 && !starts[0] && c3_bap_stream_binding_release(&binding,true)==ESP_OK);
        c3_bis_receiver_finish(true);return;
    }
    task=&other_task;
    assert(!c3_bap_stream_binding_handoff(&binding,&h,&info,&plan,&m,&receipt));
    task=&owner_task;
    assert(!released && !sink.handoff_armed);
    assert(c3_bap_stream_binding_handoff(&binding,&h,&info,&plan,&m,&receipt));
    assert(receipt.stage==C3_BIS_HANDOFF_READY && released==1 && refreshed==1);
    assert(!sink.pa_active && !sink.handoff_armed && sink.metadata.biginfo.payload_count==1);
    assert(!c3_bap_stream_binding_handoff(&binding,&h,&info,&plan,&m,&receipt));
    assert(receipt.stage==C3_BIS_HANDOFF_ARGUMENT && released==1);
    assert(c3_native_iso_relay_configure_size(&m.biginfo,expected_sdu)==ESP_OK);
    c3_bis_receiver_receiving();
    uint8_t payload[80]={1};
    c3_bis_receiver_frame_t frame={.valid=true,.payload=payload,.length=expected_sdu,
        .event_counter=9,.anchor_hus=100000+2*3594};
    c3_native_iso_relay_frame_bis(2,&frame);
    assert(receives[0]==1 && last[0].ts==56434 && !binding.error);
    assert(esp_ble_iso_big_terminate(binding.big)==ESP_OK);
    c3_native_iso_relay_disconnected(0x16);c3_native_iso_relay_unbind();
    assert(stops[0]==1 && c3_bap_stream_binding_release(&binding,true)==ESP_OK);
    assert(!streams[0].iso && !streams[0].codec_cfg && !streams[0].qos);
    c3_bis_receiver_finish(true);
}
bool c3_native_receiver_owned(void){return c3_native_iso_relay_owner_ready();}
bool c3_native_gap_nimble_drain_pa(void){return true;}
bool c3_native_receiver_discovery_release_notify(void)
{
    esp_ble_iso_gap_app_event_t lost={.type=ESP_BLE_ISO_GAP_EVENT_PA_SYNC_LOST};
    lost.pa_sync_lost.sync_handle=1;example_bap_gap(&lost);return true;
}
esp_err_t c3_native_receiver_announcement(uint16_t handle,const c3_biginfo_t *info)
{(void)info;c3_native_iso_relay_publish_sync(handle);return ESP_OK;}
c3_bis_acquisition_wait_result_t c3_native_receiver_discovery_wait(
    const c3_native_discovery_t *d,uint32_t timeout,c3_biginfo_t *info,
    c3_bis_plan_t *plan,c3_bis_rx_candidate_t *m,c3_native_discovery_stage_t *stage)
{
    (void)d;(void)timeout;*m=candidate();*info=m->biginfo;*plan=(c3_bis_plan_t){0};
    *stage=C3_NATIVE_DISCOVERY_READY;return C3_BIS_ACQUISITION_READY;
}
static void frontend(const char *scenario)
{
    frontend_loss=!strcmp(scenario,"frontend_loss");
    assert(!c3_bap_receiver_prepare(0,2,1000));
    assert(!c3_bap_receiver_prepare(2,2,1000));
    assert(!c3_bap_receiver_prepare(1,2,0));
    bool bis2=!strcmp(scenario,"frontend_bis2");
    assert(bis2?c3_bap_receiver_prepare(1,4,1000):example_bap_prepare());
    task=&other_task;
    assert(!example_bap_prepare() && !example_bap_complete(true));
    assert(!example_bap_channel(0) && example_bap_error()==ESP_ERR_INVALID_STATE);
    task=&owner_task;
    assert(!example_bap_channel(0) && !example_bap_error());
    esp_ble_iso_gap_app_event_t event={.type=ESP_BLE_ISO_GAP_EVENT_EXT_SCAN_RECV};
    uint8_t ad[]={6,0x16,0x52,0x18,0x56,0x34,0x12};
    event.ext_scan_recv.sid=1;event.ext_scan_recv.per_adv_itvl=48;
    event.ext_scan_recv.addr.val[0]=7;
    event.ext_scan_recv.data=ad;event.ext_scan_recv.data_len=sizeof ad;
    if(strcmp(scenario,"frontend_missing_ad"))example_bap_gap(&event);
    event=(esp_ble_iso_gap_app_event_t){.type=ESP_BLE_ISO_GAP_EVENT_PA_SYNC};
    event.pa_sync.sync_handle=1;event.pa_sync.sid=1;
    event.pa_sync.addr.val[0]=!strcmp(scenario,"frontend_wrong_source")?8:7;
    example_bap_gap(&event);
    static c3_bis_acquisition_t acquisition;
    atomic_store(&acquisition.owner.sync_handle,!strcmp(scenario,"frontend_wrong_handle")?2:1);
    atomic_store(&acquisition.owner.sync_established,true);
    const c3_native_discovery_t discovery={.acquisition=&acquisition,.acl_idle=idle,.context=&released};
    esp_ble_iso_big_t *big=NULL;
    const c3_native_acquire_t a={.discovery=&discovery,.big=&big,.lead_hus=40000};
    c3_biginfo_t info;c3_bis_plan_t plan;c3_bis_rx_candidate_t m;c3_native_acquire_result_t receipt;
    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_native_iso_relay_bind(NULL)==ESP_OK);
    esp_err_t rc=example_bap_acquire(&a,&info,&plan,&m,&receipt,NULL);
    if(!strcmp(scenario,"frontend_wrong_source") || !strcmp(scenario,"frontend_missing_ad") ||
        !strcmp(scenario,"frontend_wrong_handle")) {
        assert(rc==ESP_ERR_INVALID_STATE && !big && !example_bap_channel(0));
        assert(!example_bap_prepare()); /* Native attachment is still retained. */
        c3_native_iso_relay_unbind();assert(example_bap_complete(true));
    } else if(frontend_loss) {
        assert(rc==ESP_FAIL && big && example_bap_channel(0));
        assert(c3_bis_receiver_stop_requested() && !example_bap_complete(true));
        assert(esp_ble_iso_big_terminate(big)==ESP_OK);
        c3_native_iso_relay_disconnected(0x08);c3_native_iso_relay_unbind();
        assert(example_bap_complete(true));
    } else {
        assert(rc==ESP_OK && big && receipt.handoff.stage==C3_BIS_HANDOFF_READY);
        esp_ble_iso_chan_t *channel=example_bap_channel(0);
        assert(channel && !example_bap_channel(C3_ISO_RECEIVER_CHANNELS));
        if(C3_ISO_RECEIVER_CHANNELS==2)assert(example_bap_channel(1));
        assert(!example_bap_prepare() && !example_bap_complete(true));
        assert(c3_native_iso_relay_configure_size(&info,100)==ESP_OK);
        c3_bis_receiver_receiving();uint8_t payload[100]={1};
        const c3_bis_receiver_frame_t frame={.valid=true,.payload=payload,.length=100,
            .event_counter=7,.anchor_hus=100000};
        c3_native_iso_relay_frame_bis(bis2?2:1,&frame);
        esp_ble_iso_info_t channel_info;
        assert(esp_ble_iso_chan_get_info(channel,&channel_info)==ESP_OK);
        assert(channel_info.sync_receiver.bis_number==(bis2?2:1));
        if(C3_ISO_RECEIVER_CHANNELS==2) {
            c3_native_iso_relay_frame_bis(2,&frame);
            assert(example_bap_channel(1)->state==BT_ISO_STATE_CONNECTED);
        }
        assert(channel->state==BT_ISO_STATE_CONNECTED && !example_bap_error());
        assert(esp_ble_iso_big_terminate(big)==ESP_OK);
        c3_native_iso_relay_disconnected(0x16);c3_native_iso_relay_unbind();
        assert(!example_bap_complete(false) && example_bap_channel(0)==channel);
        assert(example_bap_complete(true) && !example_bap_channel(0));
    }
    c3_bis_receiver_finish(true);
}
int main(int argc,char **argv)
{
    esp_ble_audio_bap_stream_t registration={.user_data=&owner_task};
    esp_ble_audio_bap_stream_ops_t replacement={0};
    assert(esp_ble_audio_bap_stream_cb_register(NULL,&ops)==ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_stream_cb_register(&registration,NULL)==ESP_ERR_INVALID_ARG);
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&ops)==ESP_OK);
    assert(registration.ops==&ops && registration.user_data==&owner_task);
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&replacement)==ESP_OK);
    assert(registration.ops==&replacement);
    registration.iso=(esp_ble_iso_chan_t *)&owner_task;
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&ops)==ESP_ERR_INVALID_STATE);
    assert(registration.ops==&replacement);registration.iso=NULL;
    registration.group=&owner_task;
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&ops)==ESP_ERR_INVALID_STATE);
    registration.group=NULL;isr=1;
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&ops)==ESP_ERR_INVALID_STATE);
    isr=0;task=NULL;
    assert(esp_ble_audio_bap_stream_cb_register(&registration,&ops)==ESP_ERR_INVALID_STATE);
    task=&owner_task;

    assert(argc==2);
    if(!strncmp(argv[1],"frontend",8)) {
        frontend(argv[1]);
        if(!strcmp(argv[1],"frontend_reuse"))frontend("frontend");
    } else if(!strcmp(argv[1],"single2") || !strcmp(argv[1],"freq32") || !strncmp(argv[1],"handoff_",8))single_bis2(argv[1]);else run(argv[1]);
    if(!strcmp(argv[1],"reuse")){run("clean");assert(sink.generation==2);}
    printf("BAP stream binding %s: PASS\n",argv[1]);
}
