#include "c3_sched_plan_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool ready(const c3_sched_plan_entry_t *s)
{return s&&s->initialized&&s->plan&&!overlap(s,sizeof *s,s->plan,sizeof *s->plan)&&
 s->generation==s->plan->generation&&c3_sched_plan_valid(s->plan)&&s->driver.guard&&s->driver.now&&
 s->driver.publish&&s->driver.write_query&&s->driver.refresh_node&&s->driver.notify;}
static C3_SCHED_RT bool current(c3_sched_plan_entry_t *s)
{return s->driver.guard(s->driver.context)&&ready(s)&&!s->uncertain&&s->plan->revision==s->revision;}
static C3_SCHED_RT bool publish(c3_sched_plan_entry_t *s)
{return s->driver.publish(s->driver.context,s->conflict)&&current(s);}
static C3_SCHED_RT c3_sched_plan_entry_result_t fault(c3_sched_plan_entry_t *s)
{s->uncertain=true;s->busy=false;return C3_PLAN_ENTRY_FAULT;}
static C3_SCHED_RT uint32_t now(c3_sched_plan_entry_t *s)
{uint32_t n=UINT32_MAX;if(!s->driver.now(s->driver.context,&n)||!current(s))return UINT32_MAX;return n;}
bool c3_sched_plan_entry_init(c3_sched_plan_entry_t *s,c3_sched_plan_t *plan,
 const c3_sched_plan_entry_driver_t *d,uint32_t budget,c3_sched_plan_set_profile_t profile)
{
 if(!s||!plan||!d||!budget||(profile!=C3_PLAN_SET_ROM_COMBINED&&profile!=C3_PLAN_SET_ARCHIVE_APPEND)||
    overlap(s,sizeof *s,plan,sizeof *plan)||overlap(s,sizeof *s,d,sizeof *d)||overlap(plan,sizeof *plan,d,sizeof *d)||
    !c3_sched_plan_valid(plan)||!d->guard||!d->now||!d->publish||!d->write_query||!d->refresh_node||!d->notify)return false;
 *s=(c3_sched_plan_entry_t){.plan=plan,.driver=*d,.generation=plan->generation,.step_budget=budget,.set_profile=profile,.initialized=true};return true;
}
static C3_SCHED_RT bool conflict_check(c3_sched_plan_entry_t *s,uintptr_t candidate_cookie)
{
 if(!s->candidate.period||!s->candidate.opaque12)return false;
 c3_sched_plan_offset_t q={.period=s->candidate.period,.width=s->candidate.opaque12,
  .offset=s->candidate.offset,.exclude_tag=s->candidate.tag_raw,.check_only=true};
 c3_sched_plan_offset_result_t result;
 uint32_t n=now(s);if(n>0x0fffffffu||!c3_sched_plan_offset_request(s->plan,&q,n,s->step_budget,&result,&s->workspace))return false;
 s->revision=s->plan->revision;s->status=result.status;s->conflict=result.conflict_cookie;
 const c3_sched_plan_prefix_t *other=NULL;uintptr_t other_cookie=0;
 for(unsigned i=0;i<s->plan->count;i++)if(s->plan->nodes[i].cookie==s->conflict) {other=&s->plan->nodes[i].value;other_cookie=s->plan->nodes[i].cookie;}
 if(!c3_sched_plan_conflict_select(&s->candidate,other,result.status,&s->notification)||!publish(s))return false;
 if(s->notification.source!=C3_PLAN_NOTIFY_NONE) {
  uintptr_t selected=s->notification.source==C3_PLAN_NOTIFY_CANDIDATE?candidate_cookie:other_cookie;
  if(!selected||!s->driver.notify(s->driver.context,selected,s->notification.target_raw,s->notification.argument_raw)||!current(s))return false;
 }
 return true;
}
C3_SCHED_RT c3_sched_plan_entry_result_t c3_sched_plan_entry_run(c3_sched_plan_entry_t *s,
 c3_sched_plan_entry_operation_t op,const uintptr_t r[6],const uint32_t origin[2],const void *raw,size_t n,
 const c3_sched_plan_native_hook_t *hook)
{
 if(!ready(s)||s->uncertain||!r||!origin||s->completed==UINT32_MAX)return C3_PLAN_ENTRY_REFUSED;
 const void *p[]={s,s->plan,r,origin,raw,hook};size_t z[]={sizeof *s,sizeof *s->plan,6*sizeof *r,2*sizeof *origin,raw?n:0,hook?sizeof *hook:0};
 for(unsigned i=0;i<6;i++)for(unsigned j=0;j<i;j++)if(z[i]&&z[j]&&overlap(p[i],z[i],p[j],z[j]))return C3_PLAN_ENTRY_REFUSED;
 for(unsigned i=0;i<6;i++)if(r[i]>UINT32_MAX)return C3_PLAN_ENTRY_REFUSED;
 if(op<C3_PLAN_ENTRY_CHK||op>C3_PLAN_ENTRY_CONFLICT)return C3_PLAN_ENTRY_REFUSED;
 if(s->busy)return fault(s);
 if((op==C3_PLAN_ENTRY_SET||op==C3_PLAN_ENTRY_CONFLICT)&&(!raw||n<28||!r[0]||r[0]!=origin[0]||origin[1]))return C3_PLAN_ENTRY_REFUSED;
 if(op==C3_PLAN_ENTRY_OFFSET_MAX&&r[3]>UINT16_MAX)return C3_PLAN_ENTRY_REFUSED;
 s->busy=true;s->revision=s->plan->revision;s->status=0;
 if(!current(s))goto failed;
 if(op==C3_PLAN_ENTRY_DEFAULT_HOOK)goto done;
 if(!publish(s))goto failed;
 if(op==C3_PLAN_ENTRY_WRAP) {
  if(!c3_sched_plan_wrap(s->plan))goto failed;
  s->revision=s->plan->revision;
 } else if(op==C3_PLAN_ENTRY_REMOVE) {
  bool removed=false;
  if(r[0]&&!c3_sched_plan_remove(s->plan,s->generation,r[0],&removed))goto failed;
  s->status=removed?1:0;s->revision=s->plan->revision;
 } else if(op==C3_PLAN_ENTRY_OFFSET_MAX) {
  if(!c3_sched_plan_offset_max(s->plan,(uint32_t)r[0],(uint32_t)r[1],(uint32_t)r[2],(uint16_t)r[3],&s->status))goto failed;
 } else if(op==C3_PLAN_ENTRY_SET||op==C3_PLAN_ENTRY_CONFLICT) {
  if(!c3_sched_plan_decode(raw,n,&s->candidate))goto failed;
  if((op==C3_PLAN_ENTRY_CONFLICT||s->set_profile==C3_PLAN_SET_ROM_COMBINED)&&!conflict_check(s,r[0]))goto failed;
  if(op==C3_PLAN_ENTRY_SET) {
   if(!s->driver.refresh_node(s->driver.context,r[0],s->snapshot)||!current(s)||!c3_sched_plan_decode(s->snapshot,28,&s->candidate))goto failed;
   uint32_t id;if(!c3_sched_plan_append(s->plan,r[0],&s->candidate,&id))goto failed;
   s->revision=s->plan->revision;
  }
 } else {
  c3_sched_plan_native_operation_t native;
  uintptr_t regs[6];for(unsigned i=0;i<6;i++)regs[i]=r[i];
  if(op==C3_PLAN_ENTRY_CHK) {native=C3_PLAN_NATIVE_OFFSET;regs[0]=1;regs[1]=0;regs[2]=0;regs[3]=r[0];}
  else if(op==C3_PLAN_ENTRY_INTERVAL)native=C3_PLAN_NATIVE_INTERVAL;
  else if(op==C3_PLAN_ENTRY_OFFSET)native=C3_PLAN_NATIVE_OFFSET;
  else if(op==C3_PLAN_ENTRY_REQUEST)native=C3_PLAN_NATIVE_REQUEST;
  else if(op==C3_PLAN_ENTRY_POSITION)native=C3_PLAN_NATIVE_POSITION;
  else goto failed;
  uint32_t nc=now(s);if(nc>0x0fffffffu||!raw||!c3_sched_plan_native_stage(s->plan,native,regs,origin,raw,n,hook,nc,s->step_budget,&s->proposal,&s->stage,&s->workspace))goto failed;
  s->revision=s->plan->revision;s->status=s->proposal.status;
  if(op==C3_PLAN_ENTRY_CHK||op==C3_PLAN_ENTRY_OFFSET||op==C3_PLAN_ENTRY_REQUEST)s->conflict=s->proposal.conflict_cookie;
  for(unsigned i=0;i<s->proposal.length;i++)s->written[i]=s->proposal.expected[i];
  if(!c3_sched_plan_native_apply_copy(s->plan,&s->proposal,s->written,sizeof s->written)||
     !s->driver.write_query(s->driver.context,&s->proposal,s->written)||!current(s))goto failed;
 }
 if(!publish(s))goto failed;
 done:s->completed++;s->busy=false;return C3_PLAN_ENTRY_DONE;
 failed:return fault(s);
}
