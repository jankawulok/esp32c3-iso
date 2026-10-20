#include "c3_coex_calendar.h"
#include "c3_acl_bis_gap.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void time_at(uint32_t c,uint32_t f,int32_t add,uint32_t *oc,uint32_t *of)
{
    const int64_t wrap=INT64_C(0x10000000)*625;
    int64_t t=((int64_t)c*625+f+add+wrap)%wrap;
    *oc=(uint32_t)(t/625);*of=(uint32_t)(t%625);
}
static c3_coex_calendar_snapshot_t fixture(uint32_t c,uint32_t f)
{
    c3_radio_job_spec_t specs[7]={0};
    for(unsigned i=0;i<7u;i++) {
        time_at(c,f,(int32_t)i*2396,&specs[i].coarse,&specs[i].fine);
        specs[i].activity=(uint8_t)(i?i+2u:1u);specs[i].subevent=(uint8_t)i;
        specs[i].bis_index=i<6u?(uint8_t)(i/3u+1u):0u;
        specs[i].copy_index=i<6u?(uint8_t)(i%3u):0u;
        specs[i].payload_count=0x123456789u;specs[i].payload_count_valid=true;
        specs[i].bis_counter=0x6789;
    }
    c3_coex_calendar_snapshot_t s={.generation=42,.payload_count=0x123456789u,
        .bis_counter=0x6789,.captured_coarse=c,.captured_fine=f};
    assert(c3_split_plan_build(specs,0,2300,2700,&s.plan));return s;
}
static c3_coex_fit_t query(const c3_coex_calendar_t *p,int32_t off,uint32_t duration)
{
    uint32_t c,f;time_at(p->base_coarse,p->base_fine,off,&c,&f);
    return c3_coex_calendar_query(p,p->generation,p->payload_count,c,f,duration,0u);
}
static void run(uint32_t c,uint32_t f)
{
    c3_coex_calendar_snapshot_t s=fixture(c,f);c3_coex_calendar_t p;
    assert(c3_coex_calendar_build(&s,0,0,&p));
    assert(p.count==7u && p.total_free_hus==3500u && p.largest_free_hus==2924u);
    assert(query(&p,2300,96)==C3_COEX_FIT);
    assert(query(&p,2299,96)==C3_COEX_CONFLICT && query(&p,2300,97)==C3_COEX_CONFLICT);
    assert(query(&p,17076,2000)==C3_COEX_FIT);
    assert(query(&p,19999,1)==C3_COEX_FIT && query(&p,19999,2)==C3_COEX_OUTSIDE);
    assert(query(&p,-1,1)==C3_COEX_OUTSIDE && query(&p,20000,1)==C3_COEX_OUTSIDE);
    assert(c3_coex_calendar_query(&p,41,s.payload_count,c,f,1,0)==C3_COEX_STALE);
    assert(c3_coex_calendar_query(&p,42,s.payload_count+65536u,c,f,1,0)==C3_COEX_STALE);
    s.canceled_mask=0x24u;assert(c3_coex_calendar_build(&s,0,0,&p));
    assert(p.total_free_hus==8100u && p.largest_free_hus==2924u);
    assert(query(&p,4696,2492)==C3_COEX_FIT);
    assert(c3_coex_calendar_build(&s,1862,0,&p));
    assert(p.total_free_hus==2322u && p.largest_free_hus==1062u);
    assert(query(&p,17076,1062)==C3_COEX_FIT);
    assert(query(&p,17076,1063)==C3_COEX_CONFLICT);
    assert(query(&p,4696,630)==C3_COEX_FIT && query(&p,4696,631)==C3_COEX_CONFLICT);
    assert(query(&p,17076,2000)==C3_COEX_CONFLICT);
    assert(c3_coex_calendar_build(&s,1862,200,&p));
    assert(p.total_free_hus==1722u && p.largest_free_hus==862u);
    s.canceled_mask=0x36u;assert(c3_coex_calendar_build(&s,1862,0,&p));
    assert(p.total_free_hus==7114u && p.largest_free_hus==3026u);
    assert(query(&p,2300,3026)==C3_COEX_FIT);
    /* Snapshot says only this BIG is canceled. Next first setup still blocks. */
    assert(query(&p,18138,1)==C3_COEX_CONFLICT);
    time_at(c,f,18000,&s.captured_coarse,&s.captured_fine);
    assert(c3_coex_calendar_build(&s,1862,0,&p));
    assert(query(&p,2300,1)==C3_COEX_OUTSIDE);
    assert(query(&p,18000,138)==C3_COEX_FIT);
    uint32_t rc,rf;time_at(c,f,18000,&rc,&rf);
    assert(c3_coex_calendar_query(&p,42,s.payload_count,rc,rf,1,1)==C3_COEX_TOO_SOON);
    /* Publication lead remains exact across a capture before the anchor/wrap. */
    s=fixture(c,f);time_at(c,f,-1000,&s.captured_coarse,&s.captured_fine);
    assert(c3_coex_calendar_build(&s,0,0,&p));time_at(c,f,2300,&rc,&rf);
    assert(c3_coex_calendar_query(&p,42,s.payload_count,rc,rf,1,3300)==C3_COEX_FIT);
    assert(c3_coex_calendar_query(&p,42,s.payload_count,rc,rf,1,3301)==C3_COEX_TOO_SOON);
    c3_coex_calendar_t saved=p;
    s.canceled_mask|=1u;assert(!c3_coex_calendar_build(&s,0,0,&p));
    assert(!memcmp(&p,&saved,sizeof p));s=fixture(c,f);
    s.canceled_mask=0x40u;assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.plan.window[2].activity=s.plan.window[1].activity;
    assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.plan.window[2].duration_hus=3000;
    assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.plan.reserved_hus--;assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.plan.gap_hus++;assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.payload_count++;assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    s.generation=0;assert(!c3_coex_calendar_build(&s,0,0,&p));s=fixture(c,f);
    assert(!c3_coex_calendar_build(&s,20000,0,&p));
    time_at(c,f,20000,&s.captured_coarse,&s.captured_fine);
    assert(!c3_coex_calendar_build(&s,0,0,&p));
}
int main(void)
{
    assert(c3_acl_bis_native_next_shadow(6000,3000,2500,60006,60000));
    assert(c3_acl_bis_native_next_shadow(54498,3000,2500,59999,60000));
    assert(!c3_acl_bis_native_next_shadow(54499,3000,2500,59999,60000));
    assert(!c3_acl_bis_native_next_shadow(4999,3000,2500,60000,60000));
    assert(!c3_acl_bis_native_next_shadow(6000,2499,2500,60000,60000));
    assert(!c3_acl_bis_native_next_shadow(6000,3000,2500,120001,60000));
    assert(!c3_acl_bis_native_next_shadow(6000,3000,2500,0,60000));
    assert(!c3_acl_bis_native_next_shadow(6000,60000,2500,60000,60000));
    assert(c3_acl_bis_retired_shadow(6000,3000,2500,60000,60000));
    assert(c3_acl_bis_retired_shadow(5000,3000,2500,0,60000));
    assert(!c3_acl_bis_retired_shadow(4999,3000,2500,0,60000));
    assert(!c3_acl_bis_retired_shadow(54500,3000,2500,0,60000));
    assert(!c3_acl_bis_retired_shadow(6000,2499,2500,0,60000));
    assert(!c3_acl_bis_retired_shadow(6000,60000,2500,0,60000));
    assert(!c3_acl_bis_retired_shadow(6000,3000,2500,1,60000));
    assert(!c3_acl_bis_retired_shadow(6000,3000,2500,0,0));
    /* Same safe gap expressed relative to current vs pending NEXT ACL anchor. */
    assert(c3_acl_bis_gap_reasons(10000,3200,60000)==0u);
    assert(c3_acl_bis_gap_reasons(5200,3200,60000)==C3_ACL_GAP_LEADING);
    assert(c3_acl_bis_gap_reasons(-5000,3200,60000)==C3_ACL_GAP_TRAILING);
    assert(c3_acl_bis_gap_reasons(INT64_MIN,3200,60000)==C3_ACL_GAP_INVALID);
    assert(c3_acl_bis_gap_reasons(500,100,1000)==(C3_ACL_GAP_LEADING|C3_ACL_GAP_TRAILING));
    assert(c3_acl_bis_gap_fits(10000,3200,60000));
    assert(c3_acl_bis_gap_fits(-50000,3200,60000));
    assert(!c3_acl_bis_gap_fits(-58000,3200,60000)); /* Previous ACL still busy. */
    assert(!c3_acl_bis_gap_fits(-5000,3200,60000)); /* Too close to next ACL. */
    assert(!c3_acl_bis_gap_fits(-60001,3200,60000)); /* No older extrapolation. */
    assert(!c3_acl_bis_gap_fits(60000,3200,60000));
    assert(!c3_acl_bis_gap_fits(10000,UINT32_MAX,60000));
    assert(!c3_acl_bis_gap_fits(INT64_MAX,3200,60000));
    assert(!c3_acl_bis_gap_fits(INT64_MIN,3200,60000));
    assert(!c3_acl_bis_gap_fits(10000,3200,0));
    run(1000,123);run(0x0fffffffu,600);run(0,10);
    puts("coex_calendar: PASS (geometry only; no native admission)");
}
