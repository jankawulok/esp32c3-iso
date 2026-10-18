#include "c3_rx_ring_probe.h"
#if C3_CIS_RE_RX_RING_PROBE
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include <inttypes.h>
#include <stdbool.h>
#include <stdatomic.h>

extern uint8_t *p_lld_env;
extern uintptr_t *r_plf_funcs_p;
/* Pinned checker evidence: env+216 consumer, +257 refill gate; EMI1000,
 * ten20-byte descriptors; ready bit15 at+0, pending bit15 at+2,
 * activity tag at+12 bits15:11. Observation only; no native writes/calls
 * in callbacks. Mapping is cached once by a qualified task-side helper. */
static DRAM_ATTR uintptr_t s_base;
typedef struct {
    c3_rx_ring_sample_t before,after;
    uint8_t kind,argument,result;
} record_t;
#define CAPACITY 64u
static DRAM_ATTR record_t s_ring[CAPACITY];
static DRAM_ATTR unsigned s_head,s_tail;
static DRAM_ATTR atomic_uint s_dropped;
static portMUX_TYPE s_mux=portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_checks,s_positive,s_foreign,s_bad,s_frees,s_moves,s_seen,s_refill_disabled;
static bool IRAM_ATTR internal(uintptr_t p,unsigned size)
{ return p>=0x3fc80000u && p<=0x3fce0000u-size; }
void c3_rx_ring_probe_init(void)
{
    uintptr_t p=(uintptr_t)r_plf_funcs_p;
    if(!internal(p,192u) || (p&3u) || r_plf_funcs_p[47]!=0x40000cccu)return;
    register uintptr_t a0 __asm__("a0")=0x1000u;
    register uintptr_t fn __asm__("a5")=r_plf_funcs_p[47];
    __asm__ volatile("jalr a5" : "+r"(a0), "+r"(fn) : :
        "ra","a1","a2","a3","a4","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
    if(internal(a0,200u) && !(a0&1u))s_base=a0;
    ESP_LOGI("c3_rx_ring","passive descriptor probe base=%08" PRIxPTR,s_base);
}
c3_rx_ring_sample_t IRAM_ATTR c3_rx_ring_probe_sample(void)
{
    c3_rx_ring_sample_t s={0};
    uintptr_t env=(uintptr_t)p_lld_env,base=s_base;
    if(!base || !internal(env,258u))return s;
    s.cursor=*(volatile uint8_t *)(env+216u);
    s.refill=*(volatile uint8_t *)(env+257u);
    if(s.cursor>=10u)return s;
    uintptr_t d=base+20u*s.cursor;
    s.head=*(volatile uint16_t *)(d+0u);
    s.status=*(volatile uint16_t *)(d+2u);
    s.tag=*(volatile uint16_t *)(d+12u);
    s.valid=1u;return s;
}
void IRAM_ATTR c3_rx_ring_probe_record(unsigned kind,uintptr_t argument,uintptr_t result,
    c3_rx_ring_sample_t before)
{
    if(!before.valid)return;
    if(kind==0u && !result && !(before.head&0x8000u))return;
    record_t r={.before=before,.after=c3_rx_ring_probe_sample(),
        .kind=(uint8_t)kind,.argument=(uint8_t)argument,.result=(uint8_t)result};
    portENTER_CRITICAL(&s_mux);
    if(s_head-s_tail<CAPACITY)s_ring[s_head++&(CAPACITY-1u)]=r;
    else atomic_fetch_add_explicit(&s_dropped,1u,memory_order_relaxed);
    portEXIT_CRITICAL(&s_mux);
}
void c3_rx_ring_probe_log(void)
{
    for(unsigned i=0;i<CAPACITY;i++) {
        record_t r;
        portENTER_CRITICAL(&s_mux);
        bool have=s_tail!=s_head;
        if(have)r=s_ring[s_tail++&(CAPACITY-1u)];
        portEXIT_CRITICAL(&s_mux);
        if(!have)break;
        if(!r.after.valid){++s_bad;continue;}
        if(r.kind==0u) {
            ++s_checks;
            if(r.argument<32u)s_seen|=1u<<r.argument;
            if(r.result) {
                ++s_positive;
                if(r.after.refill)++s_refill_disabled;
                if(!(r.after.head&0x8000u) || (r.after.status&0x8000u) ||
                   (r.after.tag>>11)!=r.argument || r.before.cursor!=r.after.cursor)++s_bad;
            } else if((r.after.head&0x8000u) && (r.after.tag>>11)!=r.argument)++s_foreign;

        } else {
            ++s_frees;
            if(r.after.cursor==(r.before.cursor+1u)%10u)++s_moves;
            else ++s_bad;
        }
    }
    ESP_LOGI("c3_rx_ring","positive with refill disabled=%" PRIu32,s_refill_disabled);
    ESP_LOGI("c3_rx_ring","checks=%" PRIu32 " positive=%" PRIu32 " foreign=%" PRIu32
        " free=%" PRIu32 " moved=%" PRIu32 " bad=%" PRIu32 " IDs=%08" PRIx32 " dropped=%u",
        s_checks,s_positive,s_foreign,s_frees,s_moves,s_bad,s_seen,
        atomic_load_explicit(&s_dropped,memory_order_relaxed));
}
#endif
