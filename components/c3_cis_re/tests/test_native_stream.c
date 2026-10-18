/* Actual stream adapter + encoded queues/views; radio/host bridge mocked. */
#include "c3_native_receiver_stream.h"
#include "c3_bt_probe.h"
#include "c3_rx_param_probe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const char *scenario;
static c3_native_receiver_stream_t stream,other;
static c3_bis_acquisition_t acquisition;
static c3_native_discovery_t discovery={.acquisition=&acquisition};
static esp_ble_iso_big_t *big;
static c3_bis_dual_t dual;
static unsigned cancellation_offers;
uint8_t c3_dtm_probe_current_bis(void){return 1u;}
uint8_t c3_dtm_probe_current_copy(void){return 0u;}
void c3_split_radio_accept(uint32_t event,uint16_t counter,uint32_t coarse,
    uint32_t fine,uint8_t bis,uint8_t copy)
{
    assert(event<3u && counter>=10u && counter<=12u && coarse==3u && fine==125u && bis==1u && !copy);
    ++cancellation_offers;
}
static c3_dtm_payload_fn sink;
static void *sink_context;
static unsigned frames,dispatches,prepared,finished,acquired,waits;
static int64_t now=1000;
static bool retired;
static c3_bis_sdu_delivery_t queue[8];
static unsigned producer,consumer;
static int app_context,acl_context;
static bool is(const char *s){return !strcmp(scenario,s);}
static bool paired(void){return is("dual_tail") || is("frozen_clock") || is("pair_error");}
int64_t esp_timer_get_time(void){return now;}
void vTaskDelay(TickType_t ticks){assert(ticks);now+=(int64_t)ticks*1000;++waits;assert(waits<103);}
void c3_bt_probe_time_read(uint32_t *coarse,uint32_t *fine)
{uint64_t hus=is("frozen_clock")?2000u:(uint64_t)now*2u;*coarse=hus/625u;*fine=hus%625u;}
bool c3_native_receiver_owned(void){return !is("foreign");}
bool c3_bis_sdu_task_restart_ready(void){return !is("worker_busy");}
bool c3_bis_acquisition_cancel_owned(c3_bis_acquisition_t *a)
{assert(a==&acquisition);return !is("cancel_error");}
esp_err_t c3_native_receiver_acquire(const c3_native_acquire_t *c,c3_biginfo_t *i,
    c3_bis_plan_t *p,c3_bis_rx_candidate_t *candidate,c3_native_acquire_result_t *out)
{
    (void)i;(void)p;(void)candidate;++acquired;
    assert(c->discovery==&discovery && c->big==&big);
    *out=(c3_native_acquire_result_t){.selection=(is("cancel") || is("cancel_error"))?
        C3_BIS_ACQUISITION_CANCELLED:C3_BIS_ACQUISITION_WAITING};
    return is("acquire")?ESP_FAIL:ESP_OK;
}
static unsigned custom_acquired;
static esp_err_t custom_acquire(const c3_native_acquire_t *c,c3_biginfo_t *i,
    c3_bis_plan_t *p,c3_bis_rx_candidate_t *candidate,c3_native_acquire_result_t *out,void *context)
{
    assert(context==&app_context);++custom_acquired;
    return c3_native_receiver_acquire(c,i,p,candidate,out);
}
esp_err_t c3_native_receiver_prepare_candidate(const c3_biginfo_t *i,c3_bis_plan_t *p,
    c3_bis_rx_candidate_t *c,c3_bis_profile_t *profile,c3_native_profile_result_t *out)
{
    (void)i;(void)p;(void)c;(void)out;
    *profile=(c3_bis_profile_t){.sdu_bytes=100,.sample_rate_hz=48000,.channels=1,
        .timing={.big_sync_delay_us=3000,.presentation_delay_us=40000}};
    return is("profile")?ESP_FAIL:ESP_OK;
}
esp_err_t c3_native_receiver_router_init(c3_bis_packet_router_t *r,uint16_t bytes,
    bool (*admit)(const c3_big_control_packet_t *,void *),void *context)
{(void)r;(void)admit;(void)context;assert(bytes==100);return is("router")?ESP_FAIL:ESP_OK;}
esp_err_t c3_native_receiver_route(c3_bis_packet_router_t *r,uint8_t slot,uint16_t counter,
    uint8_t header,const uint8_t *payload,uint16_t bytes,c3_bis_packet_result_t *out)
{
    (void)r;(void)slot;(void)counter;(void)header;(void)payload;assert(bytes==100);
    *out=(c3_bis_packet_result_t){.kind=C3_BIS_PACKET_AUDIO};
    return is("route_error")?ESP_FAIL:ESP_OK;
}
static bool submit(uint16_t counter,uint64_t anchor,uint8_t copy,const uint8_t *p,uint8_t bytes,void *context)
{
    (void)context;if(is("backpressure"))return false;
    assert(producer<8);c3_bis_sdu_delivery_t *d=&queue[producer++];
    *d=(c3_bis_sdu_delivery_t){.sdu={.valid=true,.counter=counter,.length=bytes,.subevent=copy},.anchor_hus=anchor};
    memcpy(d->sdu.payload,p,bytes);
    assert(c3_bis_timing_references(&stream.profile.timing,anchor,&d->sync_hus,&d->presentation_hus));return true;
}
esp_err_t c3_native_receiver_encoded_init(c3_bis_encoded_t *e,const c3_bis_timing_t *t,uint16_t bytes,c3_bis_dual_t *d)
{
    if(is("encoded"))return ESP_FAIL;
    return c3_bis_encoded_init(e,1,paired()?2:1,bytes,t,8000,d,paired()?NULL:submit,NULL)?ESP_OK:ESP_FAIL;
}
esp_err_t c3_native_receiver_encoded_offer(c3_bis_encoded_t *e,uint16_t counter,
    uint64_t anchor,uint64_t time,const uint8_t *p,uint16_t bytes,c3_bis_encoded_offer_t *out)
{
    if(is("offer_error"))return ESP_FAIL;
    *out=c3_bis_encoded_offer(e,1,counter,anchor,time,0,p,bytes);return ESP_OK;
}
bool c3_bis_rx_sdu_take(c3_bis_sdu_delivery_t *d)
{if(consumer==producer)return false;*d=queue[consumer++];return true;}
esp_err_t c3_native_receiver_encoded_deliver(c3_bis_encoded_t *e,const c3_bis_sdu_delivery_t *d,
    c3_bis_sequence_result_t *sequence,uint16_t *missing)
{
    if(is("delivery_error"))return ESP_FAIL;
    c3_bis_receiver_frame_t view;
    if(!c3_bis_encoded_admit(e,d,&view,sequence,missing))return ESP_FAIL;
    if(*sequence==C3_BIS_SEQUENCE_FORWARD)++dispatches;return ESP_OK;
}
esp_err_t c3_native_receiver_encoded_pair(c3_bis_encoded_t *e,uint64_t time,
    c3_bis_dual_pair_t *pair,c3_bis_receiver_frame_t views[2],bool *available)
{
    if(is("pair_error"))return ESP_FAIL;
    *available=c3_bis_encoded_pair_take(e,time,pair);
    if(*available){assert(c3_bis_dual_view(pair,&e->timing,views));dispatches+=2;}
    return ESP_OK;
}
static bool acl_idle(void *context){assert(context==&acl_context);return true;}
esp_err_t c3_native_receiver_start_rx(const c3_bis_timing_t *t,c3_dtm_payload_fn callback,
    void *context,bool (*idle)(void *),void *acl,c3_native_rx_receipt_t *out)
{
    (void)t;(void)out;assert(idle==acl_idle && idle(acl));sink=callback;sink_context=context;
    return is("open")?ESP_FAIL:ESP_OK;
}
uint32_t c3_native_receiver_timeout_ms(void){return 100;}
bool c3_rx_param_probe_map_fault(void){return false;}
void c3_rx_param_probe_map_fail(void){assert(false);}
uint16_t c3_rx_param_probe_bis_counter(void){return 10;}
bool c3_native_receiver_run(const c3_bis_rx_loop_hooks_t *hooks,void *context,
    int64_t begin,uint32_t seconds,uint32_t period,c3_bis_sdu_task_stats_t *stats,
    void (*final)(void),c3_native_run_receipt_t *out)
{
    (void)stats;assert(begin==now && seconds==0 && period==1 && context==&stream);
    *out=(c3_native_run_receipt_t){.service_rc=is("service")?ESP_FAIL:ESP_OK};
    if(is("run") || is("service"))return false;
    hooks->poll(context);
    uint8_t payload[100]={1};unsigned count=paired()?1u:3u;
    for(unsigned i=0;i<count;i++) {
        uint32_t coarse=is("rejected")?0x10000000u:3u;
        sink(payload,sizeof(payload),i,0,0,0,is("duplicate")?10u:(uint16_t)(10u+i),coarse,125,0,0,sink_context);
    }
    if(is("backpressure") || is("rejected") || is("route_error") || is("offer_error"))
        assert(!cancellation_offers);
    if(is("duplicate") || is("clean"))assert(cancellation_offers==3u);
    if(is("rejected")) {
        assert(!stream.last_audio_us && !stream.audio_packets && stream.rejected_packets==3);
        now+=100000;assert(hooks->stop(context));
        assert(stream.stop_reason==C3_BIS_RX_STOP_SILENCE);
    } else if(is("route_error") || is("offer_error"))assert(hooks->stop(context));
    if(!paired()) {
        hooks->consume(context);
        if(is("budget"))assert(consumer==3);else assert(consumer<=1);
    } else if(is("pair_error"))hooks->consume(context);
    c3_bis_receiver_stopping();retired=true;
    for(unsigned i=0;i<8;i++)final();
    return true;
}
static esp_err_t output(const c3_bis_profile_t *profile,uint8_t channels,void *context)
{assert(context==&app_context && profile->sdu_bytes==100 && channels==(paired()?2:1));++prepared;return is("output")?ESP_FAIL:ESP_OK;}
static void frame(const c3_bis_receiver_frame_t *view,uint8_t channels,void *context)
{
    assert(context==&app_context && view[0].valid && view[0].payload[0]==1);
    assert(dispatches==frames*channels+channels); /* public bridge before hook */
    if(channels==2)assert(!view[1].valid && !view[1].payload);
    ++frames;
}
static bool finish(bool clean,void *context)
{assert(clean && retired && context==&app_context);++finished;return !is("finish");}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];discovery.acl_idle=acl_idle;discovery.context=&acl_context;
    c3_native_stream_config_t config={.discovery=&discovery,.big=&big,.lead_hus=40000,
        .drain_period_ms=1,.prepare_output=output,.finish_output=finish,.frames=frame,.context=&app_context,
        .dual_storage=paired()?&dual:NULL,.delivery_budget=is("budget")?8u:0u};
    if(is("custom_acquire"))config.acquire=custom_acquire;
    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    esp_err_t rc=c3_native_receiver_stream_run(&stream,&config);
    bool clean=is("custom_acquire") || is("reuse") || is("clean") || is("budget") || is("duplicate") || is("dual_tail") || is("cancel") || is("rejected") || is("backpressure");
    if(is("foreign") || is("worker_busy"))assert(rc==ESP_ERR_INVALID_STATE && !acquired && !stream.active);
    else if(clean) {
        assert(rc==ESP_OK && stream.clean && !stream.active);
        if(is("cancel"))assert(!prepared && !finished);else assert(finished==1);
        if(is("backpressure"))assert(!frames && stream.audio_packets==3 && stream.last_audio_us>0 && !stream.rejected_packets);
        if(is("duplicate"))assert(frames==1 && dispatches==1);
        if(is("dual_tail"))assert(frames==1 && dispatches==2 && waits>0);
        if(is("reuse") || is("clean") || is("budget"))assert(frames==3 && dispatches==3);
    } else {
        assert(rc!=ESP_OK && stream.active && !stream.clean);
        unsigned before=acquired;
        assert(c3_native_receiver_stream_run(&other,&config)==ESP_ERR_INVALID_STATE && acquired==before);
        if(is("frozen_clock"))assert(rc==ESP_ERR_TIMEOUT && !finished && waits>=99);
        if(!is("finish"))assert(!finished);
    }
    if(is("reuse")) {
        /* Outer owner acknowledges the confirmed clean receipt, then starts a
         * new session. No failed state is cleared to force this transition. */
        c3_bis_receiver_finish(true);
        assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
        producer=consumer=frames=dispatches=prepared=finished=0;retired=false;
        assert(c3_native_receiver_stream_run(&stream,&config)==ESP_OK);
        assert(stream.clean && !stream.active && frames==3 && dispatches==3 && finished==1);
    }
    if(is("custom_acquire"))assert(custom_acquired==1 && acquired==1);
    printf("native stream %s: PASS\n",scenario);return 0;
}
