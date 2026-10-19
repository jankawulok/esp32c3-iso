#include "c3_coex_identity.h"
#include "c3_radio_jobs.h"
#include "c3_radio_group.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static c3_coex_identity_t fixture(unsigned id)
{
    c3_coex_identity_t s = {.count=9,.flags=7,.manager=0x3fcb0000,
        .link_env=0x3fcc0000,.record=0x3fcb8000};
    s.link_mask=(uint16_t)(1u<<id); s.record_id=(uint16_t)(0x0800u|id); s.link_id=(uint8_t)id;
    s.states[0]=6; s.states[id]=9;
    return s;
}
static void refused(c3_coex_identity_t s, unsigned id, unsigned jobs,
                    c3_coex_plan_result_t expected)
{
    c3_coex_backing_plan_t before, after;
    memset(&before,0xa5,sizeof before); after=before;
    assert(c3_coex_backing_plan(&s,id,jobs,&after)==expected);
    assert(memcmp(&before,&after,sizeof before)==0);
}
int main(void)
{
    c3_coex_identity_t s=fixture(2), original=s;
    c3_coex_backing_plan_t plan;
    assert(c3_coex_backing_plan(&s,2,7,&plan)==C3_COEX_PLAN_OK);
    assert(plan.count==7 && plan.mask==0x1fa);
    assert(!memcmp(&s,&original,sizeof s));
    for(unsigned i=0;i<plan.count;i++) {
        unsigned id=plan.activity[i];
        assert(id>0 && id<s.count && !s.states[id] && !(s.link_mask&(1u<<id)));
        for(unsigned j=0;j<i;j++)assert(plan.activity[j]!=id);
    }
    /* Proposed IDs compose with the actual seven-job preparation, RX identity
     * checks, program byte24 and independent native-retirement model. No RF. */
    c3_radio_jobs_t pool={0}; c3_radio_group_t group={0};
    c3_radio_job_spec_t specs[7];
    for(unsigned i=0;i<7;i++)specs[i]=(c3_radio_job_spec_t){
        .coarse=100u+4u*i,.fine=10,.activity=plan.activity[i],.subevent=(uint8_t)i,
        .bis_counter=9,.channel=(uint8_t)i,
        .bis_index=i<6?(uint8_t)(i/3u+1u):0,
        .copy_index=i<6?(uint8_t)(i%3u):0};
    assert(c3_radio_jobs_prepare_mapped(&pool,specs,7,plan.mask));
    assert(c3_radio_group_begin(&group,&pool) && c3_radio_group_acquire(&group,true));
    for(unsigned i=0;i<7;i++) {
        uint32_t token=pool.jobs[i].token;
        uint8_t image[C3_RADIO_PROGRAM_BYTES]; c3_radio_job_action_t action;
        assert(c3_radio_jobs_program_image(&pool,token,0x40380000,750,5,image));
        assert(image[24]==plan.activity[i] && image[24]!=2);
        assert(c3_radio_jobs_queued(&pool,token));
        assert(!c3_radio_jobs_rx_claim(&pool,token,1,2));
        assert(c3_radio_jobs_rx_claim(&pool,token,1,plan.activity[i]));
        assert(c3_radio_jobs_frame(&pool,token,0,&action));
        assert(action.activity==plan.activity[i]);
        assert(!c3_radio_jobs_released(&pool,token,true));
        assert(c3_radio_jobs_rx_retired(&pool,token,2));
        assert(c3_radio_group_eof(&group,&pool,token,0));
        assert(c3_radio_group_retire(&group,&pool,token,true));
    }
    assert(c3_radio_group_can_release(&group,&pool));
    assert(c3_radio_group_released(&group,&pool,true));
    s=fixture(1); assert(c3_coex_backing_plan(&s,1,7,&plan)==C3_COEX_PLAN_OK && plan.mask==0x1fc);
    s=fixture(8); assert(c3_coex_backing_plan(&s,8,7,&plan)==C3_COEX_PLAN_OK && plan.mask==0xfe);
    refused(fixture(0),0,7,C3_COEX_PLAN_TEMPLATE);
    s=fixture(2); s.count=8; refused(s,2,7,C3_COEX_PLAN_CAPACITY);
    s=fixture(2); s.states[4]=14; refused(s,2,7,C3_COEX_PLAN_CAPACITY);
    assert(c3_coex_backing_plan(&s,2,6,&plan)==C3_COEX_PLAN_OK && !(plan.mask&(1u<<4)));
    s=fixture(2); s.flags=3; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.link_mask|=8; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.record_id=1; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.record_id=2; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.record_id|=0x1000; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.link_id=1; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.states[2]=0; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    s=fixture(2); s.count=11; refused(s,2,7,C3_COEX_PLAN_IDENTITY);
    refused(fixture(2),10,7,C3_COEX_PLAN_IDENTITY);
    refused(fixture(2),2,8,C3_COEX_PLAN_ARGUMENT);
    assert(c3_coex_backing_plan(NULL,2,7,&plan)==C3_COEX_PLAN_ARGUMENT);
    assert(c3_coex_backing_plan(&s,2,7,NULL)==C3_COEX_PLAN_ARGUMENT);
    s=fixture(2); original=s;
    s.event_counter=65535;s.phy=3;s.window=40;
    assert(c3_coex_same_acl(&s,&original,2)); /* Mutable observations may move. */
    s.access_address=1;assert(!c3_coex_same_acl(&s,&original,2));s=original;
    s.crc_init=1;assert(!c3_coex_same_acl(&s,&original,2));s=original;
    s.link_env+=4;assert(!c3_coex_same_acl(&s,&original,2));
    assert(!c3_coex_same_acl(NULL,&original,2));
    /* Physical record availability is independent of job ordering. Validate
     * all existing layouts against every potential non-template ACL ID. */
    for(unsigned acl=1u;acl<9u;++acl)for(unsigned base=1u;base<=3u;++base) {
        uint8_t ids[7];bool conflict=false;
        s=fixture(acl);
        for(unsigned i=0;i<7u;++i) {
            ids[i]=c3_radio_jobs_dual_activity(base,i);
            conflict|=ids[i]==acl;
        }
        c3_coex_backing_plan_t ordered,before;
        memset(&ordered,0xa5,sizeof ordered);before=ordered;
        c3_coex_plan_result_t rc=c3_coex_backing_ordered(&s,acl,ids,7,&ordered);
        assert(rc==(conflict?C3_COEX_PLAN_MAP:C3_COEX_PLAN_OK));
        if(conflict)assert(!memcmp(&ordered,&before,sizeof ordered));
        else {
            assert(ordered.count==7 && !memcmp(ordered.activity,ids,7));
            assert(!(ordered.mask&(1u<<acl)));
        }
    }
    uint8_t map2[7]={2,3,8,4,5,6,7};
    s=fixture(1);
    assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_OK);
    assert(plan.mask==0x1fc && !memcmp(plan.activity,map2,7));
    /* Extra free backing does not force the ascending planner's subset. */
    s.count=10;map2[2]=9;
    assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_OK);
    map2[2]=8;
    c3_coex_backing_plan_t before=plan;
    map2[1]=2;
    assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_MAP);
    assert(!memcmp(&plan,&before,sizeof plan));map2[1]=3;
    map2[2]=0;assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_MAP);
    map2[2]=10;assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_MAP);
    map2[2]=8;s.states[8]=14;
    assert(c3_coex_backing_ordered(&s,1,map2,7,&plan)==C3_COEX_PLAN_MAP);
    assert(c3_coex_backing_ordered(&s,1,NULL,7,&plan)==C3_COEX_PLAN_ARGUMENT);
    assert(c3_coex_backing_ordered(&s,1,map2,7,NULL)==C3_COEX_PLAN_ARGUMENT);
    assert(c3_coex_backing_ordered(NULL,1,map2,7,&plan)==C3_COEX_PLAN_ARGUMENT);
    puts("coex_identity: PASS (read-only proposal, no admission)");
}
