#include "c3_acl_timing.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_acl_timing_snapshot_t make(void)
{
    c3_acl_timing_snapshot_t s={.captured_coarse=100,.captured_fine=624,
        .scheduled_coarse=101,.scheduled_fine=0,.duration_hus=2000,
        .start_callback=0x40381000,.cancel_callback=0x40382000,.frame_callback=0x40002000};
    s.identity=(c3_coex_identity_t){.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcb1000,.record=0x3fcb2000,.link_mask=4,.link_id=2,.record_id=0x802};
    s.identity.states[2]=9;return s;
}
int main(void)
{
    c3_acl_timing_snapshot_t s=make();uint8_t flags=99;
    assert(c3_acl_timing_classify(&s,2,&flags) && !flags);
    s.identity.arbiter_active=s.identity.link_env;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==C3_ACL_MATCH_ACTIVE_POINTER);
    /* ACL start is latest, but BIS packet queue head must not become ACL. */
    s.identity.outstanding=2;s.identity.head_valid=1;
    s.identity.queue_callback=0x40383000;s.identity.queue_context=2;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==C3_ACL_MATCH_ACTIVE_POINTER);
    s.identity.queue_callback=s.frame_callback;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==(C3_ACL_MATCH_ACTIVE_POINTER|C3_ACL_MATCH_RADIO_HEAD));
    /* Conversely a later BIS dispatch does not steal the native ACL head. */
    s.identity.arbiter_active=0x3fcb3000;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==C3_ACL_MATCH_RADIO_HEAD);
    s.identity.queue_context=3;
    assert(c3_acl_timing_classify(&s,2,&flags) && !flags);
    s.identity.queue_context=2;s.identity.head_valid=2;
    assert(c3_acl_timing_classify(&s,2,&flags) && !flags);
    s.identity.head_valid=1;s.identity.outstanding=0;
    assert(c3_acl_timing_classify(&s,2,&flags) && !flags);
    s=make();s.identity.arbiter_pending=s.identity.link_env;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==C3_ACL_MATCH_PENDING_HEAD);
    s.identity.arbiter_pending=0;s.identity.arbiter_secondary=s.identity.link_env;
    assert(c3_acl_timing_classify(&s,2,&flags) && flags==C3_ACL_MATCH_SECONDARY_HEAD);
    s=make();c3_acl_timing_snapshot_t good=s;
#define REJECT(change) do {s=good;change;flags=99;assert(!c3_acl_timing_classify(&s,2,&flags) && flags==99);} while(0)
    REJECT(s.identity.flags=3);
    REJECT(s.identity.link_env|=2u);
    REJECT(s.identity.link_id=3);
    REJECT(s.identity.link_mask|=8);
    REJECT(s.identity.record_id=2);
    REJECT(s.identity.states[2]=0);
    REJECT(s.captured_fine=625);
    REJECT(s.scheduled_coarse=0x10000000u);
    REJECT(s.duration_hus=0);
    REJECT(s.frame_callback=0);
    REJECT(s.identity.consumer=16);
    REJECT(s.identity.outstanding=17);
    assert(!c3_acl_timing_classify(&good,10,&flags));
    assert(!c3_acl_timing_classify(NULL,2,&flags));
    assert(!c3_acl_timing_classify(&good,2,NULL));
    puts("acl_timing: PASS (attribution only; no admission)");
}
