#include "c3_bis_timing.h"
#include <assert.h>
int main(void)
{
    uint32_t skip=99u;
    /*5000HUS=2.5ms. Equality skips; just above does not. */
    assert(c3_bis_anchor_skip(108,1,100,0,5000,&skip) && skip==0u);
    assert(c3_bis_anchor_skip(108,0,100,0,5000,&skip) && skip==1u);
    /* Former startup floor admitted3000HUS although its1437.5us native
     * reference left only62.5us. Startup skips; recurring behavior retained. */
    assert(c3_bis_anchor_skip(104,500,100,0,2500,&skip) && skip==0u);
    assert(c3_bis_anchor_skip(104,500,100,0,5000,&skip) && skip==1u);
    assert(c3_bis_anchor_skip(99,624,100,0,5000,&skip) && skip==1u);
    assert(c3_bis_anchor_skip(68,0,100,0,5000,&skip) && skip==2u);
    assert(c3_bis_anchor_skip(4,1,0x0ffffffcu,0,5000,&skip) && skip==0u);
    assert(c3_bis_anchor_skip(0x0ffffffcu,0,4,0,5000,&skip) && skip==1u);
    skip=99u;
    assert(!c3_bis_anchor_skip(0x08000000u,0,0,0,5000,&skip) && skip==99u);
    assert(!c3_bis_anchor_skip(0,625,0,0,5000,&skip) && skip==99u);
    assert(!c3_bis_anchor_skip(0,0,0,0,0,&skip) && skip==99u);
    assert(!c3_bis_anchor_skip(0x10000000u,0,0,0,5000,&skip) && skip==99u);
    assert(!c3_bis_anchor_skip(0,0,0,0,5000,NULL));

    c3_biginfo_t info={.num_bis=1,.phy=1,.bn=1,.nse=3,.irc=3,.iso_interval=8,
        .sdu_interval_us=10000,.max_pdu=155,.max_sdu=155,.sub_interval_us=814};
    c3_bis_timing_t timing;
    uint64_t sync,presentation;
    assert(c3_bis_timing_build(&info,40000,&timing));
    assert(timing.big_sync_delay_us==2292);
    assert(c3_bis_timing_references(&timing,10000,&sync,&presentation));
    assert(sync==14584 && presentation==94584);
    assert(c3_bis_timing_references(&timing,C3_BIS_SDU_CLOCK_WRAP-2000,&sync,&presentation));
    assert(sync==2584 && presentation==82584);
    assert(!c3_bis_timing_references(&timing,C3_BIS_SDU_CLOCK_WRAP,&sync,&presentation));
    info.sub_interval_us=813;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.sub_interval_us=814;info.framed=1;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.framed=0;info.num_bis=2;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.bis_spacing_us=2442;
    assert(c3_bis_timing_build(&info,40000,&timing));
    assert(timing.big_sync_delay_us==4734);
    info.bis_spacing_us=814;info.sub_interval_us=1628;
    assert(c3_bis_timing_build(&info,40000,&timing));
    assert(timing.big_sync_delay_us==4734);
    info.sub_interval_us=814;info.bis_spacing_us=6000;
    assert(c3_bis_timing_build(&info,40000,&timing));
    info.bis_spacing_us=8000;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.num_bis=1;info.pto=1;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.pto=0;info.phy=0;
    assert(!c3_bis_timing_build(&info,40000,&timing));
    info.phy=1;info.nse=info.irc=1;
    assert(c3_bis_timing_build(&info,0,&timing) && timing.big_sync_delay_us==664);
    assert(!c3_bis_timing_build(&info,0x1000000,&timing));
    c3_bis_timestamp_clock_t clock={0};
    timing=(c3_bis_timing_t){.big_sync_delay_us=7038,.presentation_delay_us=40000};
    uint32_t ts, first, second;
    /* Both BISes and all retransmissions share the BIG reference. */
    assert(c3_bis_timestamp_next(&clock,&timing,200001,&first));
    assert(first==107038);
    assert(c3_bis_timestamp_next(&clock,&timing,200001,&second) && first==second);
    assert(c3_bis_timestamp_next(&clock,&timing,220001,&ts) && ts-first==10000);
    /* Missing SDUs use their scheduled event anchor, without arrival delay. */
    assert(c3_bis_timestamp_next(&clock,&timing,260001,&ts) && ts-first==30000);
    c3_bis_timestamp_clock_t saved=clock;
    ts=123;
    assert(!c3_bis_timestamp_next(&clock,&timing,240001,&ts) && ts==123);
    assert(clock.last_anchor_hus==saved.last_anchor_hus &&
           clock.extended_anchor_hus==saved.extended_anchor_hus);
    assert(!c3_bis_timestamp_next(&clock,&timing,C3_BIS_SDU_CLOCK_WRAP,&ts));
    /* Controller wrap is not an integral number of32-bit microsecond wraps. */
    clock=(c3_bis_timestamp_clock_t){0};
    assert(c3_bis_timestamp_next(&clock,&timing,C3_BIS_SDU_CLOCK_WRAP-10000,&first));
    assert(c3_bis_timestamp_next(&clock,&timing,10000,&second));
    assert((uint32_t)(second-first)==10000);
    /* Independent32-bit public timestamp wrap, preserving sub-us truncation. */
    clock=(c3_bis_timestamp_clock_t){0};
    uint64_t edge=2u*((uint64_t)UINT32_MAX-7038u);
    assert(c3_bis_timestamp_next(&clock,&timing,edge,&first) && first==UINT32_MAX);
    assert(c3_bis_timestamp_next(&clock,&timing,edge+20000,&second) && second==9999);
    timing.presentation_delay_us=0;
    assert(c3_bis_timestamp_next(&clock,&timing,edge+20000,&ts) && ts==second);
    return 0;
}
