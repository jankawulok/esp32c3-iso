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

static bool valid_rmt_dur(uint32_t d)
{return d>=1750u && d<=1900u;}
bool c3_acl_protection_selection(const c3_iso_scheduler_t *s,uint32_t generation,
    uint8_t *first,uint8_t *omitted)
{
    if(!s || !first || !omitted || first==omitted)return false;
    if(s->count==2u) {
        if(!generation || s->generation!=generation)return false;
        const c3_iso_sched_entry_t *a=&s->entries[0],*b=&s->entries[1];
        uint64_t distance=elapsed(b->request.start_hus,a->request.start_hus);
        bool same_bis_pair=a->request.bis>=1u && a->request.bis<=2u && b->request.bis==a->request.bis &&
            a->request.copy==0u && b->request.copy==2u &&
            (a->request.duration_hus==625u || a->request.duration_hus==3000u) &&
            b->request.duration_hus==3000u;
        bool stereo_bis_pair=a->request.bis==1u && b->request.bis==2u &&
            a->request.copy<3u && b->request.copy<3u &&
            (valid_rmt_dur(a->request.duration_hus) || a->request.duration_hus==3000u) &&
            (valid_rmt_dur(b->request.duration_hus) || b->request.duration_hus==3000u);
        uint64_t min_dist=(valid_rmt_dur(a->request.duration_hus) && valid_rmt_dur(b->request.duration_hus))
            ?a->request.duration_hus:3000u;
        if(a->state!=C3_ISO_JOB_PENDING || b->state!=C3_ISO_JOB_PENDING ||
           a->request.token!=1u || b->request.token!=2u ||
           (!same_bis_pair && !stereo_bis_pair) ||
           a->request.payload_count>=(UINT64_C(1)<<39) ||
           b->request.payload_count!=a->request.payload_count ||
           a->request.start_hus>=C3_ISO_SCHED_WRAP || b->request.start_hus>=C3_ISO_SCHED_WRAP ||
           distance<min_dist || distance>20000u)return false;
        *first=0u;*omitted=0u;return true;
    }
    if(s->count==3u || s->count==4u || s->count==6u) {
        if(!generation || s->generation!=generation)return false;
        const c3_iso_sched_entry_t *e=s->entries;
        uint8_t bis=e[0].request.bis;
        if(bis<1u || bis>2u || e[0].request.payload_count>=(UINT64_C(1)<<39))goto split_check;
        if(s->count==3u && bis==1u && (e[1].request.bis==2u || e[2].request.bis==2u)) {
            /* Strided 3-slot dual-BIS batch (e.g. [B1c0,B1c1,B2c2], [B1c0,B2c1,B2c2],
             * [B1c0,B1c2,B2c1]) for tight Max_PDU==SDU commercial broadcasts. */
            bool strided=true;
            bool seen[2]={false,false};
            int8_t prev_copy[2]={-1,-1};
            for(unsigned i=0u;i<3u && strided;++i) {
                uint8_t b=e[i].request.bis;
                uint8_t c=e[i].request.copy;
                if(e[i].state!=C3_ISO_JOB_PENDING || b<1u || b>2u || c>=3u ||
                   (int8_t)c<=prev_copy[b-1u] || e[i].request.token!=i+1u ||
                   !valid_rmt_dur(e[i].request.duration_hus) ||
                   e[i].request.payload_count!=e[0].request.payload_count ||
                   e[i].request.start_hus>=C3_ISO_SCHED_WRAP)strided=false;
                else {
                    prev_copy[b-1u]=(int8_t)c;
                    seen[b-1u]=true;
                }
                if(i>0u && strided) {
                    uint64_t dist=elapsed(e[i].request.start_hus,e[i-1u].request.start_hus);
                    if(dist<e[i-1u].request.duration_hus || dist>10000u)strided=false;
                }
            }
            if(strided && seen[0] && seen[1] &&
               elapsed(e[2].request.start_hus,e[0].request.start_hus)<=20000u) {
                *first=0u;*omitted=0u;return true;
            }
        }
        if((s->count==4u || s->count==6u) && bis==1u && e[1].request.bis==2u) {
            bool ilv=true;
            for(unsigned i=0u;i<s->count && ilv;++i) {
                if(e[i].state!=C3_ISO_JOB_PENDING ||
                   e[i].request.bis!=(uint8_t)((i&1u)+1u) ||
                   e[i].request.copy!=(uint8_t)(i>>1) ||
                   e[i].request.token!=i+1u ||
                   !valid_rmt_dur(e[i].request.duration_hus) ||
                   e[i].request.payload_count!=e[0].request.payload_count ||
                   e[i].request.start_hus>=C3_ISO_SCHED_WRAP)ilv=false;
                if(i>0u && ilv) {
                    uint64_t dist=elapsed(e[i].request.start_hus,e[i-1u].request.start_hus);
                    if(dist<e[i-1u].request.duration_hus || dist>10000u)ilv=false;
                }
            }
            if(ilv && elapsed(e[s->count-1u].request.start_hus,e[0].request.start_hus)<=20000u) {
                *first=0u;*omitted=0u;return true;
            }
        }
        bool narrow=true;
        for(unsigned i=0u;i<3u && narrow;++i) {
            if(e[i].state!=C3_ISO_JOB_PENDING || e[i].request.bis!=bis ||
               e[i].request.copy!=i || e[i].request.token!=i+1u ||
               !valid_rmt_dur(e[i].request.duration_hus) ||
               e[i].request.payload_count!=e[0].request.payload_count ||
               e[i].request.start_hus>=C3_ISO_SCHED_WRAP)narrow=false;
            if(i>0u && narrow) {
                uint64_t dist=elapsed(e[i].request.start_hus,e[i-1u].request.start_hus);
                uint64_t max_dist=(s->count==3u)?10000u:6000u;
                if(dist<e[i-1u].request.duration_hus || dist>max_dist)narrow=false;
            }
        }
        if(narrow && s->count==3u && elapsed(e[2].request.start_hus,e[0].request.start_hus)>20000u)
            narrow=false;
        if(narrow && s->count==4u) {
            uint64_t dist32=elapsed(e[3].request.start_hus,e[2].request.start_hus);
            uint64_t dist30=elapsed(e[3].request.start_hus,e[0].request.start_hus);
            if(bis!=1u || e[3].state!=C3_ISO_JOB_PENDING || e[3].request.bis!=2u ||
               e[3].request.copy>=3u || e[3].request.token!=4u ||
               (!valid_rmt_dur(e[3].request.duration_hus) && e[3].request.duration_hus!=3000u) ||
               e[3].request.payload_count!=e[0].request.payload_count ||
               e[3].request.start_hus>=C3_ISO_SCHED_WRAP ||
               dist32<e[2].request.duration_hus || dist30>20000u)narrow=false;
        } else if(narrow && s->count==6u) {
            if(bis!=1u)narrow=false;
            for(unsigned i=3u;i<6u && narrow;++i) {
                if(e[i].state!=C3_ISO_JOB_PENDING || e[i].request.bis!=2u ||
                   e[i].request.copy!=(i-3u) || e[i].request.token!=i+1u ||
                   !valid_rmt_dur(e[i].request.duration_hus) ||
                   e[i].request.payload_count!=e[0].request.payload_count ||
                   e[i].request.start_hus>=C3_ISO_SCHED_WRAP)narrow=false;
                if(narrow) {
                    uint64_t dist=elapsed(e[i].request.start_hus,e[i-1u].request.start_hus);
                    if(i==3u ? (dist<e[i-1u].request.duration_hus || dist>=C3_ISO_SCHED_WRAP/2u)
                             : (dist<e[i-1u].request.duration_hus || dist>6000u))narrow=false;
                }
            }
            if(narrow && elapsed(e[5].request.start_hus,e[0].request.start_hus)>20000u)narrow=false;
        }
        if(narrow){*first=0u;*omitted=0u;return true;}
    }
split_check:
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
    uint64_t anchor=s->entries[0].request.start_hus;
    if(anchor>=C3_ISO_SCHED_WRAP)return C3_ACL_ADMIT_GEOMETRY;
    /* Event span and publication lead are distinct. Keep one 10ms event,
     * allowing its preparation lead before that event rather than consuming
     * the event's own horizon. For 6-node dual-3-copy batches whose first node
     * already sits well inside lead, allow 20000 HUS from that anchor so BIS2
     * copy 3 is not clipped by lead. Concrete ACL cutoff always takes precedence. */
    uint64_t anchor_lead=elapsed(anchor,now);
    uint64_t horizon=(s->count==6u && anchor_lead<20000u)?(20000u+anchor_lead):(20000u+lead);
    if(cutoff>horizon)cutoff=horizon;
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
