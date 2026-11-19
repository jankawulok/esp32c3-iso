#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdio.h>
/* Independent reference transcription of the original conflict routine's
 * signed divisions/branch arithmetic, cross-checked with sch_arb.o instructions.
 * Production helper uses interval geometry instead. No native calls or RF. */
static unsigned instruction_reference(const c3_iso_sched_request_t *a,const c3_iso_sched_request_t *b)
{
    int32_t ac=(int32_t)(a->start_hus/625u),bc=(int32_t)(b->start_hus/625u);
    int32_t af=(int32_t)(a->start_hus%625u),bf=(int32_t)(b->start_hus%625u);
    int32_t ad=(int32_t)a->duration_hus,bd=(int32_t)b->duration_hus;
    int32_t dc=(bc-ac)&0x0fffffff;
    if(dc<=0x08000000 && (dc || af<bf)) {
        int32_t span=af+ad-bf;
        if(span>0 && (span-1)/-625+dc<1) {
            span-=bd;
            return span>0 && (span-1)/-625+dc<1?2u:1u;
        }
        return 0;
    }
    dc=-((ac-bc)&0x0fffffff);
    int32_t span=bf+bd-af;
    if(span>0 && (span-1)/625+dc>=0) {
        span=af+ad-bf-bd;
        if(span>0)return 4;
        return span/-625+dc<0?4u:3u;
    }
    return 5;
}
static void relation(uint64_t as,uint32_t ad,uint64_t bs,uint32_t bd,unsigned expected)
{
    c3_iso_sched_request_t a={.start_hus=as,.duration_hus=ad};
    c3_iso_sched_request_t b={.start_hus=bs,.duration_hus=bd};
    c3_iso_native_relation_t got=C3_ISO_REL_AFTER;
    assert(c3_iso_scheduler_native_conflict(&a,&b,&got));
    assert((unsigned)got==expected);
    assert((unsigned)got==instruction_reference(&a,&b));
}
int main(void)
{
    relation(10000,1000,11000,1000,0); /* Touching end/start is not overlap. */
    relation(10000,1001,11000,1000,1);
    relation(10000,2000,11000,1000,1); /* Equal ends. */
    relation(10000,2001,11000,1000,2);
    relation(11000,1000,10000,2000,3);
    relation(10000,1000,10000,1000,3); /* Identical intervals. */
    relation(11000,1001,10000,2000,4);
    relation(11000,1000,10000,1000,5);
    relation(C3_ISO_SCHED_WRAP-1000,2000,0,1000,1);
    const uint32_t duration[]={625,1198,3000,400000};
    unsigned count=0;
    for(unsigned wrap=0;wrap<2u;++wrap)for(unsigned fine=0;fine<625u;++fine)
    for(int coarse=-3;coarse<=3;++coarse)for(unsigned bf=0;bf<625u;bf+=312u)
    for(unsigned ai=0;ai<4u;++ai)for(unsigned bi=0;bi<4u;++bi) {
        uint64_t base=wrap?C3_ISO_SCHED_WRAP-1250u:62500u;
        c3_iso_sched_request_t a={.start_hus=base+fine,.duration_hus=duration[ai]};
        int64_t raw=(int64_t)base+coarse*625+bf;
        c3_iso_sched_request_t b={.start_hus=(uint64_t)(raw+(int64_t)C3_ISO_SCHED_WRAP)%C3_ISO_SCHED_WRAP,
            .duration_hus=duration[bi]};
        c3_iso_native_relation_t got;
        assert(c3_iso_scheduler_native_conflict(&a,&b,&got));
        assert((unsigned)got==instruction_reference(&a,&b));++count;
    }
    c3_iso_sched_request_t a={.duration_hus=625},b={.start_hus=C3_ISO_SCHED_WRAP/2u,.duration_hus=625};
    c3_iso_native_relation_t got=C3_ISO_REL_CONTAINS;
    assert(!c3_iso_scheduler_native_conflict(&a,&b,&got) && got==C3_ISO_REL_CONTAINS);
    b.start_hus=0;b.duration_hus=624;
    assert(!c3_iso_scheduler_native_conflict(&a,&b,&got) && got==C3_ISO_REL_CONTAINS);
    assert(!c3_iso_scheduler_native_conflict(NULL,&b,&got));
    /* Explicit native branch table; these actions are not whole-list admission. */
    static const struct {
        unsigned relation,candidate,existing,active,mode,action;
    } cases[]={
        {0,0,255,1,0,C3_ISO_PAIR_STOP_BEFORE},
        {5,0,255,1,3,C3_ISO_PAIR_WALK_AFTER},
        {1,128,127,0,0,C3_ISO_PAIR_DISPLACE_STOP},
        {2,128,127,0,0,C3_ISO_PAIR_DISPLACE_WALK},
        {3,128,127,0,3,C3_ISO_PAIR_DISPLACE_STOP},
        {4,128,127,0,3,C3_ISO_PAIR_DISPLACE_WALK},
        {1,128,128,0,0,C3_ISO_PAIR_REFUSE},
        {2,0,255,0,0,C3_ISO_PAIR_REFUSE},
        {1,255,0,1,0,C3_ISO_PAIR_REFUSE},
        {2,255,0,1,0,C3_ISO_PAIR_REFUSE},
        {3,255,0,1,0,C3_ISO_PAIR_ACTIVE_STOP},
        {4,255,0,1,0,C3_ISO_PAIR_ACTIVE_WALK},
        {3,255,255,1,0,C3_ISO_PAIR_REFUSE},
        {4,255,255,1,0,C3_ISO_PAIR_REFUSE},
        {3,255,0,1,1,C3_ISO_PAIR_SHIFT},
        {1,0,255,0,2,C3_ISO_PAIR_SHIFT},
        {4,128,128,0,3,C3_ISO_PAIR_SHIFT}
    };
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        c3_iso_native_pair_action_t action;
        assert(c3_iso_scheduler_native_pair_action((c3_iso_native_relation_t)cases[i].relation,
            (uint8_t)cases[i].candidate,(uint8_t)cases[i].existing,cases[i].active!=0,
            (uint8_t)cases[i].mode,&action));
        assert((unsigned)action==cases[i].action);
    }
    c3_iso_native_pair_action_t action=C3_ISO_PAIR_REFUSE;
    assert(!c3_iso_scheduler_native_pair_action((c3_iso_native_relation_t)6,1,0,false,0,&action));
    assert(action==C3_ISO_PAIR_REFUSE);
    assert(!c3_iso_scheduler_native_pair_action(C3_ISO_REL_CONTAINED,1,0,false,4,&action));
    assert(action==C3_ISO_PAIR_REFUSE);
    printf("native conflict relation: PASS (%u differential cases)\n",count);
}
