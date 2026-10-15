#include "c3_native_receiver_owner.h"
#include "host/ble_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static bool initialize(void *context)
{
    c3_native_receiver_owner_t *o=context;
    return !o->config.initialize || o->config.initialize(o->config.context);
}
static bool prepare(uint32_t session,void *context)
{
    c3_native_receiver_owner_t *o=context;
    o->startup_rc=ESP_ERR_INVALID_STATE;o->startup_stage=C3_NATIVE_SESSION_ARGUMENT;
    o->discovery_status=0;o->stream_rc=ESP_ERR_INVALID_STATE;
    if(o->config.prepare && !o->config.prepare(session,o->config.context))return false;
    o->startup_rc=c3_native_receiver_discovery_begin(&o->config.startup,
        o->config.recover_lost_sync,o->config.acl_idle,o->config.context,
        &o->discovery,&o->startup_stage,&o->discovery_status);
    return o->startup_rc==ESP_OK;
}
static bool run(void *context)
{
    c3_native_receiver_owner_t *o=context;
    if(!o->config.stream)return o->config.run(o->config.context);
    c3_native_stream_config_t config=o->config.stream_config;
    config.discovery=&o->discovery;
    o->stream_rc=c3_native_receiver_stream_run(o->config.stream,&config);
    return o->stream_rc==ESP_OK && o->config.stream->clean;
}
static bool rearm(void *context)
{
    c3_native_receiver_owner_t *o=context;
    return c3_native_receiver_session_rearm(o->config.startup.acquisition,
        o->config.advertising_instance,o->config.acl_idle(o->config.context));
}
static bool complete(uint32_t session,bool clean,void *context)
{
    c3_native_receiver_owner_t *o=context;
    o->path_rc=o->config.path_status?o->config.path_status(o->config.context):ESP_OK;
    o->retire_rc=ESP_ERR_INVALID_STATE;
    if(clean && o->path_rc==ESP_OK) {
        uint8_t reason=o->config.reason?o->config.reason(o->config.context):
            o->config.stream?c3_native_receiver_stream_reason(o->config.stream):0x1fu;
        o->retire_rc=c3_native_receiver_retire(true,reason);
    }
    clean=clean && o->path_rc==ESP_OK && o->retire_rc==ESP_OK;
    bool application_clean=!o->config.complete || o->config.complete(session,clean,o->config.context);
    return clean && application_clean;
}
static void disable(void *context)
{
    c3_native_receiver_owner_t *o=context;
    o->disable_ok=c3_bis_acquisition_disable(o->config.startup.acquisition);
    if(!o->disable_ok)c3_bis_receiver_finish(false);
}
static bool wait_start(void *context)
{
    c3_native_receiver_owner_t *o=context;(void)o;
    for(;;) {
        c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
        if(status.state==C3_BIS_RECEIVER_START_PENDING)return true;
        if(status.state!=C3_BIS_RECEIVER_IDLE)return false;
        TickType_t delay=pdMS_TO_TICKS(20u);vTaskDelay(delay?delay:1u);
    }
}
static void frame(const c3_bis_receiver_frame_t *value,void *context)
{
    c3_native_receiver_owner_t *o=context;
    if(o->config.frame)o->config.frame(value,o->config.context);
}
static void lifecycle(const c3_bis_receiver_status_t *value,void *context)
{
    c3_native_receiver_owner_t *o=context;
    if(o->config.lifecycle)o->config.lifecycle(value,o->config.context);
}
bool c3_native_receiver_owner_start(c3_native_receiver_owner_t *o,
    const c3_native_owner_config_t *c,c3_bis_receiver_start_stage_t *stage)
{
    if(!stage)return false;
    *stage=C3_BIS_START_ARGUMENT;
    if(!o || !c || o->running || (c->run!=NULL)==(c->stream!=NULL) || !c->acl_idle || !c->startup.info || c->startup.client ||
       !c3_bis_acquisition_bindings_valid(c->startup.acquisition) || c->advertising_instance!=0u ||
       c->startup.own_addr_type>BLE_OWN_ADDR_RPA_RANDOM_DEFAULT || c->startup.host_wait_ms>3000u ||
       c->mode<C3_BIS_OWNER_AUTOMATIC || c->mode>C3_BIS_OWNER_CONTROLLED ||
       xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    if(c->stream) {
        c3_native_stream_config_t config=c->stream_config;
        /* Reject competing discovery binding before any initialization/scan. */
        if(config.discovery || c->stream->active)return false;
        config.discovery=&o->discovery;
        if(!c3_native_receiver_stream_config_valid(&config))return false;
    }
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    *stage=C3_BIS_START_STATE;
    if(status.state!=C3_BIS_RECEIVER_IDLE)return false;
    *o=(c3_native_receiver_owner_t){.config=*c,.running=true,.disable_ok=true,
        .startup_stage=C3_NATIVE_SESSION_ARGUMENT,.startup_rc=ESP_ERR_INVALID_STATE,
        .stream_rc=ESP_ERR_INVALID_STATE,
        .retire_rc=ESP_ERR_INVALID_STATE};
    const c3_bis_receiver_owner_ops_t ops={prepare,run,rearm,complete,disable};
    const c3_bis_receiver_start_t start={.ops=&ops,.context=o,.initialize=initialize,
        .frame=frame,.lifecycle=lifecycle,.mode=c->mode,.max_sessions=c->max_sessions,
        .wait_start=c->mode==C3_BIS_OWNER_CONTROLLED?wait_start:NULL};
    bool clean=c3_bis_receiver_start(&start,stage);
    o->running=false;
    if(clean && !o->disable_ok){*stage=C3_BIS_START_SERVICE;return false;}
    return clean;
}
