#include "c3_sched_rt.h"
#include "c3_sched_engine.h"
#include <string.h>
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  keyeq(c3_sched_key_t a,c3_sched_key_t b){return a.id==b.id&&a.generation==b.generation;}
static C3_SCHED_RT bool  timing_equal(const c3_iso_sched_request_t *a,const c3_iso_sched_request_t *b)
{return a->start_hus==b->start_hus&&a->duration_hus==b->duration_hus&&a->payload_count==b->payload_count&&
 a->token==b->token&&a->bis==b->bis&&a->copy==b->copy&&a->priority==b->priority;}
static C3_SCHED_RT c3_sched_engine_record_t * record(c3_sched_engine_t *e,c3_sched_key_t k)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->records[i].used&&keyeq(e->records[i].admission.key,k))return &e->records[i];return NULL;}
static C3_SCHED_RT const c3_sched_event_t *find_bridge_event(const c3_sched_bridge_t *b,c3_sched_key_t k)
{
 if(k.generation!=b->events.generation||!k.id)return NULL;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *ev=&b->events.events[i];
  if(ev->used&&ev->key.id==k.id)return ev;
 }
 return NULL;
}
C3_SCHED_RT bool  c3_sched_engine_valid(const c3_sched_engine_t *e)
{
 c3_sched_slice_result_t slice;
 if(!e||!c3_sched_bridge_valid(&e->bridge)||!c3_sched_alarm_valid(&e->alarms)||
 !c3_sched_plan_valid(&e->plans)||!c3_sched_slice_compute(&e->slices,&slice)||
 e->alarms.generation!=e->bridge.events.generation||e->plans.generation!=e->bridge.events.generation||
 e->slices.generation!=e->bridge.events.generation)return false;
 if(e->frame.live) {
  const c3_sched_frame_scope_t *f=&e->frame;
  if((!e->dispatch_busy&&!e->fault)||
     (f->ticket.status_raw!=0&&f->ticket.status_raw!=1&&f->ticket.status_raw!=4)||f->ticket.slot>=16||!f->ticket.serial||f->ticket.serial!=f->serial||
     !keyeq(f->ticket.key,f->lease.key)||f->ticket.generation!=e->bridge.events.generation)return false;
  if(!(e->frame_claimed&(1u<<f->ticket.slot)))return false;
  const c3_sched_program_lease_t *held=&e->programmer.slots[f->ticket.slot];
  if(!held->used||!keyeq(held->key,f->lease.key)||held->callback!=f->lease.callback||
     held->backing!=f->lease.backing||held->token!=f->lease.token||held->coarse_raw!=f->lease.coarse_raw)return false;
 }
 unsigned nr=0,ne=0;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  if(e->bridge.events.events[i].used)ne++;
  if(!e->records[i].used)continue;
  nr++;const c3_sched_native_admission_t *a=&e->records[i].admission;
  const c3_sched_event_t *v=find_bridge_event(&e->bridge,a->key);
  if(!v||v->producer_cookie!=a->producer_cookie||v->family!=a->family||
     !timing_equal(&v->timing,&e->records[i].current))return false;
  for(unsigned j=0;j<i;j++)if(e->records[j].used&&keyeq(e->records[j].admission.key,a->key))return false;
 }
 if(nr!=ne)return false;
 for(unsigned i=0;i<C3_SCHED_PROGRAM_SLOTS;i++) {
  if((e->frame_claimed&(1u<<i))&&!e->programmer.slots[i].used)return false;
  if(!e->programmer.slots[i].used)continue;
  const c3_sched_event_t *v=find_bridge_event(&e->bridge,e->programmer.slots[i].key);
  if(!v||!(v->owners&C3_SCHED_OWNER_PROGRAMMER))return false;
 }
 return true;
}
static C3_SCHED_RT bool  ready(const c3_sched_engine_t *e)
{return c3_sched_engine_valid(e)&&!e->fault&&
 c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT)&&
 c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT);}
static C3_SCHED_RT c3_sched_engine_result_t  fault(c3_sched_engine_t *e)
{e->fault=true;e->hus_owner.uncertain=true;e->hs_owner.uncertain=true;e->dispatch_busy=false;return C3_ENGINE_FAULT;}
static C3_SCHED_RT void  reap(c3_sched_engine_t *e,c3_sched_key_t k)
{
 c3_sched_event_t v;
 if(c3_sched_bridge_valid(&e->bridge)&&!c3_sched_bridge_lookup(&e->bridge,k,&v)) {
  c3_sched_engine_record_t *r=record(e,k);if(r)*r=(c3_sched_engine_record_t){0};
 }
}
C3_SCHED_RT bool  c3_sched_engine_init(c3_sched_engine_t *e,uint32_t g,uint8_t rows,uint16_t max)
{
 if(!e||!g||rows>C3_SCHED_SLICE_ROWS)return false;
 memset(e,0,sizeof *e);
 return c3_sched_bridge_init(&e->bridge,g)&&c3_sched_alarm_init(&e->alarms,g)&&c3_sched_plan_init(&e->plans,g)&&
 c3_sched_slice_init(&e->slices,g,rows,max)&&c3_sched_timer_owner_init(&e->hus_owner,g,C3_TIMER_NATIVE)&&
 c3_sched_timer_owner_init(&e->hs_owner,g,C3_TIMER_NATIVE);
}
C3_SCHED_RT bool c3_sched_engine_admission_identity(const c3_sched_engine_t *e,c3_sched_family_t family,uintptr_t cookie)
{
 if(!ready(e)||!cookie||family<C3_SCHED_ADV||family>C3_SCHED_PRIVACY)return false;
 const c3_sched_event_t *old=NULL;unsigned count=0;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->bridge.events.events[i].used&&e->bridge.events.events[i].producer_cookie==cookie) {
  old=&e->bridge.events.events[i];count++;
 }
 if(!count)return true;
 if(count!=1||old->uncertain||old->family!=family)return false;
 if(e->frame.live&&!e->frame.successor&&keyeq(old->key,e->frame.lease.key)&&old->owners==C3_SCHED_OWNER_PROGRAMMER&&
    !e->bridge.calendar.start_callback_pending&&!e->bridge.calendar.dispatch_open)return true;
 return e->bridge.calendar.dispatch_open&&e->bridge.calendar.callback_pending&&
  e->bridge.calendar.callback.id==old->key.id&&old->owners==C3_SCHED_OWNER_CALLBACK;
}
C3_SCHED_RT bool  c3_sched_engine_admit(c3_sched_engine_t *e,c3_sched_family_t family,uintptr_t cookie,
 const void *raw,size_t n,uint32_t nc,uint32_t nf,uint8_t delay,c3_sched_key_t *out)
{
 if(!c3_sched_engine_admission_identity(e,family,cookie)||!raw||!out||overlap(e,sizeof *e,raw,n)||overlap(e,sizeof *e,out,sizeof *out)||overlap(raw,n,out,sizeof *out))return false;
 unsigned at=0;while(at<C3_ISO_SCHED_CAPACITY&&e->records[at].used)at++;
 if(at==C3_ISO_SCHED_CAPACITY)return false;
 c3_sched_key_t predecessor={0};
 if(e->bridge.calendar.callback_pending) {
  c3_sched_key_t k={e->bridge.events.generation,e->bridge.calendar.callback.id};
  c3_sched_engine_record_t *r=record(e,k);
  if(r&&r->admission.producer_cookie==cookie)predecessor=k;
 }
 bool frame=false;
 if(e->frame.live) {
  c3_sched_engine_record_t *old=record(e,e->frame.lease.key);
  if(old&&old->admission.producer_cookie==cookie) {
   if(e->frame.successor)return false;
   predecessor=old->admission.key;frame=true;
  }
 }
 c3_sched_native_admission_t a;
 if(frame) {
  if(!c3_sched_bridge_admit_frame_native(&e->bridge,family,cookie,raw,n,predecessor,nc,nf,delay,&a,&e->workspace))return false;
 } else if(!c3_sched_bridge_admit_native(&e->bridge,family,cookie,raw,n,predecessor,nc,nf,delay,&a,&e->workspace))return false;
 if(frame)e->frame.successor=true;
 e->records[at]=(c3_sched_engine_record_t){.used=true,.admission=a,.current=a.effective,.retry_options=a.submitted.options_raw};*out=a.key;return true;
}
C3_SCHED_RT bool  c3_sched_engine_remove(c3_sched_engine_t *e,uintptr_t cookie,uint32_t mode,c3_sched_remove_result_t *out)
{
 if(!c3_sched_engine_valid(e)||(!ready(e)&&!e->fault)||!out||overlap(e,sizeof *e,out,sizeof *out))return false;
 c3_sched_remove_result_t r;
 if(!c3_sched_bridge_remove(&e->bridge,e->bridge.events.generation,cookie,mode,&r,&e->workspace))return false;
 if(r.place!=C3_SCHED_REMOVE_NONE)reap(e,r.key);
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_engine_cancel(c3_sched_engine_t *e,c3_sched_key_t k)
{return ready(e)&&c3_sched_bridge_cancel(&e->bridge,k,&e->workspace);}
C3_SCHED_RT bool  c3_sched_engine_sync_acl_duration(c3_sched_engine_t *e,c3_sched_key_t k,uint32_t duration_hus)
{
 if(!e||e->fault||!c3_sched_engine_valid(e)||duration_hus<625u||duration_hus>400000u||
    k.generation!=e->bridge.events.generation||!k.id)return false;
 c3_sched_engine_record_t *r=record(e,k);
 c3_sched_event_t *ev=NULL;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  if(e->bridge.events.events[i].used&&keyeq(e->bridge.events.events[i].key,k)){ev=&e->bridge.events.events[i];break;}
 }
 if(!r||!ev||r->admission.family!=C3_SCHED_ACL||ev->uncertain||!(ev->owners&C3_SCHED_OWNER_ARBITER))return false;
 c3_iso_shadow_calendar_t *c=&e->bridge.calendar;
 c3_iso_shadow_node_t *node=NULL;
 bool in_pending=false;unsigned idx=0;
 for(unsigned i=0;i<c->count;i++) {
  if(c->pending[i].id==k.id){node=&c->pending[i];in_pending=true;idx=i;break;}
 }
 if(!node) {
  for(unsigned i=0;i<c->cancel_count;i++) {
   if(c->canceled[i].id==k.id){node=&c->canceled[i];break;}
  }
 }
 if(!node&&c->event_live&&c->arbiter_owned&&c->active.id==k.id)node=&c->active;
 if(!node)return false;
 uint32_t old_dur=r->current.duration_hus;
 r->current.duration_hus=duration_hus;
 ev->timing.duration_hus=duration_hus;
 node->request.duration_hus=duration_hus;
 bool ok=true;
 if(in_pending) {
  c3_iso_native_relation_t rel;
  if(idx>0&&(!c3_iso_scheduler_native_conflict(&c->pending[idx-1].request,&c->pending[idx].request,&rel)||rel!=C3_ISO_REL_BEFORE))ok=false;
  if(ok&&idx+1<c->count&&(!c3_iso_scheduler_native_conflict(&c->pending[idx].request,&c->pending[idx+1].request,&rel)||rel!=C3_ISO_REL_BEFORE))ok=false;
  if(ok) {
   uint64_t a=c->pending[idx].request.start_hus,b0=c->pending[0].request.start_hus;
   uint64_t dist=a>=b0?a-b0:C3_ISO_SCHED_WRAP-(b0-a);
   if(dist+duration_hus>=C3_ISO_SCHED_WRAP/2u)ok=false;
  }
 }
 if(ok&&!c3_sched_engine_valid(e))ok=false;
 if(!ok) {
  r->current.duration_hus=old_dur;
  ev->timing.duration_hus=old_dur;
  node->request.duration_hus=old_dur;
  return false;
 }
 return true;
}
C3_SCHED_RT bool  c3_sched_engine_pop(c3_sched_engine_t *e,c3_sched_program_lease_t lease,c3_queue_retirement_t a,c3_queue_retirement_t b)
{
 if(e&&e->frame.live)return false;
 if(!c3_sched_engine_valid(e)||(!ready(e)&&!e->fault))return false;
 e->program_workspace=e->programmer;
 if(!c3_sched_programmer_pop(&e->program_workspace,lease,a,b)||
    !c3_sched_bridge_receipt(&e->bridge,lease.key,C3_SCHED_PROGRAM_RETIRED,&e->workspace))return false;
 e->programmer=e->program_workspace;e->frame_claimed&=(uint16_t)~(1u<<a.consumer);reap(e,lease.key);return true;
}
static C3_SCHED_RT bool  driver_ok(c3_sched_engine_t *e,const c3_sched_engine_driver_t *d)
{return ready(e)&&!e->dispatch_busy&&!e->hus_command.busy&&!e->hs_command.busy&&d&&d->invoke&&d->now&&!overlap(e,sizeof *e,d,sizeof *d);}
static C3_SCHED_RT bool  clock_now(const c3_sched_engine_driver_t *d,uint32_t *c,uint32_t *f)
{*c=UINT32_MAX;*f=UINT32_MAX;return d->now(d->context,c,f)&&*c<=0x0fffffffu&&*f<625;}
static C3_SCHED_RT bool  queue_matches(const c3_sched_engine_t *e,const c3_sched_program_snapshot_t *s)
{
 for(unsigned i=0;i<16;i++) {
  c3_sched_program_slot_t raw;if(!c3_sched_program_snapshot_slot(s,i,&raw)||raw.valid_raw>1)return false;
  const c3_sched_program_lease_t *held=&e->programmer.slots[i];
  if((raw.valid_raw==1)!=held->used)return false;
  if(held->used&&(raw.callback_raw!=held->callback||raw.token_raw!=held->token||raw.coarse_raw!=held->coarse_raw))return false;
 }
 return true;
}
C3_SCHED_RT bool c3_sched_engine_program_matches(const c3_sched_engine_t *e,const c3_sched_program_snapshot_t *s)
{
 c3_sched_program_observation_t o;
 return s&&c3_sched_engine_valid(e)&&!e->fault&&
  c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT)&&
  queue_matches(e,s)&&c3_sched_program_observe_publish(s,s,&o)&&o.change==C3_PROGRAM_OBS_NONE;
}
static C3_SCHED_RT bool  observation(const c3_sched_engine_t *e,const c3_sched_engine_callback_receipt_t *r,c3_sched_program_observation_t *out)
{
 return r->scope_exclusive&&r->before&&r->after&&
 !overlap(r->before,sizeof *r->before,r->after,sizeof *r->after)&&
 !overlap(e,sizeof *e,r->before,sizeof *r->before)&&!overlap(e,sizeof *e,r->after,sizeof *r->after)&&
 queue_matches(e,r->before)&&c3_sched_program_observe_publish(r->before,r->after,out)&&out->change!=C3_PROGRAM_OBS_UNKNOWN;
}
static C3_SCHED_RT bool  invoke(const c3_sched_engine_driver_t *d,c3_sched_engine_callback_t kind,c3_sched_key_t key,
 uint32_t target,uintptr_t arg,c3_sched_engine_callback_receipt_t *r)
{*r=(c3_sched_engine_callback_receipt_t){0};return !target||d->invoke(d->context,kind,key,target,arg,r);}
C3_SCHED_RT c3_sched_engine_result_t  c3_sched_engine_event_step(c3_sched_engine_t *e,const c3_sched_engine_driver_t *driver,uint8_t delay)
{
 if(!driver_ok(e,driver))return e&&e->fault?C3_ENGINE_FAULT:C3_ENGINE_REFUSED;
 c3_sched_engine_driver_t d=*driver;e->dispatch_busy=true;
 uint32_t nc,nf;if(!clock_now(&d,&nc,&nf))return fault(e);
 c3_iso_shadow_calendar_t *c=&e->bridge.calendar;
 if(c->start_callback_pending||c->uncertain||c->dispatch_open) {
  e->dispatch_busy=false;return C3_ENGINE_BUSY;
 }
 if(!c->count){e->dispatch_busy=false;return C3_ENGINE_IDLE;}
 c3_iso_shadow_prepare_t timing;
 if(!c3_iso_shadow_prepare_classify(&c->pending[0].request,nc,nf,delay,&timing))return fault(e);
 if(timing==C3_ISO_PREPARE_WAIT){e->dispatch_busy=false;return C3_ENGINE_WAIT;}
 if(timing==C3_ISO_PREPARE_LATE) {
  c3_sched_key_t k={c->generation,c->pending[0].id};
  if(!c3_sched_bridge_cancel(&e->bridge,k,&e->workspace))return fault(e);
  e->dispatch_busy=false;return C3_ENGINE_LATE;
 }
 c3_sched_key_t k;c3_sched_callback_selection_t selected;
  c3_sched_key_t superseded=c->event_live?(c3_sched_key_t){c->generation,c->active.id}:(c3_sched_key_t){0};
 if(!c3_sched_bridge_prepare_next(&e->bridge,nc,nf,delay,&k,&e->workspace))return fault(e);
 if(superseded.id)reap(e,superseded);
 c3_sched_engine_record_t *r=record(e,k);
 if(!r)return fault(e);
 c3_sched_native_admission_t view=r->admission;view.effective=r->current;
 if(!c3_sched_bridge_callback_select(&e->bridge,&view,C3_SCHED_CALLBACK_START,&selected))return fault(e);
 c3_sched_engine_callback_receipt_t receipt;
 if(!invoke(&d,C3_ENGINE_START,k,selected.target_raw,selected.producer_cookie,&receipt))return fault(e);
 c3_sched_program_observation_t observed={.change=C3_PROGRAM_OBS_NONE};
 if(selected.target_raw&&!observation(e,&receipt,&observed)) {
  (void)c3_sched_bridge_receipt(&e->bridge,k,C3_SCHED_START_UNKNOWN,&e->workspace);return fault(e);
 }
 if(observed.change==C3_PROGRAM_OBS_NONE) {
  if(!c3_sched_bridge_receipt(&e->bridge,k,C3_SCHED_START_NONE,&e->workspace))return fault(e);
 } else {
  if(!receipt.backing)return fault(e);
  c3_sched_program_lease_t lease={.key=k,.callback=observed.entry.callback_raw,
   .backing=receipt.backing,.token=observed.entry.token_raw,.coarse_raw=observed.entry.coarse_raw};
  if(!c3_sched_bridge_receipt(&e->bridge,k,C3_SCHED_START_CONFIRMED,&e->workspace)||
     !c3_sched_programmer_publish_observed(&e->programmer,&e->bridge.events,lease,&observed))return fault(e);
 }
 reap(e,k);e->starts++;e->dispatch_busy=false;
 return c3_sched_engine_valid(e)?C3_ENGINE_STARTED:fault(e);
}
C3_SCHED_RT c3_sched_engine_result_t  c3_sched_engine_cancel_step(c3_sched_engine_t *e,const c3_sched_engine_driver_t *driver)
{
 if(!driver_ok(e,driver))return e&&e->fault?C3_ENGINE_FAULT:C3_ENGINE_REFUSED;
 c3_sched_engine_driver_t d=*driver;e->dispatch_busy=true;
 c3_iso_shadow_calendar_t *c=&e->bridge.calendar;c3_sched_key_t zero={0},k;
 if(c->start_callback_pending||c->uncertain){e->dispatch_busy=false;return C3_ENGINE_BUSY;}
 if(!c->dispatch_open) {
  if(!c->cancel_count){e->dispatch_busy=false;return C3_ENGINE_IDLE;}
  if(!c3_sched_bridge_cancel_dispatch(&e->bridge,C3_SCHED_CANCEL_BEGIN,zero,NULL,&e->workspace))return fault(e);
 }
 if(!c3_sched_bridge_cancel_dispatch(&e->bridge,C3_SCHED_CANCEL_TAKE,zero,&k,&e->workspace))return fault(e);
 c3_sched_engine_record_t *r=record(e,k);c3_sched_callback_selection_t selected;
 if(!r)return fault(e);
 c3_sched_native_admission_t view=r->admission;view.effective=r->current;
 if(!c3_sched_bridge_callback_select(&e->bridge,&view,C3_SCHED_CALLBACK_CANCEL,&selected))return fault(e);
 c3_sched_engine_callback_receipt_t receipt;c3_sched_program_observation_t observed={0};
 if(!invoke(&d,C3_ENGINE_CANCEL,k,selected.target_raw,selected.producer_cookie,&receipt)||
    (selected.target_raw&&(!observation(e,&receipt,&observed)||observed.change!=C3_PROGRAM_OBS_NONE))||
    !c3_sched_bridge_cancel_dispatch(&e->bridge,C3_SCHED_CANCEL_COMPLETE,k,NULL,&e->workspace))return fault(e);
 reap(e,k);
 if(!c->dispatch_remaining&&!c3_sched_bridge_cancel_dispatch(&e->bridge,C3_SCHED_CANCEL_END,zero,NULL,&e->workspace))return fault(e);
 e->cancellations++;e->dispatch_busy=false;return c3_sched_engine_valid(e)?C3_ENGINE_CANCELED:fault(e);
}
C3_SCHED_RT c3_sched_engine_result_t  c3_sched_engine_alarm_step(c3_sched_engine_t *e,const c3_sched_engine_driver_t *driver)
{
 if(!driver_ok(e,driver))return e&&e->fault?C3_ENGINE_FAULT:C3_ENGINE_REFUSED;
 c3_sched_engine_driver_t d=*driver;e->dispatch_busy=true;uint32_t nc,nf;
 if(!clock_now(&d,&nc,&nf))return fault(e);
 if(!e->alarms.count){e->dispatch_busy=false;return C3_ENGINE_IDLE;}
 if(((nc-e->alarms.pending[0].coarse)&0x0fffffffu)>0x07fffffeu){e->dispatch_busy=false;return C3_ENGINE_WAIT;}
 c3_sched_alarm_node_t node;
 if(!c3_sched_alarm_take(&e->alarms,nc,&node))return fault(e);
 c3_sched_engine_callback_receipt_t receipt;c3_sched_program_observation_t observed={0};c3_sched_key_t k={e->alarms.generation,node.id};
 if(!invoke(&d,C3_ENGINE_ALARM,k,node.callback_raw,node.cookie,&receipt)||
    !observation(e,&receipt,&observed)||observed.change!=C3_PROGRAM_OBS_NONE||
    !c3_sched_alarm_complete(&e->alarms,k.generation,k.id))return fault(e);
 e->alarm_calls++;e->dispatch_busy=false;return C3_ENGINE_ALARM_CALLED;
}

C3_SCHED_RT bool  c3_sched_engine_pop_observed(c3_sched_engine_t *e,const c3_sched_program_snapshot_t *a,
 const c3_sched_program_snapshot_t *b,bool exclusive)
{
 if((e&&e->frame.live)||!c3_sched_engine_valid(e)||(!ready(e)&&!e->fault)||!exclusive||!a||!b||
    overlap(a,sizeof *a,b,sizeof *b)||overlap(e,sizeof *e,a,sizeof *a)||overlap(e,sizeof *e,b,sizeof *b)||!queue_matches(e,a))return false;
 c3_sched_program_observation_t observed;
 if(!c3_sched_program_observe_pop(a,b,&observed)||observed.change!=C3_PROGRAM_OBS_ONE)return false;
 c3_sched_program_lease_t lease=e->programmer.slots[observed.slot];e->program_workspace=e->programmer;
 if(!c3_sched_programmer_pop_observed(&e->program_workspace,lease,&observed)||
    !c3_sched_bridge_receipt(&e->bridge,lease.key,C3_SCHED_PROGRAM_RETIRED,&e->workspace))return false;
 e->programmer=e->program_workspace;e->frame_claimed&=(uint16_t)~(1u<<observed.slot);reap(e,lease.key);return true;
}
C3_SCHED_RT c3_sched_timer_command_result_t  c3_sched_engine_program_hus(c3_sched_engine_t *e,uint8_t delay,
 const c3_sched_timer_service_t *io,c3_iso_timer_target_t *out)
{
 if(!ready(e)||e->dispatch_busy||!out||overlap(e,sizeof *e,out,sizeof *out)||!io||overlap(e,sizeof *e,io,sizeof *io))return C3_TIMER_COMMAND_REFUSED;
 c3_sched_timer_command_result_t r=c3_sched_timer_service_apply(&e->bridge,&e->hus_owner,e->hus_owner.epoch,delay,&e->hus_command,io,out);
 if(r==C3_TIMER_COMMAND_UNKNOWN)(void)fault(e);
 return r;
}
C3_SCHED_RT c3_sched_timer_command_result_t  c3_sched_engine_program_hs(c3_sched_engine_t *e,const c3_sched_alarm_service_t *io,uint32_t *out)
{
 if(!ready(e)||e->dispatch_busy||!out||overlap(e,sizeof *e,out,sizeof *out)||!io||overlap(e,sizeof *e,io,sizeof *io))return C3_TIMER_COMMAND_REFUSED;
 c3_sched_timer_command_result_t r=c3_sched_alarm_service_apply(&e->alarms,&e->hs_owner,e->hs_owner.epoch,&e->hs_command,io,out,&e->alarm_workspace);
 if(r==C3_TIMER_COMMAND_UNKNOWN)(void)fault(e);
 return r;
}

C3_SCHED_RT c3_sched_retry_status_t  c3_sched_engine_retry(c3_sched_engine_t *e,c3_sched_key_t inserted,
 c3_sched_retry_evidence_t proof,c3_sched_retry_result_t *out)
{
 if(proof!=C3_SCHED_RETRY_PASS_ROM_REV3)return C3_SCHED_RETRY_UNSUPPORTED;
 if(!ready(e)||(e->dispatch_busy&&!e->frame.live&&!e->bridge.calendar.start_callback_pending&&
    !e->bridge.calendar.callback_pending&&!e->alarms.callback_live)||
 e->hus_command.busy||e->hs_command.busy||!out||
 overlap(e,sizeof *e,out,sizeof *out))return C3_SCHED_RETRY_INVALID;
 unsigned base=0,n=0;
 while(base<e->bridge.calendar.count&&e->bridge.calendar.pending[base].id!=inserted.id)base++;
 if(inserted.generation!=e->bridge.events.generation||base==e->bridge.calendar.count)return C3_SCHED_RETRY_INVALID;
 unsigned keep=e->bridge.calendar.dispatch_open?e->bridge.calendar.dispatch_remaining:0u;
 if(keep>e->bridge.calendar.cancel_count)return C3_SCHED_RETRY_INVALID;
 unsigned pc=e->bridge.calendar.count-base,dc=e->bridge.calendar.cancel_count-keep;
 for(unsigned i=0;i<pc+dc;i++) {
  uint32_t id=i<pc?e->bridge.calendar.pending[base+i].id:e->bridge.calendar.canceled[keep+(i-pc)].id;
  c3_sched_key_t k={e->bridge.events.generation,id};c3_sched_engine_record_t *r=record(e,k);
  if(!r)return C3_SCHED_RETRY_INVALID;
  e->retry_metadata[n++]=(c3_sched_retry_metadata_t){k,r->retry_options,r->admission.submitted.latest_coarse_raw};
 }
 c3_sched_retry_result_t *result=&e->retry_result;
 c3_sched_retry_status_t status=c3_sched_retry_apply(&e->bridge,inserted,e->retry_metadata,n,proof,result,&e->retry_workspace);
 if(status!=C3_SCHED_RETRY_OK)return status;
 for(unsigned i=0;i<result->count;i++) {
  c3_sched_engine_record_t *r=record(e,result->updates[i].key);c3_sched_event_t v;
  /* All keys were checked before the serialized bridge transaction. */
  if(!r||!c3_sched_bridge_lookup(&e->bridge,result->updates[i].key,&v)) {
   (void)fault(e);return C3_SCHED_RETRY_INVALID;
  }
  r->current=v.timing;r->retry_options=result->updates[i].options;
 }
 if(!c3_sched_engine_valid(e)){(void)fault(e);return C3_SCHED_RETRY_INVALID;}
 *out=*result;return C3_SCHED_RETRY_OK;
}

C3_SCHED_RT bool  c3_sched_engine_skip_observed(c3_sched_engine_t *e,const c3_sched_program_snapshot_t *a,
 const c3_sched_program_snapshot_t *b,unsigned selected,uint16_t hardware_word,bool exclusive)
{
 if((e&&e->frame.live)||!c3_sched_engine_valid(e)||(!ready(e)&&!e->fault)||!exclusive||!a||!b||
    overlap(a,sizeof *a,b,sizeof *b)||overlap(e,sizeof *e,a,sizeof *a)||
    overlap(e,sizeof *e,b,sizeof *b)||!queue_matches(e,a))return false;
 c3_sched_program_observation_t observed;
 if(!c3_sched_program_observe_skip(a,b,selected,hardware_word,&observed)||
    observed.change!=C3_PROGRAM_OBS_ONE)return false;
 c3_sched_program_lease_t lease=e->programmer.slots[observed.slot];e->program_workspace=e->programmer;
 if(!c3_sched_programmer_skip_observed(&e->program_workspace,lease,&observed)||
    !c3_sched_bridge_receipt(&e->bridge,lease.key,C3_SCHED_PROGRAM_RETIRED,&e->workspace))return false;
 e->programmer=e->program_workspace;e->frame_claimed&=(uint16_t)~(1u<<observed.slot);reap(e,lease.key);return true;
}

C3_SCHED_RT bool c3_sched_engine_frame_begin(c3_sched_engine_t *e,unsigned slot,c3_sched_program_lease_t lease,uint8_t status,
 const c3_sched_program_snapshot_t *before,bool exclusive,c3_sched_frame_ticket_t *out)
{
 if(!e||!before||!out||slot>=16||(status!=0&&status!=1&&status!=4)||!exclusive||!ready(e)||e->dispatch_busy||e->frame.live||
    (e->frame_claimed&(1u<<slot))||
    e->hs_command.busy||e->hus_command.busy||e->frame.serial==UINT32_MAX||
    e->bridge.calendar.dispatch_open||e->bridge.calendar.start_callback_pending||
    overlap(e,sizeof *e,before,sizeof *before)||overlap(e,sizeof *e,out,sizeof *out)||
    overlap(before,sizeof *before,out,sizeof *out)||!queue_matches(e,before))return false;
 c3_sched_program_observation_t shape;
 if(!c3_sched_program_observe_publish(before,before,&shape)||shape.change!=C3_PROGRAM_OBS_NONE)return false;
 const c3_sched_program_lease_t *held=&e->programmer.slots[slot];
 if(!held->used||!keyeq(held->key,lease.key)||held->callback!=lease.callback||held->backing!=lease.backing||
    held->token!=lease.token||held->coarse_raw!=lease.coarse_raw)return false;
 c3_sched_frame_ticket_t t={e->bridge.events.generation,e->frame.serial+1,e->hs_owner.epoch,e->hus_owner.epoch,slot,status,held->key};
 e->frame.before=*before;e->frame.lease=*held;e->frame.ticket=t;e->frame.serial=t.serial;
 e->frame.live=true;e->frame.successor=false;e->frame_claimed|=(uint16_t)(1u<<slot);e->dispatch_busy=true;*out=t;return true;
}
C3_SCHED_RT bool c3_sched_engine_frame_end(c3_sched_engine_t *e,c3_sched_frame_ticket_t t,
 const c3_sched_program_snapshot_t *after,bool returned)
{
 if(!e||!after||!e->frame.live||overlap(e,sizeof *e,after,sizeof *after)||
    t.generation!=e->frame.ticket.generation||t.serial!=e->frame.ticket.serial||t.slot!=e->frame.ticket.slot||
    t.status_raw!=e->frame.ticket.status_raw||
    !keyeq(t.key,e->frame.ticket.key)||t.hs_epoch!=e->frame.ticket.hs_epoch||t.hus_epoch!=e->frame.ticket.hus_epoch)return false;
 if(!returned||!ready(e)||!e->dispatch_busy||e->hs_owner.epoch!=t.hs_epoch||e->hus_owner.epoch!=t.hus_epoch||
    memcmp(after,&e->frame.before,sizeof *after)) {
  e->fault=true;e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;return false;
 }
 e->frame.live=false;e->dispatch_busy=false;return true;
}
