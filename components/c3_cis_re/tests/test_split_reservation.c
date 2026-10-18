#include "c3_split_reservation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void specs_make(c3_radio_job_spec_t s[7],uint64_t base)
{
    const uint64_t wrap=UINT64_C(0x10000000)*625u;
    for(unsigned i=0;i<7u;i++) {
        uint64_t t=(base+i*2396u)%wrap;
        s[i]=(c3_radio_job_spec_t){.coarse=(uint32_t)(t/625u),.fine=(uint32_t)(t%625u),
            .activity=(uint8_t)(i?i+2u:1u),.subevent=(uint8_t)i,.bis_counter=65535u,
            .channel=25,.payload_count=UINT64_C(0x1234567),.payload_count_valid=true,
            .bis_index=(uint8_t)(i<6u?i/3u+1u:0u),.copy_index=(uint8_t)(i<6u?i%3u:0u)};
    }
}
int main(void)
{
    c3_radio_job_spec_t s[7];specs_make(s,62500u);c3_split_plan_t p={0};
    assert(c3_split_plan_build(s,100u,2300u,2700u,&p));
    assert(p.reserved_hus==16500u && p.envelope_hus==17076u && p.gap_hus==576u);
    assert(p.window[0].coarse==99u && p.window[0].fine==525u);
    for(unsigned i=0;i<6u;i++)assert(p.window[i].bis_index==i/3u+1u && p.window[i].copy_index==i%3u);
    assert(!p.window[6].bis_index); /* Control is retained, not an audio duplicate. */
    assert(c3_split_plan_rebase(&p,0x0fffffffu,600u));
    assert(p.window[0].coarse==0x0fffffffu && p.window[0].fine==600u);
    assert(p.window[1].coarse==3u && p.window[1].fine==496u);
    c3_split_plan_t before=p;
    assert(!c3_split_plan_rebase(&p,0,625u) && !memcmp(&p,&before,sizeof p));
    s[2].activity=s[0].activity;
    assert(!c3_split_plan_build(s,100,2300,2700,&p) && !memcmp(&p,&before,sizeof p));
    specs_make(s,62500u);s[4].payload_count++;
    assert(!c3_split_plan_build(s,100,2300,2700,&p));
    specs_make(s,62500u);s[3].bis_counter--;
    assert(!c3_split_plan_build(s,100,2300,2700,&p));
    specs_make(s,62500u);s[6].bis_index=1;
    assert(!c3_split_plan_build(s,100,2300,2700,&p));
    specs_make(s,62500u);
    assert(!c3_split_plan_build(s,100,2400,2700,&p)); /* Overlap. */
    assert(!c3_split_plan_build(s,100,2300,6000,&p)); /* Exceeds event. */
    specs_make(s,UINT64_C(0x10000000)*625u-50u);
    assert(c3_split_plan_build(s,100,2300,2700,&p));
    assert(p.window[0].coarse==0x0fffffffu && p.window[0].fine==475u);
    puts("split_reservation: PASS (plan only, no native scheduling)");
}
