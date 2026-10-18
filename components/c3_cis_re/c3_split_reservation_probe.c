#include "c3_split_reservation.h"
#if C3_CIS_RE_SPLIT_RESERVATION_PROBE
#include "c3_radio_callback_probe.h"
#include "c3_activity_guard.h"
#include "c3_rx_owner.h"
#include "c3_rx_param_probe.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>

/* Same raw fields and132-byte backing as the qualified c3_sched no-radio
 * fixture. No exchange-memory/baseband programming, packet handling or RF
 * helper calls. This is a scheduler preflight, not split receive playback. */
extern uint8_t sch_arb_env[];
static DRAM_ATTR _Alignas(4) uint8_t s_nodes[7][132];
typedef struct {
    uint32_t before,after,coarse,fine,result,kind;
} receipt_t;
static DRAM_ATTR receipt_t s_receipts[7];
static DRAM_ATTR atomic_uint s_ready,s_fault;
static bool s_ran;
static uint32_t IRAM_ATTR remove_raw(uintptr_t node)
{
    register uintptr_t a0 __asm__("a0")=node;
    register uintptr_t a1 __asm__("a1")=1u;
    __asm__ volatile("call __real_r_sch_arb_remove" : "+r"(a0),"+r"(a1) : :
        "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return (uint32_t)a0;
}
static void IRAM_ATTR record(uintptr_t node,uint32_t kind)
{
    unsigned index=7;
    for(unsigned i=0;i<7;i++)if(node==(uintptr_t)s_nodes[i]){index=i;break;}
    if(index==7){atomic_store_explicit(&s_fault,1u,memory_order_relaxed);return;}
    receipt_t r={.kind=kind,.before=*(volatile uint32_t *)(sch_arb_env+8u)};
    c3_rx_param_probe_time(&r.coarse,&r.fine);
    if(kind==1u)r.result=remove_raw(node);
    r.after=*(volatile uint32_t *)(sch_arb_env+8u);
    s_receipts[index]=r;
    unsigned prior=atomic_fetch_or_explicit(&s_ready,1u<<index,memory_order_release);
    if(prior&(1u<<index))atomic_store_explicit(&s_fault,1u,memory_order_relaxed);
}
static void IRAM_ATTR started(uintptr_t node){record(node,1u);}
static void IRAM_ATTR canceled(uintptr_t node){record(node,2u);}
static uint32_t insert_raw(uintptr_t node)
{
    register uintptr_t a0 __asm__("a0")=node;
    __asm__ volatile("call __real_r_sch_arb_insert" : "+r"(a0) : :
        "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    return (uint32_t)a0;
}
static void word(uint8_t *p,unsigned offset,uint32_t value){memcpy(p+offset,&value,4u);}
bool c3_split_reservation_probe_run(void)
{
    if(s_ran || xPortInIsrContext() || !c3_rx_owner_idle())return false;
    c3_radio_job_spec_t specs[7];c3_split_plan_t plan;
    if(!c3_radio_callback_probe_retired_specs(specs) ||
       !c3_split_plan_build(specs,100u,2300u,2700u,&plan) || !c3_activity_guard_acquire())return false;
    s_ran=true;
    uint32_t coarse,fine;c3_rx_param_probe_time(&coarse,&fine);
    if(!c3_split_plan_rebase(&plan,(coarse+80u)&0x0fffffffu,fine))return false;
    for(unsigned i=0;i<7u;i++) {
        uint8_t *p=s_nodes[i];memset(p,0,132u);
        word(p,4,plan.window[i].coarse);word(p,8,plan.window[i].fine);
        word(p,16,plan.window[i].duration_hus);
        uint16_t flags=0x2001u;memcpy(p+20,&flags,2u);p[22]=5u;
        word(p,24,(uint32_t)(uintptr_t)started);word(p,32,(uint32_t)(uintptr_t)canceled);
    }
    unsigned accepted=0;
    for(unsigned i=0;i<7u;i++) {
        uint32_t rc=insert_raw((uintptr_t)s_nodes[i]);
        if(rc)break;
        ++accepted;
    }
    /* Keep every object on rejection/timeout; accepted nodes may still be
     * native-owned. Never overwrite, clear scheduler pointers or force free. */
    for(unsigned elapsed=0;elapsed<200u;elapsed+=5u) {
        if(atomic_load_explicit(&s_ready,memory_order_acquire)==127u)break;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    unsigned ready=atomic_load_explicit(&s_ready,memory_order_acquire);
    bool clean=accepted==7u && ready==127u && !atomic_load_explicit(&s_fault,memory_order_relaxed);
    for(unsigned i=0;i<7u;i++)if(ready&(1u<<i)) {
        const receipt_t *r=&s_receipts[i];
        bool owned=r->kind==1u && !r->result && r->before==(uintptr_t)s_nodes[i] && !r->after;
        clean=clean && owned;
        ESP_LOGI("c3_split","slot=%u kind=%" PRIu32 " result=%" PRIu32 " owned=%u planned=%" PRIu32 ",%" PRIu32
            " callback=%" PRIu32 ",%" PRIu32 " duration_hus=%" PRIu32,
            i,r->kind,r->result,owned,plan.window[i].coarse,plan.window[i].fine,r->coarse,r->fine,plan.window[i].duration_hus);
    }
    vTaskDelay(pdMS_TO_TICKS(5));
    if(clean)clean=c3_activity_guard_release(true);
    ESP_LOGI("c3_split","NO-RADIO preflight accepted=%u ready=%02x clean=%u reserved_hus=%" PRIu32
        " envelope_hus=%" PRIu32 " interior_gap_hus=%" PRIu32,
        accepted,ready,clean,plan.reserved_hus,plan.envelope_hus,plan.gap_hus);
    return clean;
}
#endif
