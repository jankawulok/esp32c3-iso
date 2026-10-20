#include <string.h>
#include <assert.h>
#include "c3_bis_plan.h"
int main(void)
{
    c3_biginfo_t info = {
        .num_bis=1, .bn=1, .nse=3, .irc=3, .phy=1, .iso_interval=8,
        .offset=83, .max_pdu=40, .max_sdu=40, .sub_interval_us=354,
        .seed_access_address=0x68c5218c, .base_crc_init=0xff79,
        .payload_count=0xc39, .channel_map={255,255,255,255,31}
    };
    c3_bis_plan_t plan;
    assert(c3_bis_plan_build(&info, C3_BT_CLOCK_WRAP_HUS - 100, &plan));
    assert(plan.anchor_hus == 4880 && plan.start_hus[2] == 6296);
    assert(plan.event_counter == 3129 && plan.access_address == 0x95c3218c);
    assert(plan.crc_init == 0xff7901 && plan.count == 3 && plan.uncertainty_hus == 60);
    assert(c3_bis_plan_advance(&plan, &info, 25000, 4000));
    assert(plan.anchor_hus == 44880 && plan.event_counter == 3131);
    assert(plan.start_hus[2] == 46296);
    assert(c3_bis_plan_advance(&plan, &info, 25000, 4000));
    assert(plan.anchor_hus == 44880 && plan.event_counter == 3131);
    assert(plan.payload_count==3131);
    info.payload_count=UINT64_C(0x123456ffff);
    assert(c3_bis_plan_build(&info,0,&plan));
    uint64_t anchor=plan.anchor_hus;
    assert(c3_bis_plan_advance(&plan,&info,anchor+20000,0));
    assert(plan.payload_count==UINT64_C(0x1234570000) && plan.event_counter==0);
    info.payload_count=(UINT64_C(1)<<39)-1u;
    assert(c3_bis_plan_build(&info,0,&plan));anchor=plan.anchor_hus;
    assert(c3_bis_plan_advance(&plan,&info,anchor+20000,0));
    assert(plan.payload_count==0 && plan.event_counter==0);
    /* A viable later copy must not be discarded with the first anchor. */
    info.payload_count=1234;info.sub_interval_us=1198;
    c3_bis_plan_t remaining,first;
    assert(c3_bis_plan_build(&info,100000,&remaining));first=remaining;
    uint64_t base=remaining.anchor_hus;
    assert(c3_bis_plan_advance(&first,&info,base-1000,5000));
    assert(c3_bis_plan_advance_remaining(&remaining,&info,base-1000,5000,false,0));
    assert(first.payload_count==1235 && remaining.payload_count==1234);
    assert(remaining.start_hus[2]==base+4792);
    assert(c3_bis_plan_advance_remaining(&remaining,&info,base-1000,5000,true,1234));
    assert(remaining.payload_count==1235); /* No duplicate ISO event attempt. */
    c3_bis_plan_t unchanged=remaining;
    assert(!c3_bis_plan_advance_remaining(&remaining,&info,base-1000,5000,true,1236));
    assert(!memcmp(&remaining,&unchanged,sizeof remaining));
    assert(!c3_bis_plan_advance_remaining(&remaining,&info,base,5000,true,UINT64_C(1)<<39));
    info.payload_count=(UINT64_C(1)<<39)-1u;
    assert(c3_bis_plan_build(&info,C3_BT_CLOCK_WRAP_HUS-7000,&remaining));
    base=remaining.anchor_hus;
    uint64_t now=(base+C3_BT_CLOCK_WRAP_HUS-1000u)%C3_BT_CLOCK_WRAP_HUS;
    assert(c3_bis_plan_advance_remaining(&remaining,&info,now,5000,true,info.payload_count));
    assert(remaining.payload_count==0 && remaining.event_counter==0);
    c3_biginfo_t one=info;one.nse=one.irc=1;one.sub_interval_us=0;
    assert(c3_bis_plan_build(&one,100000,&remaining));first=remaining;base=remaining.anchor_hus;
    assert(c3_bis_plan_advance(&first,&one,base-1000,5000));
    assert(c3_bis_plan_advance_remaining(&remaining,&one,base-1000,5000,false,0));
    assert(!memcmp(&remaining,&first,sizeof remaining));
    c3_biginfo_t bad=info;bad.sub_interval_us=10000;
    assert(c3_bis_plan_build(&info,100000,&remaining));unchanged=remaining;
    assert(!c3_bis_plan_advance_remaining(&remaining,&bad,base-1000,5000,false,0));
    assert(!memcmp(&remaining,&unchanged,sizeof remaining));
    /* Restore the original rollover test's input. */
    assert(c3_bis_plan_build(&info,0,&plan));anchor=plan.anchor_hus;
    assert(c3_bis_plan_advance(&plan,&info,anchor+20000,0));
    info.sub_interval_us=354;
    c3_bis_plan_t saved=plan;
    plan.event_counter=1;
    assert(!c3_bis_plan_advance(&plan,&info,anchor+40000,0));
    assert(plan.payload_count==saved.payload_count && plan.event_counter==1);
    info.payload_count=UINT64_C(1)<<39;
    assert(!c3_bis_plan_build(&info,0,&plan));
    info.payload_count=0xc39;
    info.offset=6632; info.offset_units=1;
    assert(c3_bis_plan_build(&info, 0, &plan));
    assert(plan.anchor_hus == 3979200 && plan.uncertainty_hus == 600);
    info.offset=83;
    assert(!c3_bis_plan_build(&info, 0, &plan));
    info.offset_units=0;
    info.bn=0;
    assert(!c3_bis_plan_build(&info, 0, &plan));
    info.bn=1; info.offset=20;
    assert(!c3_bis_plan_build(&info, 0, &plan));
    info.offset=83; info.nse=4;
    assert(!c3_bis_plan_build(&info, 0, &plan));
    info.nse=3;info.num_bis=2;info.bis_spacing_us=1062;
    c3_bis_plan_t left,right;
    assert(c3_bis_plan_build(&info,0,&plan)); /* Receiver selects BIS1. */
    assert(c3_bis_plan_build_index(&info,0,1,&left));
    assert(c3_bis_plan_build_index(&info,0,2,&right));
    assert(right.anchor_hus==left.anchor_hus+2124);
    assert(right.access_address!=left.access_address && right.crc_init!=left.crc_init);
    assert(right.payload_count==left.payload_count);
    c3_bis_plan_t switched=left;
    assert(c3_bis_plan_reselect(&info,&switched,2));
    assert(!memcmp(&switched,&right,sizeof(right)));
    assert(c3_bis_plan_reselect(&info,&switched,1));
    assert(!memcmp(&switched,&left,sizeof(left)));
    assert(!c3_bis_plan_reselect(&info,&switched,3));
    assert(c3_bis_plan_advance(&right,&info,right.anchor_hus+20000,0));
    assert(right.payload_count==left.payload_count+1);
    info.bis_spacing_us=354;info.sub_interval_us=708;
    assert(c3_bis_plan_build_index(&info,C3_BT_CLOCK_WRAP_HUS-100,1,&left));
    assert(c3_bis_plan_build_index(&info,C3_BT_CLOCK_WRAP_HUS-100,2,&right));
    assert(right.anchor_hus==left.anchor_hus+708);
    assert(left.start_hus[0]<right.start_hus[0] && right.start_hus[0]<left.start_hus[1]);
    saved=right;
    info.bis_spacing_us=300;
    assert(!c3_bis_plan_build_index(&info,0,2,&right));
    assert(right.anchor_hus==saved.anchor_hus && right.access_address==saved.access_address);
    info.bis_spacing_us=354;
    assert(!c3_bis_plan_build_index(&info,0,0,&right));
    assert(!c3_bis_plan_build_index(&info,0,3,&right));
    return 0;
}
