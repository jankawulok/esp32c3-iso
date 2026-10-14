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
    puts("dual_bis: PASS");
}
