#include "c3_acl_protection.h"
#include "c3_acl_epoch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_acl_timing_snapshot_t fixture(void)
{
    c3_acl_timing_snapshot_t s={.captured_coarse=100,.captured_fine=0,
        .scheduled_coarse=110,.scheduled_fine=0,.duration_hus=2000,
        .start_callback=1,.cancel_callback=2,.frame_callback=3};
    s.identity=(c3_coex_identity_t){.count=5,.flags=7,.manager=0x1000,
        .link_env=0x2000,.record=0x3000,.link_mask=2,.link_id=1,.record_id=0x801};
    s.identity.states[1]=9;s.identity.arbiter_pending=s.identity.link_env;return s;
}
int main(void)
{
    c3_acl_timing_snapshot_t a=fixture(),b=a;c3_iso_sched_block_t out;
    b.captured_fine=100;
    assert(c3_acl_protection_build(&a,&b,1,62700,500,1000,500,&out));
    assert(out.start_hus==67750 && out.duration_hus==3500);
    c3_iso_sched_block_t saved=out;
#define REJECT(change) do {b=a;change;assert(!c3_acl_protection_build(&a,&b,1,62700,500,1000,500,&out));assert(!memcmp(&out,&saved,sizeof(out)));}while(0)
    REJECT(b.identity.event_counter++);
    REJECT(b.identity.arbiter_pending=0);
    REJECT(b.identity.arbiter_pending=0;b.identity.arbiter_active=b.identity.link_env);
    REJECT(b.scheduled_fine++);
    REJECT(b.duration_hus++);
    REJECT(b.identity.link_env+=4);
    REJECT(b.start_callback++);
    REJECT(b.priority++);
    REJECT(b.identity.access_address++);
    REJECT(b.identity.phy++);
    REJECT(b.captured_coarse=99);
    REJECT(b.captured_coarse=102);
    REJECT(b.identity.states[1]=0);
    b=a;assert(!c3_acl_protection_build(&a,&b,1,63001,500,0,0,&out));
    assert(!c3_acl_protection_build(&a,&b,1,62700,0,0,0,&out));
    a.captured_coarse=0x0fffffff;a.captured_fine=600;
    a.scheduled_coarse=0;a.scheduled_fine=100;b=a;b.captured_coarse=0;b.captured_fine=10;
    assert(c3_acl_protection_build(&a,&b,1,20,100,200,0,&out));
    assert(out.start_hus==C3_ISO_SCHED_WRAP-100 && out.duration_hus==2200);
    a=fixture();b=a;
    assert(!c3_acl_protection_build_tracked(&a,&b,1,62700,500,1000,500,&out));
    assert(c3_acl_epoch_current(&a.lifecycle_epoch));b.lifecycle_epoch=a.lifecycle_epoch;
    assert(c3_acl_protection_build_tracked(&a,&b,1,62700,500,1000,500,&out));
    saved=out;c3_acl_epoch_transition_begin();
    assert(!c3_acl_protection_build_tracked(&a,&b,1,62700,500,1000,500,&out));
    c3_acl_epoch_transition_end();
    assert(!c3_acl_protection_build_tracked(&a,&b,1,62700,500,1000,500,&out));
    assert(!memcmp(&out,&saved,sizeof(out)));
    /* A narrowly shaped forced-first-omitted/third-RX probe can be admitted
     * as two native reservations, both before one observed ACL anchor. */
    c3_iso_scheduler_t model={0};
    c3_iso_sched_request_t pair[2]={
        {.start_hus=66000,.duration_hus=625,.token=1,.bis=1,.copy=0,.payload_count=123},
        {.start_hus=70792,.duration_hus=3000,.token=2,.bis=1,.copy=2,.payload_count=123}};
    a=fixture();a.scheduled_coarse=130;
    assert(c3_acl_epoch_current(&a.lifecycle_epoch));b=a;
    assert(c3_iso_scheduler_load(&model,1,pair,2,NULL,0,62500,3075));
    uint8_t first=99,omitted=99;
    assert(c3_acl_protection_selection(&model,1,&first,&omitted));
    assert(first==0 && omitted==0);
    assert(c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,2500,2500,3075));
    /* Diagnostic classification shares the same evaluator as admission. */
    assert(c3_acl_protection_check_before_anchor(&model,1,&a,&b,1,62500,2000,2500,2500,3075)==C3_ACL_ADMIT_OK);
    assert(c3_acl_protection_check_before_anchor(&model,1,&a,&b,1,63000,2000,2500,2500,3075)==C3_ACL_ADMIT_LEAD);
    assert(c3_acl_protection_check_before_anchor(&model,2,&a,&b,1,62500,2000,2500,2500,3075)==C3_ACL_ADMIT_SELECTION);
    assert(c3_acl_protection_check_before_anchor(&model,1,&a,&b,1,62500,2000,2500,2500,20001)==C3_ACL_ADMIT_ARGUMENT);
    c3_acl_timing_snapshot_t occupied=a;occupied.identity.arbiter_active=occupied.identity.link_env;
    assert(c3_acl_protection_check_before_anchor(&model,1,&occupied,&occupied,1,62500,2000,2500,2500,3075)==C3_ACL_ADMIT_OWNERSHIP);
    c3_acl_timing_snapshot_t stale=a;stale.lifecycle_epoch++;
    assert(c3_acl_protection_check_before_anchor(&model,1,&stale,&stale,1,62500,2000,2500,2500,3075)==C3_ACL_ADMIT_SNAPSHOT);
    /* Same pair fits only the newly opened 250us admission strip. */
    b=a;b.scheduled_coarse=a.scheduled_coarse=122;
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,2500,2500,3075));
    assert(c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,2000,2500,3075));
    b=a;b.scheduled_coarse=a.scheduled_coarse=120;
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,2000,2500,3075));
    assert(c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,1000,1000,3075));
    b=a;b.scheduled_coarse=a.scheduled_coarse=115; /* Tail crosses protected ACL. */
    assert(!c3_acl_protection_before_anchor(&model,1,&a,&b,1,62500,2000,2500,2500,3075));
    c3_iso_scheduler_t lone={0};c3_iso_sched_request_t primary=pair[0];primary.duration_hus=3000;
    assert(c3_iso_scheduler_load(&lone,1,&primary,1,NULL,0,62500,3075));
    assert(c3_acl_protection_before_anchor(&lone,1,&a,&b,1,62500,2000,2500,2500,3075));
    model.entries[1].request.bis=2;
    assert(!c3_acl_protection_selection(&model,1,&first,&omitted));
    model.entries[1].request.bis=1;model.entries[1].request.payload_count++;
    assert(!c3_acl_protection_selection(&model,1,&first,&omitted));
    model.entries[1].request.payload_count=123;model.entries[1].state=C3_ISO_JOB_ACTIVE;
    assert(!c3_acl_protection_selection(&model,1,&first,&omitted));
    model.entries[1].state=C3_ISO_JOB_PENDING;model.entries[0].request.duration_hus=3000;
    assert(c3_acl_protection_selection(&model,1,&first,&omitted));
    model.entries[0].request.duration_hus=3001;
    assert(!c3_acl_protection_selection(&model,1,&first,&omitted));

    /* Bounded BIS1->BIS2 stereo pairs (duration=3000/3000) are admitted under ACL protection. */
    c3_iso_scheduler_t stereo={0};
    c3_iso_sched_request_t stereo_pair[2]={
        {.start_hus=66000,.duration_hus=3000,.token=1,.bis=1,.copy=0,.payload_count=456},
        {.start_hus=73188,.duration_hus=3000,.token=2,.bis=2,.copy=0,.payload_count=456}};
    a=fixture();a.scheduled_coarse=135;
    assert(c3_acl_epoch_current(&a.lifecycle_epoch));b=a;
    assert(c3_iso_scheduler_load(&stereo,1,stereo_pair,2,NULL,0,62500,3075));
    assert(c3_acl_protection_selection(&stereo,1,&first,&omitted));
    assert(first==0 && omitted==0);
    assert(c3_acl_protection_check_before_anchor(&stereo,1,&a,&b,1,62500,2000,2500,2500,3075)==C3_ACL_ADMIT_OK);
    stereo.entries[0].request.copy=1;stereo.entries[1].request.copy=0;
    assert(c3_acl_protection_selection(&stereo,1,&first,&omitted));
    stereo.entries[0].request.copy=2;stereo.entries[1].request.copy=1;
    assert(c3_acl_protection_selection(&stereo,1,&first,&omitted));
    /* Negative stereo pair checks. */
    stereo.entries[0].request.bis=2;stereo.entries[1].request.bis=1;
    assert(!c3_acl_protection_selection(&stereo,1,&first,&omitted));
    stereo.entries[0].request.bis=1;stereo.entries[1].request.bis=2;
    stereo.entries[0].request.duration_hus=625;
    assert(!c3_acl_protection_selection(&stereo,1,&first,&omitted));
    stereo.entries[0].request.duration_hus=3000;
    stereo.entries[1].request.start_hus=68999;
    assert(!c3_acl_protection_selection(&stereo,1,&first,&omitted));
    stereo.entries[1].request.start_hus=73188;
    stereo.entries[1].request.payload_count=457;
    assert(!c3_acl_protection_selection(&stereo,1,&first,&omitted));
    puts("ACL protection: PASS");
}
