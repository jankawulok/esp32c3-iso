#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void requests(c3_iso_sched_request_t r[7],uint64_t first)
{
    for(unsigned i=0;i<7;++i)r[i]=(c3_iso_sched_request_t){
        .start_hus=(first+i*3000u)%C3_ISO_SCHED_WRAP,.payload_count=100,
        .duration_hus=2000,.token=i+1,.bis=i<6?i/3u+1u:0u,
        .copy=i<6?i%3u:0u,.priority=5};
}
int main(void)
{
    uint64_t ref=99;
    assert(c3_iso_scheduler_native_earliest(10,0,3,&ref) && ref==6250+2875);
    assert(c3_iso_scheduler_native_earliest(0x0fffffff,624,3,&ref) && ref==2874);
    assert(!c3_iso_scheduler_native_earliest(0,625,3,&ref) && ref==2874);
    assert(!c3_iso_scheduler_native_earliest(0x10000000,0,3,&ref));
    c3_iso_scheduler_t s={0};c3_iso_sched_request_t r[7],out={0};requests(r,10000);
    c3_iso_sched_block_t b={10000,2000};
    assert(c3_iso_scheduler_load(&s,1,r,7,&b,1,7000,2875));
    assert(s.entries[0].state==C3_ISO_JOB_BLOCKED);
    assert(c3_iso_scheduler_peek(&s,7000,2875,&out) && out.token==2);
    assert(c3_iso_scheduler_publish(&s,1,2));
    assert(!c3_iso_scheduler_cancel(&s,1,2));
    assert(!c3_iso_scheduler_activate(&s,2,2));
    assert(c3_iso_scheduler_activate(&s,1,2));
    assert(c3_iso_scheduler_cancel_copies(&s,1,1,100)==1);
    assert(s.entries[2].state==C3_ISO_JOB_CANCELED && s.entries[3].state==C3_ISO_JOB_PENDING);
    c3_iso_scheduler_t saved=s;
    assert(!c3_iso_scheduler_load(&s,2,r,7,NULL,0,7000,2875) && !memcmp(&s,&saved,sizeof s));
    assert(!c3_iso_scheduler_retire(&s,1,2,false));
    assert(c3_iso_scheduler_retire(&s,1,2,true));
    assert(!c3_iso_scheduler_retire(&s,1,2,true));
    assert(c3_iso_scheduler_load(&s,2,r,7,NULL,0,7000,2875));
    assert(c3_iso_scheduler_peek(&s,12000,2875,&out) && out.token==3);
    assert(s.entries[0].state==C3_ISO_JOB_EXPIRED && s.entries[1].state==C3_ISO_JOB_EXPIRED);
    assert(c3_iso_scheduler_uncertain(&s,2,3));
    saved=s;out.token=99;
    assert(!c3_iso_scheduler_peek(&s,12000,2875,&out) && out.token==99);
    assert(!c3_iso_scheduler_publish(&s,2,4));
    assert(!c3_iso_scheduler_load(&s,3,r,7,NULL,0,12000,2875) && !memcmp(&s,&saved,sizeof s));
    assert(c3_iso_scheduler_retire(&s,2,3,true));
    assert(c3_iso_scheduler_publish(&s,2,4) && c3_iso_scheduler_activate(&s,2,4));
    assert(c3_iso_scheduler_publish(&s,2,5) && !c3_iso_scheduler_activate(&s,2,5));
    assert(c3_iso_scheduler_retire(&s,2,4,true) && c3_iso_scheduler_retire(&s,2,5,true));
    assert(c3_iso_scheduler_load(&s,3,r,7,NULL,0,7000,2875));
    assert(c3_iso_scheduler_publish(&s,3,1) && c3_iso_scheduler_dispatch(&s,3,1));
    assert(c3_iso_scheduler_publish(&s,3,2) && c3_iso_scheduler_dispatch(&s,3,2));
    assert(!c3_iso_scheduler_dispatch(&s,3,2));
    assert(!c3_iso_scheduler_retire(&s,3,1,false));
    assert(!c3_iso_scheduler_abandon(&s,3));
    assert(!c3_iso_scheduler_load(&s,4,r,7,NULL,0,7000,2875));
    assert(c3_iso_scheduler_retire(&s,3,2,true));
    assert(s.entries[0].state==C3_ISO_JOB_DISPATCHED);
    assert(c3_iso_scheduler_retire(&s,3,1,true));
    saved=s;r[1].token=r[0].token;
    assert(!c3_iso_scheduler_load(&s,4,r,7,NULL,0,7000,2875) && !memcmp(&s,&saved,sizeof s));
    requests(r,10000);r[1].start_hus=11000;
    assert(!c3_iso_scheduler_load(&s,4,r,7,NULL,0,7000,2875));
    requests(r,10000);r[0].duration_hus=624;
    assert(!c3_iso_scheduler_load(&s,4,r,7,NULL,0,7000,2875));
    requests(r,C3_ISO_SCHED_WRAP-5000);
    s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&s,UINT32_MAX,r,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    assert(c3_iso_scheduler_peek(&s,C3_ISO_SCHED_WRAP-2000,2875,&out) && out.token==3);
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    assert(!c3_iso_scheduler_load(&s,UINT32_MAX,r,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    b=(c3_iso_sched_block_t){C3_ISO_SCHED_WRAP-2500,5000};
    assert(c3_iso_scheduler_load(&s,2,r,7,&b,1,C3_ISO_SCHED_WRAP-8000,2875));
    assert(s.entries[0].state==C3_ISO_JOB_PENDING && s.entries[1].state==C3_ISO_JOB_BLOCKED &&
           s.entries[2].state==C3_ISO_JOB_BLOCKED && s.entries[3].state==C3_ISO_JOB_PENDING);
    assert(c3_iso_scheduler_cancel_copies(&s,2,2,100)==3);
    assert(s.entries[6].state==C3_ISO_JOB_PENDING); /* Control never deduplicated. */
    /* Existing two-BIS plan geometry:1198us spacing,1150us audio windows.
     * A late first opportunity must not erase the remaining candidates. This
     * models policy only; backend preparation after dropping slot0 is separate. */
    requests(r,10000);
    for(unsigned i=0;i<7;++i){r[i].start_hus=10000+i*2396u;r[i].duration_hus=i<6?2300:2700;}
    s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,7125,2875));
    assert(s.entries[0].state==C3_ISO_JOB_PENDING); /* Exact native reference. */
    assert(c3_iso_scheduler_load(&s,2,r,7,NULL,0,7126,2875));
    assert(s.entries[0].state==C3_ISO_JOB_EXPIRED); /* One HUS too late. */
    s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,7500,2875));
    assert(s.entries[0].state==C3_ISO_JOB_EXPIRED);
    assert(c3_iso_scheduler_peek(&s,7500,2875,&out) && out.token==2);
    assert(s.entries[3].state==C3_ISO_JOB_PENDING); /* BIS2 survives too. */
    /* Selection and native publication are separate moments. Recheck the
     * exact lead boundary and retain later copies when time has advanced. */
    s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,7000,2875));
    assert(c3_iso_scheduler_peek(&s,7000,2875,&out) && out.token==1);
    saved=s;
    assert(!c3_iso_scheduler_publish_at(&s,2,1,7126,2875) && !memcmp(&s,&saved,sizeof s));
    assert(!c3_iso_scheduler_publish_at(&s,1,1,C3_ISO_SCHED_WRAP,2875) && !memcmp(&s,&saved,sizeof s));
    assert(!c3_iso_scheduler_publish_at(&s,1,1,7126,2875));
    assert(s.entries[0].state==C3_ISO_JOB_EXPIRED);
    assert(c3_iso_scheduler_peek(&s,7126,2875,&out) && out.token==2);
    assert(c3_iso_scheduler_publish_at(&s,1,2,9521,2875));
    assert(!c3_iso_scheduler_publish_at(&s,1,2,9521,2875));
    assert(c3_iso_scheduler_uncertain(&s,1,2));
    saved=s;
    assert(!c3_iso_scheduler_publish_at(&s,1,3,0,2875) && !memcmp(&s,&saved,sizeof s));
    requests(r,C3_ISO_SCHED_WRAP-5000);s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    assert(!c3_iso_scheduler_publish_at(&s,1,1,C3_ISO_SCHED_WRAP-7874,2875));
    assert(c3_iso_scheduler_publish_at(&s,1,3,C3_ISO_SCHED_WRAP-1875,2875));
    saved=s;
    assert(!c3_iso_scheduler_abandon(&s,1) && !memcmp(&s,&saved,sizeof s));
    assert(c3_iso_scheduler_uncertain(&s,1,3));saved=s;
    assert(!c3_iso_scheduler_abandon(&s,1) && !memcmp(&s,&saved,sizeof s));
    assert(c3_iso_scheduler_retire(&s,1,3,true));
    assert(c3_iso_scheduler_abandon(&s,1));
    assert(s.entries[0].state==C3_ISO_JOB_EXPIRED);
    for(unsigned i=1;i<7;++i)assert(s.entries[i].state==
        (i==2u?C3_ISO_JOB_RETIRED:C3_ISO_JOB_CANCELED));
    saved=s;
    assert(!c3_iso_scheduler_abandon(&s,2) && !memcmp(&s,&saved,sizeof s));
    assert(c3_iso_scheduler_load(&s,2,r,7,NULL,0,C3_ISO_SCHED_WRAP-8000,2875));
    assert(c3_iso_scheduler_publish_at(&s,2,1,C3_ISO_SCHED_WRAP-8000,2875));
    assert(c3_iso_scheduler_activate(&s,2,1));saved=s;
    assert(!c3_iso_scheduler_abandon(&s,2) && !memcmp(&s,&saved,sizeof s));
    c3_iso_scheduler_t scratch={0},other={0};
    requests(r,10000);s=(c3_iso_scheduler_t){0};
    assert(c3_iso_scheduler_load(&other,1,r,7,NULL,0,7000,2875));
    assert(c3_iso_scheduler_load_workspace(&s,1,r,7,NULL,0,7000,2875,&scratch));
    assert(!memcmp(&s,&other,sizeof s));saved=s;
    assert(!c3_iso_scheduler_load_workspace(&s,2,r,7,NULL,0,7000,2875,NULL));
    assert(!c3_iso_scheduler_load_workspace(&s,2,r,7,NULL,0,7000,2875,&s));
    assert(!memcmp(&s,&saved,sizeof s));
    scratch.entries[0].request=r[0];
    assert(!c3_iso_scheduler_load_workspace(&s,2,&scratch.entries[0].request,1,
        NULL,0,7000,2875,&scratch));
    assert(!c3_iso_scheduler_load_workspace(&s,2,r,7,
        (const c3_iso_sched_block_t *)&scratch,1,7000,2875,&scratch));
    assert(!memcmp(&s,&saved,sizeof s));
    r[6].token=r[0].token;
    assert(!c3_iso_scheduler_load_workspace(&s,2,r,7,NULL,0,7000,2875,&scratch));
    assert(!memcmp(&s,&saved,sizeof s));
    requests(r,10000);
    assert(c3_iso_scheduler_load_workspace(&s,2,r,7,NULL,0,7000,2875,&scratch));
    /* Recovered arbiter wake timer is distinct from insertion lead. */
    c3_iso_timer_target_t timer;
    assert(c3_iso_scheduler_native_timer_target(100,200,false,0,0,3,&timer));
    assert(timer.coarse==UINT32_MAX && timer.fine==0);
    assert(c3_iso_scheduler_native_timer_target(100,200,true,103,100,3,&timer));
    assert(timer.coarse==100 && timer.fine==600);
    assert(c3_iso_scheduler_native_timer_target(100,200,true,104,0,3,&timer));
    assert(timer.coarse==101 && timer.fine==0);
    assert(c3_iso_scheduler_native_timer_target(100,200,true,102,624,3,&timer));
    assert(timer.coarse==100 && timer.fine==600);
    assert(c3_iso_scheduler_native_timer_target(0x0fffffff,600,true,0,400,0,&timer));
    assert(timer.coarse==0 && timer.fine==400);
    assert(c3_iso_scheduler_native_timer_target(100,0,true,100+0x07fffffeu,0,0,&timer));
    assert(timer.coarse==100+0x07fffffeu && timer.fine==0);
    assert(c3_iso_scheduler_native_timer_target(100,0,true,100+0x07ffffffu,0,0,&timer));
    assert(timer.coarse==100 && timer.fine==400);
    c3_iso_timer_target_t saved_timer=timer;
    assert(!c3_iso_scheduler_native_timer_target(100,625,true,104,0,3,&timer));
    assert(!memcmp(&timer,&saved_timer,sizeof timer));
    assert(!c3_iso_scheduler_native_timer_target(100,0,true,104,625,3,&timer));
    assert(!memcmp(&timer,&saved_timer,sizeof timer));
    /* Sweep all fine-time rollover positions and extreme preparation delays. */
    for(unsigned fine=0;fine<625u;++fine)for(unsigned delay=0;delay<=255u;delay+=255u) {
        assert(c3_iso_scheduler_native_timer_target(0x0fffffff,fine,true,
            (0x0ffffffeu+delay)&0x0fffffffu,0,(uint8_t)delay,&timer));
        uint64_t minimum=(C3_ISO_SCHED_WRAP-625u+fine+400u)%C3_ISO_SCHED_WRAP;
        assert((uint64_t)timer.coarse*625u+timer.fine==minimum);
    }
    puts("iso_scheduler: PASS");return 0;
}
