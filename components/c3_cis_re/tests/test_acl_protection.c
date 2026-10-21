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
    puts("ACL protection: PASS");
}
