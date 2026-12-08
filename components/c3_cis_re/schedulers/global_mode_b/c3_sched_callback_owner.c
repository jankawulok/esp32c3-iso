#include "c3_sched_rt.h"
#include "c3_sched_callback_owner.h"
static C3_SCHED_RT bool same(c3_sched_key_t a,c3_sched_key_t b)
{return a.id==b.id&&a.generation==b.generation;}
C3_SCHED_RT bool c3_sched_callback_owner_matches(const c3_sched_engine_t *e,
 uint32_t hs_epoch,uint32_t hus_epoch,const c3_sched_callback_request_t *r,
 const void *prefix,size_t length)
{
 if(!e||!r||!e->dispatch_busy||e->fault||!c3_sched_engine_valid(e)||
    !c3_sched_callback_request_valid(r)||
    !c3_sched_timer_owner_matches(&e->hs_owner,hs_epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,hus_epoch,C3_TIMER_COMPONENT))return false;
 if(r->domain==C3_NATIVE_CALLBACK_ALARM) {
  const c3_sched_alarm_node_t *n=&e->alarms.callback;
  if(!e->alarms.callback_live||r->key.generation!=e->alarms.generation||
     r->key.id!=n->id||r->target_raw!=n->callback_raw||r->argument_raw!=n->cookie)return false;
 } else if(r->domain==C3_NATIVE_CALLBACK_START||r->domain==C3_NATIVE_CALLBACK_CANCEL) {
  const c3_sched_engine_record_t *found=NULL;
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)
   if(e->records[i].used&&same(e->records[i].admission.key,r->key)) {
    if(found)return false;
    found=&e->records[i];
   }
  if(!found)return false;
  c3_sched_native_event_t captured;
  if(!c3_sched_native_event_decode(prefix,length,&captured)||
     captured.timing.start_hus!=found->current.start_hus||
     captured.timing.duration_hus!=found->current.duration_hus||
     captured.timing.priority!=found->current.priority)return false;
  c3_sched_native_admission_t view=found->admission;view.effective=found->current;
  c3_sched_callback_selection_t selected;
  c3_sched_callback_kind_t kind=r->domain==C3_NATIVE_CALLBACK_START?
   C3_SCHED_CALLBACK_START:C3_SCHED_CALLBACK_CANCEL;
  if(!c3_sched_bridge_callback_select(&e->bridge,&view,kind,&selected)||
     selected.target_raw!=r->target_raw||selected.producer_cookie!=r->argument_raw)return false;
 } else return false;
 /* Shape validation already bounds the argument to RV32 on wider hosts. */
 return c3_sched_callback_request_matches_snapshot(r,(uint32_t)r->argument_raw,prefix,length);
}

C3_SCHED_RT bool c3_sched_callback_acl_matches(const c3_sched_engine_t *e,
 uint32_t hs_epoch,uint32_t hus_epoch,const c3_acl_timing_snapshot_t *source,
 uint32_t lifecycle_epoch,const c3_sched_callback_request_t *request,
 const void *environment,size_t length)
{
 if(!e||!request)return false;
 c3_sched_event_t event;
 return c3_sched_bridge_lookup(&e->bridge,request->key,&event)&&event.family==C3_SCHED_ACL&&
  c3_sched_callback_owner_matches(e,hs_epoch,hus_epoch,request,environment,length)&&
  c3_sched_acl_source_matches(source,lifecycle_epoch,request,environment,length);
}
