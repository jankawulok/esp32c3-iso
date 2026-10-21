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
