/* Production native owner + real ISO headers; radio/OS boundaries mocked. */
#include "c3_native_receiver_owner.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_native_receiver_owner_t owner;
static c3_native_receiver_stream_t stream;
static c3_bis_acquisition_t acquisition;
static esp_ble_iso_init_info_t info;
static esp_ble_iso_big_t *big;
static struct {
    const char *scenario;
    unsigned init,prepare,discover,run,retire,complete,disable,rearm,waits,life;
    int stream_context;
} test;
static void gap(esp_ble_iso_gap_app_event_t *event){(void)event;}
static bool is(const char *name){return strcmp(test.scenario,name)==0;}
int xPortInIsrContext(void){return is("isr");}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return &test;}
void vTaskDelay(TickType_t ticks)
{
    assert(is("controlled") && ticks==20 && test.run==1 && test.disable==1);
    ++test.waits;assert(c3_bis_receiver_request_start());
}
bool c3_bis_acquisition_bindings_valid(const c3_bis_acquisition_t *a)
{return a==&acquisition;}
bool c3_bis_acquisition_disable(c3_bis_acquisition_t *a)
{assert(a==&acquisition);++test.disable;return !is("disable");}
esp_err_t c3_native_receiver_discovery_begin(const c3_native_session_start_t *s,
    bool recover,bool (*idle)(void *),void *context,c3_native_discovery_t *out,
    c3_native_session_stage_t *stage,int *status)
{
    assert(s->acquisition==&acquisition && s->info->gap_cb==gap && !recover && context==&test && idle(context));
    assert(out==&owner.discovery && test.prepare==++test.discover);
    *out=(c3_native_discovery_t){.acquisition=s->acquisition,.acl_idle=idle,.context=context};
    *stage=C3_NATIVE_SESSION_READY;*status=0;
    return is("discovery")?ESP_FAIL:ESP_OK;
}
bool c3_native_receiver_session_rearm(c3_bis_acquisition_t *a,uint8_t instance,bool idle)
{assert(a==&acquisition && !instance && idle);++test.rearm;return !is("rearm");}
esp_err_t c3_native_receiver_stream_run(c3_native_receiver_stream_t *s,const c3_native_stream_config_t *c)
{
    assert(s==&stream && c->discovery==&owner.discovery && c->big==&big);
    assert(c->context==&test.stream_context && c->drain_period_ms==1);
    assert(owner.config.stream_config.discovery==NULL);
    ++test.run;c3_bis_receiver_receiving();
    if(is("controlled") && test.run==1)assert(c3_bis_receiver_request_stop());
    s->clean=!is("unclean") && !is("stream");s->active=!s->clean;
    return is("stream")?ESP_FAIL:ESP_OK;
}
uint8_t c3_native_receiver_stream_reason(const c3_native_receiver_stream_t *s)
{assert(s==&stream);return 0x13;}
esp_err_t c3_native_receiver_retire(bool clean,uint8_t reason)
{
    c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
    assert(clean && status.state==C3_BIS_RECEIVER_IDLE);
    assert(reason==(is("reason")?0x2e:is("custom")?0x1f:0x13));
    assert(test.retire==test.complete);++test.retire;
    return is("detach")?ESP_FAIL:ESP_OK;
}
static bool initialize(void *context)
{assert(context==&test);++test.init;info.gap_cb=gap;return !is("initialize");}
static bool prepare(uint32_t session,void *context)
{
    assert(context==&test && session==++test.prepare);
    assert(owner.stream_rc==ESP_ERR_INVALID_STATE);
    return !is("prepare");
}
static bool idle(void *context){assert(context==&test);return true;}
static esp_err_t path(void *context)
{assert(context==&test);return is("path")?ESP_FAIL:ESP_OK;}
static uint8_t reason(void *context){assert(context==&test);return 0x2e;}
static void lifecycle(const c3_bis_receiver_status_t *s,void *context)
{assert(s && context==&test);++test.life;}
static bool complete(uint32_t session,bool clean,void *context)
{
    assert(context==&test && session==++test.complete);
    bool failed=is("prepare") || is("discovery") || is("path") || is("detach") || is("stream") || is("unclean");
    assert(clean==!failed);
    /* Native detach must precede application completion; failed path/run must
     * not attempt it. A permissive app cannot turn failed native receipt clean. */
    assert(test.retire==(is("path") || is("prepare") || is("discovery") || is("stream") || is("unclean")?0u:test.complete));
    return !is("application");
}
static bool custom(void *context){assert(context==&test);++test.run;c3_bis_receiver_receiving();return true;}
static void rejected(c3_native_owner_config_t *c)
{
    unsigned char before[sizeof(owner)];memcpy(before,&owner,sizeof(owner));
    c3_bis_receiver_start_stage_t stage;
    assert(!c3_native_receiver_owner_start(&owner,c,&stage));
    assert(stage==C3_BIS_START_ARGUMENT && !memcmp(&owner,before,sizeof(owner)));
    assert(!test.init && !test.discover);
}
int main(int argc,char **argv)
{
    assert(argc==2);test.scenario=argv[1];
    c3_native_owner_config_t c={.startup={.info=&info,.acquisition=&acquisition},
        .stream=&stream,.stream_config={.big=&big,.lead_hus=40000,.drain_period_ms=1,.context=&test.stream_context},
        .acl_idle=idle,.initialize=initialize,.prepare=prepare,.complete=complete,
        .path_status=path,.lifecycle=lifecycle,.context=&test,
        .mode=is("controlled")?C3_BIS_OWNER_CONTROLLED:C3_BIS_OWNER_AUTOMATIC,
        .max_sessions=(is("clean") || is("controlled") || is("rearm"))?2u:1u};
    if(is("admission")) {
        c.run=custom;rejected(&c);c.run=NULL;
        c.stream=NULL;rejected(&c);c.stream=&stream;
        c.stream_config.discovery=&owner.discovery;rejected(&c);c.stream_config.discovery=NULL;
        stream.active=true;rejected(&c);stream.active=false;
        c.stream_config.big=NULL;rejected(&c);c.stream_config.big=&big;
        c.stream_config.drain_period_ms=0;rejected(&c);c.stream_config.drain_period_ms=1;
        c.stream_config.delivery_budget=9;rejected(&c);c.stream_config.delivery_budget=0;
        c.stream_config.lead_hus=1000001;rejected(&c);c.stream_config.lead_hus=40000;
        c.stream_config.selection_timeout_ms=10001;rejected(&c);
        puts("native owner admission: PASS");return 0;
    }
    if(is("isr")){rejected(&c);return 0;}
    if(is("custom")){c.stream=NULL;c.run=custom;}
    if(is("reason"))c.reason=reason;
    c3_bis_receiver_start_stage_t stage;
    bool result=c3_native_receiver_owner_start(&owner,&c,&stage);
    bool expected=is("clean") || is("controlled") || is("reason") || is("custom");
    assert(result==expected && !owner.running);
    if(is("custom"))assert(test.run==1 && owner.stream_rc==ESP_ERR_INVALID_STATE);
    if(is("initialize"))assert(test.init==1 && !test.prepare && !test.run && !test.retire);
    else {
        assert(test.init==1 && test.prepare && test.disable);
        if(is("prepare") || is("discovery"))assert(!test.run && !test.retire);
        if(is("stream") || is("unclean"))assert(stream.active && !test.retire);
        if(is("path"))assert(owner.path_rc==ESP_FAIL && !test.retire);
        if(is("detach"))assert(owner.retire_rc==ESP_FAIL && test.retire==1);
        if(is("disable"))assert(!owner.disable_ok);
        if(is("controlled"))assert(test.waits==1 && test.run==2 && test.rearm==1);
        if(is("clean"))assert(test.run==2 && test.retire==2 && test.rearm==1 && test.life);
        if(!expected) {
            c3_bis_receiver_status_t status;c3_bis_receiver_get_status(&status);
            assert(status.state==C3_BIS_RECEIVER_FAILED && !c3_bis_receiver_request_start());
        }
    }
    printf("native owner %s: PASS\n",test.scenario);return 0;
}
