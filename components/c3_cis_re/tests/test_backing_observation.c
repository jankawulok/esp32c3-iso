#include "c3_backing_observation.h"
#include "c3_radio_jobs.h"
#include <assert.h>
#include <stdio.h>
static const uint8_t ids[7]={2,3,8,4,5,6,7};
static c3_backing_observation_t fixture(void)
{
    c3_backing_observation_t s={.source=0x3fcb3000,.source_identity=0x800,.count=7};
    s.before=(c3_coex_identity_t){.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcc0000,.record=0x3fcb305a,.link_id=1,.record_id=0x801,
        .link_mask=2,.access_address=0x12345678,.crc_init=0xabcdef};
    s.before.states[0]=6;s.before.states[1]=9;s.after=s.before;
    for(unsigned i=0;i<7u;++i)s.targets[i]=(c3_rx_record_target_t){
        .address=s.source+90u*ids[i],.native_identity=(uint16_t)(0x800u|ids[i]),.activity=ids[i]};
    return s;
}
static void refused(c3_backing_observation_t s)
{
    uint16_t mask=0xa55a;
    assert(!c3_backing_observation_validate(&s,1,ids,7,&mask));assert(mask==0xa55a);
}
int main(void)
{
    c3_backing_observation_t a=fixture(),b=a;uint16_t mask=0;
    assert(c3_backing_observation_validate(&a,1,ids,7,&mask) && mask==0x1fc);
    /* Only layout 2 matches the staged seven-record ACL-preserving order. */
    for (unsigned layout = 1; layout <= 3; ++layout) {
        uint8_t jobs[7];
        for (unsigned i = 0; i < 7; ++i)
            jobs[i] = c3_radio_jobs_dual_activity(layout, i);
        assert(c3_backing_observation_validate(&a, 1, jobs, 7, &mask) ==
               (layout == 2));
    }
    b.before.event_counter=65535;b.after.event_counter=0;
    b.before.phy=3;b.after.phy=1;b.after.arbiter_active=123;
    assert(c3_backing_observation_same(&a,&b,1,ids,7));
    b=a;b.before.states[0]=b.after.states[0]=0;
    assert(c3_backing_observation_validate(&b,1,ids,7,&mask));
    assert(!c3_coex_freeze_candidate(&b.before,1)); /* Radio gate unchanged. */
    assert(!c3_backing_observation_same(&a,&b,1,ids,7));
    b.after.states[0]=6;refused(b);
    b=a;b.after.access_address++;refused(b);
    b=a;b.after.states[8]=1;refused(b);
    b=a;b.targets[0].state=1;refused(b);
    b=a;b.targets[0].native_identity=0x803;refused(b);
    b=a;b.targets[0].address=a.before.record;refused(b); /* Foreign ACL backing. */
    b=a;b.targets[0].address=a.before.record+2;refused(b); /* Partial alias. */
    b=a;b.targets[0].address=a.source;refused(b);
    b=a;b.targets[0].address=b.targets[1].address+2;refused(b);
    b=a;b.targets[0].address=0xffffffffu;refused(b);
    b=a;b.source=a.before.record;refused(b);
    b=a;b.source_identity=0x801;refused(b);
    b=a;b.count=6;refused(b);
    b=a;b.before.record=b.after.record=0xffffffffu;refused(b);
    b=a;b.targets[0].activity=3;b.targets[1].activity=2;refused(b);
    /* Individually valid observations may still have lost backing continuity. */
    b=a;b.targets[0].address+=0x1000;
    assert(c3_backing_observation_validate(&b,1,ids,7,&mask));
    assert(!c3_backing_observation_same(&a,&b,1,ids,7));
    b=a;b.targets[0].native_identity^=0x1000;
    assert(c3_backing_observation_validate(&b,1,ids,7,&mask));
    assert(!c3_backing_observation_same(&a,&b,1,ids,7));
    b=a;b.source_identity^=0x1000;
    assert(!c3_backing_observation_same(&a,&b,1,ids,7));
    assert(!c3_backing_observation_validate(NULL,1,ids,7,&mask));
    assert(!c3_backing_observation_validate(&a,1,NULL,7,&mask));
    assert(!c3_backing_observation_validate(&a,1,ids,7,NULL));
    assert(!c3_backing_observation_validate(&a,1,ids,8,&mask));
    assert(!c3_backing_observation_same(&a,NULL,1,ids,7));
    puts("backing observation: PASS (observation only, no native reservation)");
}
