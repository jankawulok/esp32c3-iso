#include "c3_acl_protection.h"
#include "c3_acl_epoch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_acl_timing_snapshot_t snapshot(uint64_t now,uint64_t anchor)
{
    c3_acl_timing_snapshot_t s={.captured_coarse=now/625,.captured_fine=now%625,
        .scheduled_coarse=anchor/625,.scheduled_fine=anchor%625,.duration_hus=2000,
        .start_callback=1,.cancel_callback=2,.frame_callback=3};
    s.identity=(c3_coex_identity_t){.count=5,.flags=7,.manager=0x1000,
        .link_env=0x2000,.record=0x3000,.link_mask=2,.link_id=1,.record_id=0x801,
        .arbiter_pending=0x2000};
    s.identity.states[1]=9;assert(c3_acl_epoch_current(&s.lifecycle_epoch));return s;
}
static void run(uint64_t now)
{
    c3_iso_scheduler_t model={0};c3_iso_sched_request_t r[7]={0};
    for(unsigned i=0;i<7;++i)r[i]=(c3_iso_sched_request_t){
        .start_hus=(now+3000+i*2000)%C3_ISO_SCHED_WRAP,.duration_hus=1000,
        .token=i+1,.bis=i<6?i/3+1:0,.copy=i<6?i%3:0,.payload_count=42};
    assert(c3_iso_scheduler_load(&model,1,r,7,NULL,0,now,2000));
    c3_acl_timing_snapshot_t a=snapshot(now,(now+17000)%C3_ISO_SCHED_WRAP),b=a;
#define FIT() c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,2000)
    assert(FIT()); /* Last job ends exactly at protected start. */
    c3_iso_scheduler_t saved=model;
    b.scheduled_fine=(b.scheduled_fine+1)%625;assert(!FIT());b=a;
    model.entries[6].request.duration_hus++;assert(!FIT());model=saved;
    b.identity.outstanding=1;assert(!FIT());b=a;
    b.identity.producer=1;assert(!FIT());b=a;
    b.identity.arbiter_secondary=b.identity.link_env;assert(!FIT());b=a;
    b.identity.arbiter_active=b.identity.link_env;assert(!FIT());b=a;
    model.entries[0].state=C3_ISO_JOB_PUBLISHED;assert(!FIT());model=saved;
    model.entries[0].state=C3_ISO_JOB_BLOCKED;assert(FIT());model=saved;
    assert(!memcmp(&model,&saved,sizeof(model)));
    model.entries[0].request.start_hus=(now+1000)%C3_ISO_SCHED_WRAP;assert(!FIT());model=saved;
    assert(!c3_acl_protection_before_anchor(&model,2,&a,&b,1,now,100,1000,1000,2000));
    a=snapshot(now,(now+1000)%C3_ISO_SCHED_WRAP);b=a;assert(!FIT());
    a=snapshot(now,(now+50000)%C3_ISO_SCHED_WRAP);b=a;assert(FIT());
    model.entries[6].request.start_hus=(now+21500)%C3_ISO_SCHED_WRAP;assert(!FIT());model=saved;
    /* All seven copies/control must fit when preparation lead is outside
     * the event span, while a concrete earlier ACL still rejects the batch. */
    for(unsigned i=0;i<7;++i)r[i]=(c3_iso_sched_request_t){
        .start_hus=(now+4000+i*2396)%C3_ISO_SCHED_WRAP,.duration_hus=i<6?2300:2700,
        .token=i+1,.bis=i<6?i/3+1:0,.copy=i<6?i%3:0,.payload_count=42};
    model=(c3_iso_scheduler_t){0};assert(c3_iso_scheduler_load(&model,1,r,7,NULL,0,now,3075));
    a=snapshot(now,(now+50000)%C3_ISO_SCHED_WRAP);b=a;
    assert(c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    b=a=snapshot(now,(now+20000)%C3_ISO_SCHED_WRAP);
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    a=b=snapshot(now,(now+50000)%C3_ISO_SCHED_WRAP);
    model.entries[6].request.start_hus=(r[0].start_hus+20000)%C3_ISO_SCHED_WRAP;
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    model=(c3_iso_scheduler_t){0};r[0]=(c3_iso_sched_request_t){
        .start_hus=(now+6000)%C3_ISO_SCHED_WRAP,.duration_hus=3000,
        .token=1,.bis=2,.copy=2,.payload_count=42};
    assert(c3_iso_scheduler_load(&model,1,r,1,NULL,0,now,3075));
    assert(c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    model.entries[0].state=C3_ISO_JOB_PUBLISHED;
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    model.entries[0].state=C3_ISO_JOB_PENDING;
    a=b=snapshot(now,(now+9500)%C3_ISO_SCHED_WRAP);
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    a=b=snapshot(now,(now+50000)%C3_ISO_SCHED_WRAP);
    model.entries[0].request.start_hus=(now+2000)%C3_ISO_SCHED_WRAP;
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,now,100,1000,1000,3075));
    model=saved;
    c3_acl_epoch_transition_begin();assert(!FIT());c3_acl_epoch_transition_end();assert(!FIT());
#undef FIT
}
int main(void){run(10000);run(C3_ISO_SCHED_WRAP-5000);puts("ACL preflight: PASS");}
