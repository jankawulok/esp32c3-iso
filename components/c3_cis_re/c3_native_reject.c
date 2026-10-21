#include "c3_native_reject.h"
#include "c3_iso_scheduler.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define REJECT_IRAM IRAM_ATTR
#else
#define REJECT_IRAM
#endif
bool REJECT_IRAM c3_native_late_reject_proven(const c3_native_reject_evidence_t *e)
{
    if(!e || e->status!=1u || e->calls!=1u || e->accepted || e->expected_entry!=C3_NATIVE_ROM_INSERT_ENTRY ||
       e->delay>255u || !e->before.table || e->before.table!=e->after.table ||
       !e->before.modules || e->before.modules!=e->after.modules ||
       e->before.time_get!=C3_NATIVE_ROM_CLOCK_ENTRY || e->after.time_get!=C3_NATIVE_ROM_CLOCK_ENTRY ||
       e->before.entry!=e->expected_entry || e->after.entry!=e->expected_entry ||
       e->before.signature!=C3_NATIVE_ROM_INSERT_SIG || e->after.signature!=C3_NATIVE_ROM_INSERT_SIG)
        return false;
    const c3_native_insert_observation_t *b=&e->before,*a=&e->after;
    for(unsigned i=0;i<5u;++i)if(b->env[i] || a->env[i])return false;
    if(b->queue!=a->queue || (b->queue>>16) || (b->queue&255u)>15u ||
       ((b->queue>>8)&255u)!=(b->queue&255u))return false;
    for(unsigned i=0;i<33u;++i)if(b->node[i]!=a->node[i])return false;
    if(b->node[0] || b->node[1]>0x0fffffffu || b->node[2]>624u ||
       b->node[4]<625u || b->node[4]>400000u || (b->node[5]&0xc000u))return false;
    uint64_t reference,after;
    if(!c3_iso_scheduler_native_earliest(b->coarse,b->fine,(uint8_t)e->delay,&reference) ||
       !c3_iso_scheduler_native_earliest(a->coarse,a->fine,(uint8_t)e->delay,&after))return false;
    uint64_t elapsed=after>=reference?after-reference:C3_ISO_SCHED_WRAP-(reference-after);
    uint64_t target=(uint64_t)b->node[1]*625u+b->node[2];
    uint64_t late=reference>=target?reference-target:C3_ISO_SCHED_WRAP-(target-reference);
    return elapsed<=20000u && late>0u && late<=20000u;
}
