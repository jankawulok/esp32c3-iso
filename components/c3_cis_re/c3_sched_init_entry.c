#include "c3_sched_init_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool c3_sched_init_entry_idle(const c3_sched_engine_t *e)
{
 if(!e||!c3_sched_engine_valid(e)||e->fault||e->dispatch_busy||e->frame.live||e->frame_claimed||
    e->hus_command.busy||e->hus_command.uncertain||e->hs_command.busy||e->hs_command.uncertain||
    !c3_sched_programmer_empty(&e->programmer)||e->bridge.retained_count||e->bridge.calendar.count||
    e->bridge.calendar.cancel_count||e->bridge.calendar.event_live||e->bridge.calendar.dispatch_open||
    e->bridge.calendar.callback_pending||e->alarms.count||e->alarms.callback_live||e->plans.count||
    e->slices.background_mask||e->slices.periodic_mask||e->slices.foreground_raw!=UINT32_MAX)return false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->records[i].used||e->bridge.events.events[i].used)return false;
 return true;
}
C3_SCHED_RT bool c3_sched_init_entry_empty(const c3_sched_engine_t *e)
{
 return c3_sched_init_entry_idle(e)&&
  c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT);
}
C3_SCHED_RT bool c3_sched_init_entry_apply(c3_sched_engine_t *e,c3_sched_init_operation_t op,uintptr_t reason,
 const c3_sched_init_parameter_t *parameter,c3_sched_init_receipt_t *out)
{
 if(!e||!out||reason>UINT32_MAX||op<C3_INIT_ENTRY_ARB||op>C3_INIT_ENTRY_SLICE||
    overlap(e,sizeof *e,out,sizeof *out)||(parameter&&(overlap(parameter,sizeof *parameter,e,sizeof *e)||overlap(parameter,sizeof *parameter,out,sizeof *out)))||
    !c3_sched_engine_valid(e)||e->fault)return false;
 c3_sched_init_receipt_t r={.reason=(uint8_t)reason,.generation=e->bridge.events.generation};
 r.offset=op==C3_INIT_ENTRY_ARB?0x6ac:op==C3_INIT_ENTRY_PLAN?0x6e0:op==C3_INIT_ENTRY_ALARM?0x704:0x728;
 if((((uint32_t)reason-1u)&255u)>1u){*out=r;return true;}
 if(!c3_sched_init_entry_empty(e))return false;
 if(op==C3_INIT_ENTRY_ARB) {
  uint32_t rev=e->bridge.calendar.revision,id=e->bridge.calendar.last_id,record_id=e->bridge.events.last_id;
  if(rev==UINT32_MAX)return false;
  if(!c3_sched_bridge_init(&e->bridge,r.generation))return false;
  e->bridge.calendar.revision=rev+1;e->bridge.calendar.last_id=id;e->bridge.events.last_id=record_id;
  r.before_revision=rev;r.after_revision=rev+1;
 } else if(op==C3_INIT_ENTRY_PLAN) {
  uint32_t rev=e->plans.revision,id=e->plans.last_id;if(rev==UINT32_MAX)return false;
  if(!c3_sched_plan_init(&e->plans,r.generation))return false;
  e->plans.last_id=id;e->plans.revision=rev+1;r.before_revision=rev;r.after_revision=rev+1;
 } else if(op==C3_INIT_ENTRY_ALARM) {
  uint32_t rev=e->alarms.revision,id=e->alarms.last_id;if(rev==UINT32_MAX)return false;
  if(!c3_sched_alarm_init(&e->alarms,r.generation))return false;
  e->alarms.last_id=id;e->alarms.revision=rev+1;r.before_revision=rev;r.after_revision=rev+1;
 } else {
  uint32_t rev=e->slices.revision;uint8_t rows=e->slices.configured_rows;
  if(rev==UINT32_MAX||!parameter||!parameter->verified)return false;
  r.max_hus=parameter->status?22500:parameter->value;
  if(!c3_sched_slice_init(&e->slices,r.generation,rows,r.max_hus))return false;
  e->slices.revision=rev+1;r.before_revision=rev;r.after_revision=rev+1;
 }
 r.changed=true;*out=r;return true;
}
C3_SCHED_RT bool c3_sched_init_default_hook(uintptr_t target,uintptr_t body_target,const uint8_t body[4])
{return target&&target<=UINT32_MAX&&!(target&1u)&&target==body_target&&body&&body[0]==0x01&&body[1]==0x45&&body[2]==0x82&&body[3]==0x80;}

c3_sched_insert_hook_profile_t c3_sched_insert_hook_profile(uintptr_t target,
 uintptr_t body_target,const uint8_t body[4])
{
 if(c3_sched_init_default_hook(target,body_target,body))
  return C3_SCHED_INSERT_HOOK_CANONICAL;
 if(target==0x40001ce0u&&target==body_target&&body&&
    !(body[0]|body[1]|body[2]|body[3]))
  return C3_SCHED_INSERT_HOOK_PINNED_ROM_ZERO;
 return C3_SCHED_INSERT_HOOK_UNKNOWN;
}
