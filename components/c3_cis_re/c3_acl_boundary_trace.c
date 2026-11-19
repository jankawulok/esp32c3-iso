#include "c3_acl_boundary_trace.h"
#include "c3_rx_param_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <inttypes.h>
/* Last64 ACL transitions, frozen under the same short lock before task logging.
 * Overwrites are counted; no earlier records are claimed retained. */
extern uint8_t sch_arb_env[],sch_prog_env[];
typedef struct {
    uint32_t kind,coarse,fine,a,b,c,active,queue,mode,status;
    uint32_t bis_start_c,bis_start_f,bis_end_c,bis_end_f,bis_object,bis_end_object;
    uint32_t scheduled_c,scheduled_f,duration;
} boundary_t;
static DRAM_ATTR boundary_t ring[64];
static DRAM_ATTR uint32_t count,start_c,start_f,end_c,end_f,last_object,last_end_object;
static DRAM_ATTR bool frozen;
static DRAM_ATTR portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
void IRAM_ATTR c3_acl_boundary_bis(uint32_t kind,uintptr_t object)
{
    portENTER_CRITICAL_SAFE(&mux);
    if(!frozen) {
        uint32_t c,f;c3_rx_param_probe_time(&c,&f);
        if(kind==1u){start_c=c;start_f=f;last_object=object;}
        else {end_c=c;end_f=f;last_end_object=object;}
    }
    portEXIT_CRITICAL_SAFE(&mux);
}
void IRAM_ATTR c3_acl_boundary_record(uint32_t kind,uintptr_t a,uintptr_t b,uintptr_t c)
{
    portENTER_CRITICAL_SAFE(&mux);
    if(!frozen) {
        boundary_t *r=&ring[count++%64u];r->kind=kind;
        c3_rx_param_probe_time(&r->coarse,&r->fine);r->a=a;r->b=b;r->c=c;
        r->active=*(volatile uint32_t *)(sch_arb_env+8u);
        r->queue=*(volatile uint8_t *)(sch_prog_env+256u)|
            ((uint32_t)*(volatile uint8_t *)(sch_prog_env+257u)<<8)|
            ((uint32_t)*(volatile uint8_t *)(sch_prog_env+258u)<<16);
        r->mode=*(volatile uint32_t *)0x60031000u;
        r->status=*(volatile uint32_t *)0x60031060u;
        r->bis_start_c=start_c;r->bis_start_f=start_f;
        r->bis_end_c=end_c;r->bis_end_f=end_f;r->bis_object=last_object;
        r->bis_end_object=last_end_object;
        r->scheduled_c=r->scheduled_f=r->duration=0u;
        if((kind==1u || kind==2u) && a>=0x3fc80000u && a<=0x3fce0000u-20u && !(a&3u)) {
            /* Existing ACL constructor/start proof: env+4/+8/+16. */
            r->scheduled_c=*(volatile uint32_t *)(a+4u);
            r->scheduled_f=*(volatile uint32_t *)(a+8u);
            r->duration=*(volatile uint32_t *)(a+16u);
        }
    }
    portEXIT_CRITICAL_SAFE(&mux);
}
void c3_acl_boundary_drain(void)
{
    portENTER_CRITICAL(&mux);
    if(frozen){portEXIT_CRITICAL(&mux);return;}
    frozen=true;uint32_t n=count;portEXIT_CRITICAL(&mux);
    ESP_LOGI("c3_acl_boundary","total=%" PRIu32 " overwritten=%" PRIu32,n,n>64u?n-64u:0u);
    for(uint32_t i=n>64u?n-64u:0u;i<n;++i) {
        const boundary_t *r=&ring[i%64u];
        ESP_LOGI("c3_acl_boundary","seq=%" PRIu32 " kind=%" PRIu32 " clock=%" PRIu32 ",%" PRIu32
            " args=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 " active=%08" PRIx32 " queue=%06" PRIx32,
            i,r->kind,r->coarse,r->fine,r->a,r->b,r->c,r->active,r->queue);
        ESP_LOGI("c3_acl_boundary","seq=%" PRIu32 " mode=%08" PRIx32 " status=%08" PRIx32
            " last_BIS=%08" PRIx32 " start=%" PRIu32 ",%" PRIu32 " end=%" PRIu32 ",%" PRIu32,
            i,r->mode,r->status,r->bis_object,r->bis_start_c,r->bis_start_f,r->bis_end_c,r->bis_end_f);
        ESP_LOGI("c3_acl_boundary","seq=%" PRIu32 " BIS_end_object=%08" PRIx32
            " ACL_schedule=%" PRIu32 ",%" PRIu32 " duration_hus=%" PRIu32,
            i,r->bis_end_object,r->scheduled_c,r->scheduled_f,r->duration);
    }
}
