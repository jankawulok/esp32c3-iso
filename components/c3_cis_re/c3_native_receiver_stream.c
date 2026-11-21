#include "c3_native_receiver_stream.h"
#include "c3_bt_probe.h"
#include "c3_split_radio.h"
#include "c3_dtm_probe.h"
#include "c3_rx_param_probe.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
/* Existing final-consume API has no context argument. One controller/owner;
 * retain this fixed pointer on failure rather than replacing live ownership. */
static c3_native_receiver_stream_t *active_stream;
static void fail(c3_native_receiver_stream_t *s,esp_err_t rc)
{
    if(s->error==ESP_OK)s->error=rc;
    (void)c3_bis_receiver_request_retire();
}
static bool admit_map(const c3_big_control_packet_t *p,void *context)
{
    c3_native_receiver_stream_t *s=context;
    return !s->config.admit_map || s->config.admit_map(p,s->config.context);
}
static void packet(const uint8_t *payload,unsigned bytes,uint32_t event,
    uint32_t coarse,uint32_t fine,uint8_t header,uint16_t counter,
    uint32_t anchor_coarse,uint32_t anchor_fine,uint16_t uncertainty,uint8_t slot,void *context)
{
    (void)event;(void)coarse;(void)fine;(void)uncertainty;
    c3_native_receiver_stream_t *s=context;
    c3_bis_packet_result_t routed;
    esp_err_t rc=bytes<=255u?c3_native_receiver_route(&s->router,slot,counter,header,payload,(uint16_t)bytes,&routed):ESP_ERR_INVALID_ARG;
    if(rc!=ESP_OK){fail(s,rc);return;}
    if(routed.kind!=C3_BIS_PACKET_AUDIO) {
        if(routed.control_decoded && s->config.control)s->config.control(&routed,counter,s->config.context);
        else if(routed.kind==C3_BIS_PACKET_REJECTED)++s->rejected_packets;
        return;
    }
    uint32_t c,f;c3_bt_probe_time_read(&c,&f);
    c3_bis_encoded_offer_t offered;
    rc=c3_native_receiver_encoded_offer(&s->encoded,counter,(uint64_t)anchor_coarse*625u+anchor_fine,
        (uint64_t)c*625u+f,payload,(uint16_t)bytes,&offered);
    if(rc!=ESP_OK){fail(s,rc);return;}
    /* Invalid encoded metadata is not source activity. Valid duplicates/late
     * copies and local backpressure still prove that the source is present. */
    if(offered==C3_BIS_ENCODED_REJECTED){++s->rejected_packets;return;}
#if C3_CIS_RE_SPLIT_CANCEL_COPIES
    /* This stream admits unencrypted BIGInfo only. Offer acceptance follows
     * CRC-qualified capture, router shape/identity checks and SDU retention.
     * Backpressure/rejected/late offers cannot authorize dropping RF copies. */
    if(offered==C3_BIS_ENCODED_ACCEPTED || offered==C3_BIS_ENCODED_DUPLICATE)
        c3_split_radio_accept(event,counter,anchor_coarse,anchor_fine,
            c3_dtm_probe_current_bis(),c3_dtm_probe_current_copy());
#endif
    ++s->audio_packets;s->last_audio_us=esp_timer_get_time();
}
static void consume(void *context)
{
    c3_native_receiver_stream_t *s=context;
    unsigned budget=s->config.delivery_budget?s->config.delivery_budget:s->encoded.channels==2u?4u:1u;
    for(unsigned i=0;i<budget;i++) {
        if(s->config.can_deliver && !s->config.can_deliver(s->config.context)) {
            ++s->delivery_backpressure;
            return;
        }
        if(s->encoded.channels==2u) {
            uint32_t c,f;c3_bt_probe_time_read(&c,&f);bool available=false;
            esp_err_t rc=c3_native_receiver_encoded_pair(&s->encoded,(uint64_t)c*625u+f,
                &s->scratch.pair,s->views,&available);
            if(rc!=ESP_OK){fail(s,rc);return;}
            if(!available)return;
        } else {
            if(!c3_bis_rx_sdu_take(&s->scratch.single))return;
            c3_bis_sequence_result_t sequence;uint16_t missing;
            esp_err_t rc=c3_native_receiver_encoded_deliver(&s->encoded,&s->scratch.single,&sequence,&missing);
            if(rc!=ESP_OK){fail(s,rc);return;}
            if(sequence!=C3_BIS_SEQUENCE_FORWARD)continue;
            if(!c3_bis_sdu_view(&s->scratch.single,&s->views[0])){fail(s,ESP_ERR_INVALID_STATE);return;}
        }
        s->delivered_sdus+=s->encoded.channels;
        if(s->config.frames)s->config.frames(s->views,s->encoded.channels,s->config.context);
    }
}
static void poll(void *context)
{
    c3_native_receiver_stream_t *s=context;
    if(s->config.poll)s->config.poll(s->config.context);
}
static void final_consume(void)
{ if(active_stream)consume(active_stream); }
static bool stop(void *context)
{
    c3_native_receiver_stream_t *s=context;
    const c3_bis_rx_policy_input_t input={.application_stop=c3_bis_receiver_stop_requested(),
        .terminated=s->router.terminated,.map_fault=c3_rx_param_probe_map_fault(),
        .begin_us=s->begin_us,.now_us=esp_timer_get_time(),.last_audio_us=s->last_audio_us,
        .silence_ms=c3_native_receiver_timeout_ms()};
    c3_bis_rx_supervision_t supervised=c3_bis_rx_supervise(&input,&s->router.watch,c3_rx_param_probe_bis_counter());
    if(supervised.control_fault)c3_rx_param_probe_map_fail();
    s->stop_reason=supervised.reason;
    return s->error!=ESP_OK || s->stop_reason!=C3_BIS_RX_CONTINUE;
}
static esp_err_t retained(c3_native_receiver_stream_t *s,esp_err_t rc)
{ if(s->error==ESP_OK)s->error=rc;return s->error; }
esp_err_t c3_native_receiver_stream_run(c3_native_receiver_stream_t *s,const c3_native_stream_config_t *c)
{
    if(!s || !c3_native_receiver_stream_config_valid(c))return ESP_ERR_INVALID_ARG;
    if(active_stream || s->active || !c3_native_receiver_owned())return ESP_ERR_INVALID_STATE;
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_ACQUIRING || !c3_bis_sdu_task_restart_ready())return ESP_ERR_INVALID_STATE;
    *s=(c3_native_receiver_stream_t){.config=*c,.active=true,.stage=C3_NATIVE_STREAM_ACQUIRE};
    active_stream=s;
    const c3_native_acquire_t acquisition={.discovery=c->discovery,.big=c->big,
        .timeout_ms=c->selection_timeout_ms,.lead_hus=c->lead_hus};
    esp_err_t rc=c->acquire?c->acquire(&acquisition,&s->info,&s->plan,&s->candidate,
        &s->acquisition,c->context):c3_native_receiver_acquire(&acquisition,
        &s->info,&s->plan,&s->candidate,&s->acquisition);
    if(s->acquisition.selection==C3_BIS_ACQUISITION_CANCELLED) {
        s->stage=C3_NATIVE_STREAM_CANCELLED;
        if(!c3_bis_acquisition_cancel_owned(c->discovery->acquisition))return retained(s,ESP_ERR_INVALID_STATE);
        s->clean=true;s->active=false;active_stream=NULL;return ESP_OK;
    }
    if(rc!=ESP_OK)return retained(s,rc);
    s->stage=C3_NATIVE_STREAM_PROFILE;
    rc=c3_native_receiver_prepare_candidate(&s->info,&s->plan,&s->candidate,&s->profile,&s->preparation);
    if(rc!=ESP_OK)return retained(s,rc);
    s->stage=C3_NATIVE_STREAM_ROUTING;
    rc=c3_native_receiver_router_init(&s->router,s->profile.sdu_bytes,admit_map,s);
    if(rc!=ESP_OK)return retained(s,rc);
    rc=c3_native_receiver_encoded_init(&s->encoded,&s->profile.timing,s->profile.sdu_bytes,c->dual_storage);
    if(rc!=ESP_OK)return retained(s,rc);
    s->stage=C3_NATIVE_STREAM_OUTPUT;
    if(c->prepare_output && (rc=c->prepare_output(&s->profile,s->encoded.channels,c->context))!=ESP_OK)
        return retained(s,rc);
    s->stage=C3_NATIVE_STREAM_OPEN;
    rc=c3_native_receiver_start_rx(&s->profile.timing,packet,s,c->discovery->acl_idle,c->discovery->context,&s->opened);
    if(rc!=ESP_OK)return retained(s,rc);
    c3_bis_receiver_receiving();s->begin_us=esp_timer_get_time();s->stage=C3_NATIVE_STREAM_RUNNING;
    const c3_bis_rx_loop_hooks_t hooks={.poll=poll,.consume=consume,.stop=stop};
    bool clean=c3_native_receiver_run(&hooks,s,s->begin_us,c->run_seconds,c->drain_period_ms,
        &s->sdu_stats,final_consume,&s->run);
    if(!clean)return retained(s,s->run.service_rc!=ESP_OK?s->run.service_rc:ESP_ERR_INVALID_STATE);
    if(s->error!=ESP_OK)return s->error;
    /* No more packet offers after confirmed retirement. Drain only queued valid
     * dual copies through their deadlines, not unlimited future PLC intervals. */
    s->stage=C3_NATIVE_STREAM_DRAIN;
    int64_t deadline=esp_timer_get_time()+100000;
    while(c3_bis_encoded_dual_pending(&s->encoded)) {
        consume(s);
        if(s->error!=ESP_OK)return s->error;
        if(esp_timer_get_time()>=deadline)return retained(s,ESP_ERR_TIMEOUT);
        TickType_t delay=pdMS_TO_TICKS(1u);vTaskDelay(delay?delay:1u);
    }
    s->stage=C3_NATIVE_STREAM_FINISH;
    if(c->finish_output && !c->finish_output(true,c->context))return retained(s,ESP_ERR_INVALID_STATE);
    s->clean=true;s->active=false;s->stage=C3_NATIVE_STREAM_CLEAN;active_stream=NULL;
    return ESP_OK;
}
uint8_t c3_native_receiver_stream_reason(const c3_native_receiver_stream_t *s)
{
    if(!s)return 0x1fu;
    if(s->router.terminated)return s->router.termination.reason;
    return s->stop_reason==C3_BIS_RX_STOP_SILENCE?0x08u:0x1fu;
}
