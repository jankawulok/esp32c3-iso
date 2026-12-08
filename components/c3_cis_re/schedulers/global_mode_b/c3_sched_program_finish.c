#include "c3_sched_program_finish.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{
 if(!(((uintptr_t)a|(uintptr_t)b)&3u)) {
  const uint32_t *wa=a,*wb=b;size_t words=n/4u,tail=n&3u;
  for(size_t i=0;i<words;i++)if(wa[i]!=wb[i])return false;
  const uint8_t *xa=(const uint8_t *)a+(n-tail),*xb=(const uint8_t *)b+(n-tail);
  for(size_t i=0;i<tail;i++)if(xa[i]!=xb[i])return false;
  return true;
 }
 const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;
}
C3_SCHED_RT bool c3_sched_finish_plan_valid(const c3_sched_finish_plan_t *p)
{
 if(!p||p->slot>=16)return false;
 c3_sched_program_observation_t o;
 if(p->kind==C3_FINISH_NORMALIZE) {
  if(p->status||p->control||p->before.raw[258]!=1||p->slot!=p->before.raw[257]||
     p->after.raw[257]!=((p->before.raw[256]+1u)&15u)||
     !c3_sched_program_observe_publish(&p->before,&p->before,&o)||o.change!=C3_PROGRAM_OBS_NONE||
     !c3_sched_program_observe_publish(&p->after,&p->after,&o)||o.change!=C3_PROGRAM_OBS_NONE)return false;
  for(unsigned i=0;i<259;i++)if(i!=257&&p->before.raw[i]!=p->after.raw[i])return false;
  return true;
 }
 unsigned state=(p->control>>3)&7u;
 if(p->kind==C3_FINISH_END) {
  if(p->slot!=p->before.raw[256]||state<3||state>5||p->status!=(state==4?1:0)||
     !c3_sched_program_observe_pop(&p->before,&p->after,&o))return false;
 } else if(p->kind==C3_FINISH_SKIP) {
  if(p->status!=4||state!=6||!c3_sched_program_observe_skip(&p->before,&p->after,p->slot,p->control,&o))return false;
 } else return false;
 return o.change==C3_PROGRAM_OBS_ONE&&o.slot==p->slot;
}
C3_SCHED_RT bool c3_sched_finish_plan(const c3_sched_program_capture_image_t *image,
 c3_sched_finish_kind_t kind,unsigned selected,c3_sched_finish_plan_t *out)
{
 if(!image||!out||selected>=16||overlap(image,sizeof *image,out,sizeof *out))return false;
 c3_sched_finish_plan_t *p=out;
 *p=(c3_sched_finish_plan_t){0};p->before=image->software;p->after=image->software;p->kind=kind;p->slot=selected;
 if(kind==C3_FINISH_NORMALIZE) {
  p->after.raw[257]=(uint8_t)((p->before.raw[256]+1u)&15u);
 } else {
  if(!c3_sched_program_capture_control(image,selected,&p->control))return false;
  unsigned state=(p->control>>3)&7u;p->status=kind==C3_FINISH_SKIP?4:(state==4?1:0);
  p->after.raw[16*selected+12]=0;p->after.raw[258]--;
  if(kind==C3_FINISH_END) {
   unsigned next=selected;
   do {next=(next+1u)&15u;}while(next!=p->before.raw[257]&&!p->after.raw[16*next+12]);
   p->after.raw[256]=(uint8_t)next;
  } else if(selected==p->before.raw[256])p->after.raw[256]=(uint8_t)((selected+1u)&15u);
 }
 return c3_sched_finish_plan_valid(p);
}
C3_SCHED_RT bool c3_sched_finish_apply_owned(const c3_sched_finish_plan_t *p,c3_sched_program_snapshot_t *owned)
{
 if(!p||!owned||overlap(p,sizeof *p,owned,sizeof *owned)||!c3_sched_finish_plan_valid(p)||
    !equal(owned,&p->before,sizeof *owned))return false;
 *owned=p->after;return true;
}
static C3_SCHED_RT c3_sched_finish_result_t fault(c3_sched_finish_t *s)
{s->uncertain=true;s->busy=false;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;return C3_FINISH_UNCONFIRMED;}
static C3_SCHED_RT bool take_software(c3_sched_finish_t *s)
{
 bool ok=s->driver.capture_software
  ?s->driver.capture_software(s->driver.context,&s->image.software)
  :s->driver.capture(s->driver.context,&s->image);
 return ok&&c3_sched_engine_program_matches(s->engine,&s->image.software);
}
static C3_SCHED_RT bool capture(void *context,c3_sched_program_snapshot_t *out,bool *exclusive)
{
 c3_sched_finish_t *s=context;
 if(!s->busy||s->uncertain)return false;
 bool ok=s->driver.capture_software
  ?s->driver.capture_software(s->driver.context,&s->image.software)
  :s->driver.capture(s->driver.context,&s->image);
 if(!ok)return false;
 *out=s->image.software;*exclusive=true;return true;
}
static C3_SCHED_RT c3_sched_frame_result_t invoke(void *context,const c3_sched_frame_request_t *r)
{
 c3_sched_finish_t *s=context;uint16_t control;
 if(!s->busy||s->uncertain||!c3_sched_program_capture_control(&s->image,r->ticket.slot,&control)||
    control!=s->plan.control||r->ticket.slot!=s->plan.slot||r->ticket.status_raw!=s->plan.status)return C3_FRAME_REFUSED;
 return s->driver.invoke(s->driver.context,r);
}
static C3_SCHED_RT bool take(c3_sched_finish_t *s)
{return s->driver.capture(s->driver.context,&s->image)&&c3_sched_engine_program_matches(s->engine,&s->image.software);}
static C3_SCHED_RT bool retire(c3_sched_finish_t *s)
{
 c3_sched_frame_driver_t d={s,capture,invoke};
 if(s->completed==UINT32_MAX||c3_sched_frame_run(&s->frame,s->engine,s->plan.slot,s->plan.status,&d)!=C3_FRAME_RETURNED||
    !equal(&s->image.software,&s->plan.before,sizeof s->plan.before)||
    !s->driver.commit(s->driver.context,&s->plan)||
    !(s->driver.capture_software
      ?s->driver.capture_software(s->driver.context,&s->image.software)
      :s->driver.capture(s->driver.context,&s->image))||
    !equal(&s->image.software,&s->plan.after,sizeof s->plan.after)||
    c3_sched_frame_retire(&s->frame,s->engine,&s->image.software,s->plan.control,true)!=C3_FRAME_RETURNED)return false;
 s->completed++;return true;
}
C3_SCHED_RT c3_sched_finish_result_t c3_sched_finish_run(c3_sched_finish_t *s,c3_sched_engine_t *e,
 c3_sched_finish_kind_t kind,const c3_sched_finish_driver_t *d)
{
 if(!s||!e||!d||!d->capture||!d->invoke||!d->commit||!d->idle||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d)||
    s->busy||s->uncertain||s->frame.pending_retirement||s->frame.uncertain||
    (kind!=C3_FINISH_END&&kind!=C3_FINISH_SKIP)||!c3_sched_engine_valid(e)||e->fault||e->dispatch_busy||e->frame.live)return C3_FINISH_REFUSED;
 s->engine=e;s->driver=*d;s->busy=true;
 if(!take(s))return fault(s);
 if(!s->image.software.raw[258]) {
  if(!s->driver.idle(s->driver.context))return fault(s);
  s->busy=false;return C3_FINISH_IDLE;
 }
 if(kind==C3_FINISH_END) {
  unsigned slot=s->image.software.raw[256];uint16_t control;
  if(!c3_sched_program_capture_control(&s->image,slot,&control))return fault(s);
  unsigned state=(control>>3)&7u;
  if(state<3||state>5){s->busy=false;return C3_FINISH_IDLE;}
  if(!c3_sched_finish_plan(&s->image,kind,slot,&s->plan)||!retire(s))return fault(s);
 } else {
  unsigned cursor=s->image.software.raw[256];
  for(unsigned scanned=0;scanned<=16;scanned++) {
   if(!take(s))return fault(s);
   if(!s->image.software.raw[258])break;
   if(cursor==s->image.software.raw[257]) {
    if(s->image.software.raw[258]==1&&s->image.software.raw[257]!=((s->image.software.raw[256]+1u)&15u)) {
     if(!c3_sched_finish_plan(&s->image,C3_FINISH_NORMALIZE,cursor,&s->plan)||
        !s->driver.commit(s->driver.context,&s->plan)||!take_software(s)||
        !equal(&s->image.software,&s->plan.after,sizeof s->plan.after))return fault(s);
    }
    s->busy=false;return C3_FINISH_SCAN_DONE;
   }
   if(scanned==16)return fault(s);
   if(s->image.software.raw[16*cursor+12]) {
    uint16_t control;if(!c3_sched_program_capture_control(&s->image,cursor,&control))return fault(s);
    if(((control>>3)&7u)==6&&(!c3_sched_finish_plan(&s->image,kind,cursor,&s->plan)||!retire(s)))return fault(s);
   }
   cursor=(cursor+1u)&15u;
  }
 }
 if(!take_software(s))return fault(s);
 if(!s->image.software.raw[258]&&!s->driver.idle(s->driver.context))return fault(s);
 s->busy=false;return C3_FINISH_RETIRED;
}
