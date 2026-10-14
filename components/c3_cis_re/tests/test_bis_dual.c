#include "c3_bis_dual.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void)
{
    c3_bis_dual_t r; c3_bis_dual_pair_t pair;uint8_t l[100],right[100];
    memset(l,0x11,sizeof l);memset(right,0x22,sizeof right);
    assert(c3_bis_dual_init(&r,100,8000));
    /* BIS2 arrives first; left missing must still emit on the same counter. */
    assert(c3_bis_dual_offer(&r,2,65535,0,100,0,right,100)==C3_BIS_SDU_ACCEPTED);
    assert(!c3_bis_dual_poll(&r,15999,&pair));
    assert(c3_bis_dual_poll(&r,16000,&pair));
    assert(pair.channel[0].counter==65535 && !pair.channel[0].valid);
    assert(pair.channel[1].counter==65535 && pair.channel[1].payload[0]==0x22);
    assert(c3_bis_dual_offer(&r,1,0,20000,20500,2,l,100)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_dual_offer(&r,1,0,20000,22000,2,l,100)==C3_BIS_SDU_DUPLICATE);
    assert(c3_bis_dual_offer(&r,2,0,20000,24000,0,right,100)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_dual_poll(&r,36000,&pair));
    assert(pair.channel[0].counter==0 && pair.channel[1].counter==0);
    assert(pair.channel[0].payload[0]==0x11 && pair.channel[1].payload[0]==0x22);
    assert(r.recovered[0]==1 && r.duplicates[0]==1 && r.lost[0]==1);
    assert(c3_bis_dual_offer(&r,2,65535,0,36000,0,right,100)==C3_BIS_SDU_STALE);
    assert(c3_bis_dual_offer(&r,0,1,40000,40500,0,l,100)==C3_BIS_SDU_REJECTED);
    assert(c3_bis_dual_offer(&r,3,1,40000,40500,0,l,100)==C3_BIS_SDU_REJECTED);
    assert(c3_bis_dual_poll(&r,56000,&pair));assert(!pair.channel[0].valid && !pair.channel[1].valid);
    /* Controller clock wrap and recovery independently on right. */
    assert(c3_bis_dual_init(&r,100,8000));uint64_t a=C3_BIS_SDU_CLOCK_WRAP-10000;
    assert(c3_bis_dual_offer(&r,1,9,a,a+100,0,l,100)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_dual_offer(&r,2,9,a,1000,2,right,100)==C3_BIS_SDU_ACCEPTED);
    assert(c3_bis_dual_poll(&r,6000,&pair));assert(r.recovered[1]==1);
    c3_bis_timing_t timing={.big_sync_delay_us=7038,.presentation_delay_us=40000};
    c3_bis_receiver_frame_t frame[2];
    assert(c3_bis_dual_view(&pair,&timing,frame));
    assert(frame[0].payload==pair.channel[0].payload && frame[1].payload==pair.channel[1].payload);
    assert(frame[0].event_counter==frame[1].event_counter && frame[1].selected_subevent==2u);
    assert(frame[0].sync_hus==frame[1].sync_hus && frame[0].sync_hus==4076);
    assert(frame[0].presentation_hus==frame[1].presentation_hus);
    c3_bis_receiver_frame_t saved[2];memcpy(saved,frame,sizeof saved);
    pair.channel[1].counter++;
    assert(!c3_bis_dual_view(&pair,&timing,frame) && !memcmp(saved,frame,sizeof saved));
    pair.channel[1].counter--;
    pair.channel[0].valid=false;pair.channel[0].length=0;
    assert(c3_bis_dual_view(&pair,&timing,frame));
    assert(!frame[0].payload && !frame[0].length && frame[1].payload);
    memcpy(saved,frame,sizeof saved);
    pair.channel[1].length=0;
    assert(!c3_bis_dual_view(&pair,&timing,frame) && !memcmp(saved,frame,sizeof saved));
    pair.channel[1].valid=false;
    assert(c3_bis_dual_view(&pair,&timing,frame) && !frame[1].payload);
    pair.channel[1].subevent=3;
    assert(!c3_bis_dual_view(&pair,&timing,frame));
    puts("dual_bis: PASS");
}
