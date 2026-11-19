#include "c3_sched_rt.h"
#include "c3_acl_timing.h"
C3_SCHED_RT bool c3_acl_timing_classify(const c3_acl_timing_snapshot_t *s,uint16_t handle,uint8_t *out)
{
    if(!s || !out || !s->identity.count || s->identity.count>10u || handle>=s->identity.count)return false;
    const c3_coex_identity_t *i=&s->identity;
    if(i->flags!=(C3_COEX_ID_MANAGER|C3_COEX_ID_LINK|C3_COEX_ID_RECORD) ||
       !i->manager || !i->link_env || (i->link_env&3u) || !i->record || (i->record&1u) ||
       i->link_mask!=(uint16_t)(1u<<handle) || i->link_id!=handle ||
       i->record_id!=(uint16_t)(0x0800u|handle) || i->states[handle]!=9u ||
       s->captured_coarse>0x0fffffffu || s->captured_fine>=625u ||
       s->scheduled_coarse>0x0fffffffu || s->scheduled_fine>=625u ||
       !s->duration_hus || !s->start_callback || !s->cancel_callback || !s->frame_callback ||
       i->consumer>=16u || i->producer>=16u || i->outstanding>16u)return false;
    uint8_t flags=0u;
    if(i->arbiter_active==i->link_env)flags|=C3_ACL_MATCH_ACTIVE_POINTER;
    if(i->arbiter_pending==i->link_env)flags|=C3_ACL_MATCH_PENDING_HEAD;
    if(i->arbiter_secondary==i->link_env)flags|=C3_ACL_MATCH_SECONDARY_HEAD;
    if(i->outstanding && i->head_valid==1u && i->queue_callback==s->frame_callback &&
       i->queue_context==handle)flags|=C3_ACL_MATCH_RADIO_HEAD;
    *out=flags;return true;
}
