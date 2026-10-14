#include "c3_bis_timing.h"
#include <assert.h>
int main(void)
{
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
    return 0;
}
