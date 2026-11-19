#include "c3_acl_protection.h"
#include "c3_acl_epoch.h"
static uint64_t stamp(uint32_t coarse,uint32_t fine)
{return (uint64_t)coarse*625u+fine;}
static uint64_t elapsed(uint64_t after,uint64_t before)
{return after>=before?after-before:C3_ISO_SCHED_WRAP-(before-after);}
bool c3_acl_protection_build(const c3_acl_timing_snapshot_t *a,
    const c3_acl_timing_snapshot_t *b,uint16_t handle,uint64_t now,
    uint32_t age,uint32_t setup,uint32_t tail,c3_iso_sched_block_t *out)
{
    uint8_t af,bf;
    if(!out || !age || age>20000u || now>=C3_ISO_SCHED_WRAP ||
       setup>20000u || tail>20000u ||
       !c3_acl_timing_classify(a,handle,&af) ||
       !c3_acl_timing_classify(b,handle,&bf))return false;
    if(af!=bf || !(bf&(C3_ACL_MATCH_ACTIVE_POINTER|C3_ACL_MATCH_PENDING_HEAD|
        C3_ACL_MATCH_SECONDARY_HEAD)))return false;
    const c3_coex_identity_t *x=&a->identity,*y=&b->identity;
    if(x->manager!=y->manager || x->link_env!=y->link_env || x->record!=y->record ||
       x->event_counter!=y->event_counter || x->access_address!=y->access_address ||
       x->crc_init!=y->crc_init || x->phy!=y->phy || x->control!=y->control ||
       a->scheduled_coarse!=b->scheduled_coarse || a->scheduled_fine!=b->scheduled_fine ||
       a->duration_hus!=b->duration_hus || a->priority!=b->priority || a->state_raw!=b->state_raw ||
       a->start_callback!=b->start_callback || a->cancel_callback!=b->cancel_callback ||
       a->frame_callback!=b->frame_callback)return false;
    uint64_t ac=stamp(a->captured_coarse,a->captured_fine);
    uint64_t bc=stamp(b->captured_coarse,b->captured_fine);
    if(elapsed(bc,ac)>age || elapsed(now,bc)>age || elapsed(now,ac)>age)return false;
    if(b->duration_hus>400000u || b->duration_hus+setup+tail>400000u ||
       b->duration_hus+setup+tail<625u)return false;
    uint64_t start=stamp(b->scheduled_coarse,b->scheduled_fine);
    uint64_t guarded=start>=setup?start-setup:C3_ISO_SCHED_WRAP-(setup-start);
    c3_iso_sched_block_t result={guarded,b->duration_hus+setup+tail};
    *out=result;return true;
}

bool c3_acl_protection_build_tracked(const c3_acl_timing_snapshot_t *a,
    const c3_acl_timing_snapshot_t *b,uint16_t handle,uint64_t now,
    uint32_t age,uint32_t setup,uint32_t tail,c3_iso_sched_block_t *out)
{
    uint32_t before,after;c3_iso_sched_block_t result;
    if(!a || !b || !out || !a->lifecycle_epoch || a->lifecycle_epoch!=b->lifecycle_epoch ||
       !c3_acl_epoch_current(&before) || before!=a->lifecycle_epoch ||
       !c3_acl_protection_build(a,b,handle,now,age,setup,tail,&result) ||
       !c3_acl_epoch_current(&after) || after!=before)return false;
    *out=result;return true;
}

bool c3_acl_protection_selection(const c3_iso_scheduler_t *s,uint32_t generation,
    uint8_t *first,uint8_t *omitted)
{
    if(!s || !first || !omitted || first==omitted)return false;
    if(s->count==2u) {
        if(!generation || s->generation!=generation)return false;
        const c3_iso_sched_entry_t *a=&s->entries[0],*b=&s->entries[1];
        uint64_t distance=elapsed(b->request.start_hus,a->request.start_hus);
        if(a->state!=C3_ISO_JOB_PENDING || b->state!=C3_ISO_JOB_PENDING ||
           a->request.token!=1u || b->request.token!=2u ||
           a->request.bis<1u || a->request.bis>2u || b->request.bis!=a->request.bis ||
           a->request.copy!=0u || b->request.copy!=2u ||
           a->request.payload_count>=(UINT64_C(1)<<39) ||
           b->request.payload_count!=a->request.payload_count ||
           (a->request.duration_hus!=625u && a->request.duration_hus!=3000u) || b->request.duration_hus!=3000u ||
           a->request.start_hus>=C3_ISO_SCHED_WRAP || b->request.start_hus>=C3_ISO_SCHED_WRAP ||
           distance<3000u || distance>20000u)return false;
        *first=0u;*omitted=0u;return true;
    }
    if(s->count!=1u)return c3_iso_scheduler_split_selection(s,generation,first,omitted);
    const c3_iso_sched_entry_t *e=&s->entries[0];
    if(!generation || s->generation!=generation || e->state!=C3_ISO_JOB_PENDING ||
       e->request.token!=1u || !e->request.bis || e->request.bis>2u ||
       e->request.copy>2u || e->request.payload_count>=(UINT64_C(1)<<39))return false;
    *first=0;*omitted=0;return true;
}

c3_acl_admission_result_t c3_acl_protection_check_before_anchor(const c3_iso_scheduler_t *s,uint32_t generation,
    const c3_acl_timing_snapshot_t *a,const c3_acl_timing_snapshot_t *b,
    uint16_t handle,uint64_t now,uint32_t age,uint32_t setup,uint32_t tail,uint32_t lead)
{
    c3_iso_sched_block_t protected;uint8_t first,omitted;uint32_t ticket;
    if(lead>20000u)return C3_ACL_ADMIT_ARGUMENT;
    if(!c3_acl_protection_selection(s,generation,&first,&omitted))return C3_ACL_ADMIT_SELECTION;
    if(!c3_acl_protection_build_tracked(a,b,handle,now,age,setup,tail,&protected))
        return C3_ACL_ADMIT_SNAPSHOT;
    const c3_coex_identity_t *x=&a->identity,*y=&b->identity;
    if(x->arbiter_pending!=x->link_env || y->arbiter_pending!=y->link_env ||
       x->arbiter_active || y->arbiter_active || x->arbiter_secondary || y->arbiter_secondary ||
       x->outstanding || y->outstanding || x->producer!=x->consumer || y->producer!=y->consumer)
        return C3_ACL_ADMIT_OWNERSHIP;
    uint64_t cutoff=elapsed(protected.start_hus,now);
    if(!cutoff || cutoff>=C3_ISO_SCHED_WRAP/2u)return C3_ACL_ADMIT_CUTOFF;
    /* Event span and publication lead are distinct. Keep one10ms event,
     * allowing its preparation lead before that event rather than consuming
     * the event's own horizon. Concrete ACL cutoff always takes precedence. */
    if(cutoff>20000u+lead)cutoff=20000u+lead;
    uint64_t anchor=s->entries[0].request.start_hus;
    if(anchor>=C3_ISO_SCHED_WRAP)return C3_ACL_ADMIT_GEOMETRY;
    for(unsigned i=0;i<s->count;++i) {
        const c3_iso_sched_request_t *r=&s->entries[i].request;
        if(r->start_hus>=C3_ISO_SCHED_WRAP || r->duration_hus<625u || r->duration_hus>20000u)return C3_ACL_ADMIT_GEOMETRY;
        uint64_t offset=elapsed(r->start_hus,anchor);
        if(offset>20000u || r->duration_hus>20000u-offset)return C3_ACL_ADMIT_GEOMETRY;
        if(omitted&(1u<<i))continue;
        uint64_t start=elapsed(r->start_hus,now);
        if(start<lead)return C3_ACL_ADMIT_LEAD;
        if(start>cutoff || r->duration_hus>cutoff-start)return C3_ACL_ADMIT_OVERLAP;
    }
    return c3_acl_epoch_current(&ticket) && ticket==b->lifecycle_epoch?C3_ACL_ADMIT_OK:C3_ACL_ADMIT_EPOCH;
}

bool c3_acl_protection_before_anchor(const c3_iso_scheduler_t *s,uint32_t generation,
    const c3_acl_timing_snapshot_t *a,const c3_acl_timing_snapshot_t *b,
    uint16_t handle,uint64_t now,uint32_t age,uint32_t setup,uint32_t tail,uint32_t lead)
{
    return c3_acl_protection_check_before_anchor(s,generation,a,b,handle,now,age,setup,tail,lead)==C3_ACL_ADMIT_OK;
}
