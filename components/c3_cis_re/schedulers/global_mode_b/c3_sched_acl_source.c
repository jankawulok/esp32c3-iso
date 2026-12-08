#include "c3_sched_rt.h"
#include "c3_sched_acl_source.h"
static C3_SCHED_RT uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT uint16_t half(const uint8_t *p)
{return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));}
static C3_SCHED_RT bool valid(const c3_acl_timing_snapshot_t *s,uint32_t epoch)
{
 uint8_t flags;
 return s&&epoch>=256u&&epoch!=UINT32_MAX&&!(epoch&255u)&&s->lifecycle_epoch==epoch&&
  c3_acl_timing_classify(s,s->identity.link_id,&flags)&&
  !(s->start_callback&1u)&&!(s->cancel_callback&1u)&&!(s->frame_callback&1u);
}
C3_SCHED_RT bool c3_sched_acl_source_matches(const c3_acl_timing_snapshot_t *s,uint32_t epoch,
 const c3_sched_callback_request_t *r,const void *snapshot,size_t length)
{
 if(!valid(s,epoch)||!r||!snapshot||length<156u||!c3_sched_callback_request_valid(r)||
    r->argument_raw!=s->identity.link_env)return false;
 uint32_t target;
 if(r->domain==C3_NATIVE_CALLBACK_START)target=s->start_callback;
 else if(r->domain==C3_NATIVE_CALLBACK_CANCEL)target=s->cancel_callback;
 else return false;
 const uint8_t *p=snapshot;
 return r->target_raw==target&&c3_sched_callback_request_matches_snapshot(r,s->identity.link_env,p,length)&&
  word(p+4)==s->scheduled_coarse&&word(p+8)==s->scheduled_fine&&word(p+16)==s->duration_hus&&
  p[22]==s->priority&&word(p+24)==s->start_callback&&word(p+32)==s->cancel_callback&&
  p[142]==s->identity.link_id&&p[143]==s->state_raw;
}
C3_SCHED_RT bool c3_sched_acl_publication_matches(const c3_acl_timing_snapshot_t *s,uint32_t epoch,
 const c3_sched_program_slot_t *slot,const void *hardware,size_t length)
{
 if(!valid(s,epoch)||!slot||!hardware||length<16u||slot->valid_raw!=1||
    slot->callback_raw!=s->frame_callback||slot->token_raw!=s->identity.link_id||
    slot->coarse_raw!=s->scheduled_coarse)return false;
 const uint8_t *p=hardware;
 return half(p+8)==(uint16_t)((0x400u+90u*s->identity.link_id)>>1)&&
  half(p+2)==(uint16_t)s->scheduled_coarse&&half(p+4)==(uint16_t)(s->scheduled_coarse>>16)&&
  half(p+6)==624u-s->scheduled_fine;
}

static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool c3_sched_acl_publication_observe(const c3_acl_timing_snapshot_t *s,uint32_t epoch,
 const c3_sched_program_snapshot_t *before,const c3_sched_program_snapshot_t *after,
 const void *hardware,size_t length,c3_sched_program_observation_t *out)
{
 if(!s||!before||!after||!hardware||!out||length<256u||
    overlap(out,sizeof *out,s,sizeof *s)||overlap(out,sizeof *out,before,sizeof *before)||
    overlap(out,sizeof *out,after,sizeof *after)||overlap(out,sizeof *out,hardware,256u))return false;
 c3_sched_program_observation_t observed;
 if(!c3_sched_program_observe_publish(before,after,&observed)||observed.change!=C3_PROGRAM_OBS_ONE||
    observed.slot>=16u||!c3_sched_acl_publication_matches(s,epoch,&observed.entry,
     (const uint8_t *)hardware+16u*observed.slot,16u))return false;
 *out=observed;return true;
}
