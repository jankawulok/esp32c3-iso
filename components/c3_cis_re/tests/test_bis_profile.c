#include "c3_bis_profile.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    c3_biginfo_t info={.num_bis=1,.phy=1,.bn=1,.nse=3,.irc=3,
        .iso_interval=8,.sdu_interval_us=10000,.sub_interval_us=994,
        .max_sdu=200,.max_pdu=200};
    c3_base_selection_t base={.bis_index=1,.total_bis=1,.sample_rate_hz=48000,
        .frame_bytes=155,.presentation_delay_us=40000};
    c3_bis_profile_t out={0};
    assert(c3_bis_profile_select(&info,&base,200,&out));
    assert(out.frame_bytes==155 && out.pcm_samples==480 &&
        out.timing.presentation_delay_us==40000 && out.timing.big_sync_delay_us==2832);
    c3_bis_profile_t saved=out;
    assert(!c3_bis_profile_select(&info,&base,154,&out));
    assert(!memcmp(&out,&saved,sizeof(out)));
    info.max_sdu=154;assert(!c3_bis_profile_select(&info,&base,200,&out));
    info.max_sdu=200;info.framed=1;assert(!c3_bis_profile_select(&info,&base,200,&out));
    info.framed=0;base.sample_rate_hz=44100;assert(!c3_bis_profile_select(&info,&base,200,&out));
    base.sample_rate_hz=32000;base.frame_bytes=80;
    assert(c3_bis_profile_select(&info,&base,80,&out) && out.pcm_samples==320);
    base.sample_rate_hz=24000;base.frame_bytes=60;
    assert(c3_bis_profile_select(&info,&base,60,&out) && out.pcm_samples==240);
    base.channel_allocation=3;
    assert(c3_bis_profile_select(&info,&base,120,&out));
    assert(out.channels==2 && out.frame_bytes==60 && out.sdu_bytes==120);
    saved=out;
    assert(!c3_bis_profile_select(&info,&base,119,&out));
    assert(!memcmp(&out,&saved,sizeof(out)));
    info.max_sdu=119;assert(!c3_bis_profile_select(&info,&base,120,&out));
    info.max_sdu=200;base.sample_rate_hz=48000;base.frame_bytes=100;
    assert(!c3_bis_profile_select(&info,&base,155,&out));
    assert(c3_bis_profile_select(&info,&base,200,&out));
    assert(out.channels==2 && out.frame_bytes==100 && out.sdu_bytes==200 && out.pcm_samples==480);
    assert(!c3_bis_profile_airtime_fits(&out,750,24));
    assert(c3_bis_profile_airtime_fits(&out,900,24));
    assert(!c3_bis_profile_airtime_fits(&out,900,901));
    assert(!c3_bis_profile_airtime_fits(NULL,900,24));
    info.max_pdu=199;assert(!c3_bis_profile_select(&info,&base,200,&out));
    info.max_pdu=200;
    info.max_sdu=251;info.max_pdu=251;info.sub_interval_us=1198;
    assert(c3_bis_profile_select(&info,&base,200,&out));
    assert(out.sdu_bytes==200 && out.channels==2 && out.timing.big_sync_delay_us==3444);
    saved=out;
    assert(!c3_bis_profile_select(&info,&base,199,&out));
    assert(!memcmp(&out,&saved,sizeof(out)));
    base.total_bis=2;assert(!c3_bis_profile_select(&info,&base,200,&out));
    info.num_bis=2;info.bis_spacing_us=3594;base.channel_allocation=1;
    assert(c3_bis_profile_select(&info,&base,200,&out));
    assert(out.channels==1 && out.sdu_bytes==100 && out.timing.big_sync_delay_us==7038);
    base.bis_index=2;base.channel_allocation=2;
    assert(c3_bis_profile_select(&info,&base,200,&out));
    assert(out.bis_index==2 && out.channels==1 && out.sdu_bytes==100);
    base.bis_index=3;assert(!c3_bis_profile_select(&info,&base,200,&out));
    c3_bis_rx_candidate_t candidate={.bis2_supported=true,.bis1_base=base,.bis2_base=base};
    candidate.bis1_base.bis_index=1;candidate.bis1_base.channel_allocation=1;
    candidate.bis2_base.bis_index=2;candidate.bis2_base.channel_allocation=2;
    c3_bis_profile_t pair[2],saved_pair[2];
    assert(c3_bis_profile_dual_select(&info,&candidate,100,pair));
    assert(pair[0].bis_index==1 && pair[1].bis_index==2 && pair[0].channels==1 && pair[1].channels==1);
    memcpy(saved_pair,pair,sizeof pair);
    candidate.bis2_base.subgroup_index++;
    assert(!c3_bis_profile_dual_select(&info,&candidate,100,pair) && !memcmp(pair,saved_pair,sizeof pair));
    candidate.bis2_base.subgroup_index--;
    candidate.bis2_base.frame_bytes=120;
    assert(!c3_bis_profile_dual_select(&info,&candidate,120,pair));
    candidate.bis1_base.frame_bytes=120;
    assert(c3_bis_profile_dual_select(&info,&candidate,120,pair));
    assert(pair[0].sdu_bytes==120 && pair[1].sdu_bytes==120);
    assert(c3_bis_profile_airtime_fits(&pair[0],750,24));
    assert(!c3_bis_profile_dual_select(&info,&candidate,119,pair));
    candidate.bis1_base.frame_bytes=100;
    candidate.bis2_base.frame_bytes=100;candidate.bis2_base.presentation_delay_us++;
    assert(!c3_bis_profile_dual_select(&info,&candidate,100,pair));
    candidate.bis2_base.presentation_delay_us--;
    assert(!c3_bis_profile_dual_select(&info,&candidate,99,pair));
    candidate.bis2_supported=false;
    assert(!c3_bis_profile_dual_select(&info,&candidate,100,pair));
    puts("PASS: codec size vs transport bounds, mono/profile rejection and unchanged output");
}
