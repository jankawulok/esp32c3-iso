#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void run(uint64_t base)
{
    c3_iso_scheduler_t s={0},before;
    c3_iso_sched_request_t r[3]={0};
    for(unsigned i=0;i<3;++i)r[i]=(c3_iso_sched_request_t){
        .start_hus=(base+3000+i*3000)%C3_ISO_SCHED_WRAP,
        .duration_hus=1000,.token=i+1,.bis=1,.copy=i,.payload_count=77};
    assert(c3_iso_scheduler_load(&s,1,r,3,NULL,0,base,0));
    c3_iso_sched_block_t b={r[0].start_hus,1000};
    assert(c3_iso_scheduler_protect(&s,1,&b,1,base));
    assert(s.entries[0].state==C3_ISO_JOB_BLOCKED);
    c3_iso_sched_request_t next;
    assert(c3_iso_scheduler_peek(&s,base,0,&next) && next.token==2);
    assert(c3_iso_scheduler_publish_at(&s,1,2,base,0));
    before=s;
    c3_iso_sched_block_t pair[2]={{r[2].start_hus,1000},{r[1].start_hus,1000}};
    assert(!c3_iso_scheduler_protect(&s,1,pair,2,base));
    assert(!memcmp(&s,&before,sizeof(s)));
    assert(c3_iso_scheduler_activate(&s,1,2));
    before=s;assert(!c3_iso_scheduler_protect(&s,1,pair,2,base));
    assert(!memcmp(&s,&before,sizeof(s)));
    assert(c3_iso_scheduler_uncertain(&s,1,2));
    before=s;assert(!c3_iso_scheduler_protect(&s,1,pair,2,base));
    assert(!memcmp(&s,&before,sizeof(s)));
    assert(c3_iso_scheduler_retire(&s,1,2,true));
    assert(c3_iso_scheduler_protect(&s,1,pair,2,base));
    assert(s.entries[2].state==C3_ISO_JOB_BLOCKED);
    assert(c3_iso_scheduler_protect(&s,1,NULL,0,base));
    assert(s.entries[0].state==C3_ISO_JOB_BLOCKED);
    before=s;
    assert(!c3_iso_scheduler_protect(&s,2,&b,1,base));
    b.duration_hus=624;assert(!c3_iso_scheduler_protect(&s,1,&b,1,base));
    assert(!memcmp(&s,&before,sizeof(s)));
    /* Touching endpoints do not overlap. */
    s=(c3_iso_scheduler_t){0};assert(c3_iso_scheduler_load(&s,1,r,3,NULL,0,base,0));
    b=(c3_iso_sched_block_t){(r[0].start_hus+1000)%C3_ISO_SCHED_WRAP,625};
    assert(c3_iso_scheduler_protect(&s,1,&b,1,base));
    assert(s.entries[0].state==C3_ISO_JOB_PENDING);
}
static void stereo(void)
{
    c3_iso_scheduler_t s={0};c3_iso_sched_request_t r[7]={0};
    for(unsigned i=0;i<7;++i)r[i]=(c3_iso_sched_request_t){
        .start_hus=10000+i*2400,.duration_hus=2300,.token=i+1,
        .bis=i<6?i/3+1:0,.copy=i<6?i%3:0,.payload_count=500};
    assert(c3_iso_scheduler_load(&s,1,r,7,NULL,0,5000,0));
    c3_iso_sched_block_t b[2]={{10000,2300},{17200,2300}};
    assert(c3_iso_scheduler_protect(&s,1,b,2,5000));
    assert(s.entries[0].state==C3_ISO_JOB_BLOCKED);
    assert(s.entries[3].state==C3_ISO_JOB_BLOCKED);
    c3_iso_sched_request_t next;
    assert(c3_iso_scheduler_peek(&s,5000,0,&next) && next.token==2);
    assert(s.entries[4].state==C3_ISO_JOB_PENDING);
    assert(s.entries[6].state==C3_ISO_JOB_PENDING);
}
static void selections(void)
{
    for(unsigned mask=0;mask<128;++mask) {
        c3_iso_scheduler_t s={.count=7,.generation=9};
        for(unsigned i=0;i<7;++i) {
            s.entries[i].request=(c3_iso_sched_request_t){.token=i+1,
                .bis=i<6?i/3+1:0,.copy=i<6?i%3:0,.payload_count=99};
            s.entries[i].state=(mask&(1u<<i))?C3_ISO_JOB_BLOCKED:C3_ISO_JOB_PENDING;
        }
        c3_iso_scheduler_t before=s;uint8_t first=99,omitted=99;
        bool valid=(mask&7u)!=7u && (mask&0x38u)!=0x38u && !(mask&0x40u);
        assert(c3_iso_scheduler_split_selection(&s,9,&first,&omitted)==valid);
        assert(!memcmp(&s,&before,sizeof(s)));
        if(valid) {
            assert(omitted==mask && first<3 && !(mask&(1u<<first)));
            for(unsigned i=0;i<first;++i)assert(mask&(1u<<i));
        } else assert(first==99 && omitted==99);
        const c3_iso_job_state_t owned[]={C3_ISO_JOB_PUBLISHED,C3_ISO_JOB_ACTIVE,C3_ISO_JOB_DISPATCHED,C3_ISO_JOB_UNCERTAIN};
        for(unsigned i=0;i<7;++i)for(unsigned j=0;j<sizeof owned/sizeof owned[0];++j) {
            s=before;s.entries[i].state=owned[j];first=omitted=99;
            assert(!c3_iso_scheduler_split_selection(&s,9,&first,&omitted));
            assert(first==99 && omitted==99);
        }
        s=before;
        for(unsigned i=0;i<7;++i)if(mask&(1u<<i))
            s.entries[i].state=i%2?C3_ISO_JOB_EXPIRED:C3_ISO_JOB_CANCELED;
        first=omitted=99;
        assert(c3_iso_scheduler_split_selection(&s,9,&first,&omitted)==valid);
        if(valid)assert(omitted==mask);else assert(first==99 && omitted==99);
        s=before;first=omitted=99;
        assert(!c3_iso_scheduler_split_selection(&s,8,&first,&omitted));
        s.entries[6].request.payload_count++;
        assert(!c3_iso_scheduler_split_selection(&s,9,&first,&omitted));
        s=before;s.entries[4].request.token=1;
        assert(!c3_iso_scheduler_split_selection(&s,9,&first,&omitted));
        assert(first==99 && omitted==99);
    }
}
int main(void){run(10000);run(C3_ISO_SCHED_WRAP-4000);stereo();selections();puts("scheduler protection: PASS");}
