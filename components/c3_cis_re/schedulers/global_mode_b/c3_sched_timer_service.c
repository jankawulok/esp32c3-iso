#include "c3_sched_rt.h"
#include "c3_sched_timer_service.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  sample(const c3_sched_timer_service_t *io,uint32_t *c,uint32_t *f)
{*c=UINT32_MAX;*f=UINT32_MAX;return io->now(io->context,c,f)&&*c<=0x0fffffffu&&*f<625;}
static C3_SCHED_RT bool  target_ahead(c3_iso_timer_target_t target,uint32_t nc,uint32_t nf)
{
 if(target.coarse>0x0fffffffu||target.fine>=625u||nc>0x0fffffffu||nf>=625u)return false;
 uint64_t t=(uint64_t)target.coarse*625u+target.fine;
 uint64_t now=(uint64_t)nc*625u+nf;
 uint64_t diff=t>=now?t-now:C3_ISO_SCHED_WRAP-(now-t);
 return diff>0u&&diff<C3_ISO_SCHED_WRAP/2u;
}
C3_SCHED_RT c3_sched_timer_command_result_t  c3_sched_timer_service_apply(const c3_sched_bridge_t *b,
 c3_sched_timer_owner_t *owner,uint32_t epoch,uint8_t delay,c3_sched_timer_command_t *cmd,
 const c3_sched_timer_service_t *service,c3_iso_timer_target_t *out)
{
 if(!b||!owner||!cmd||!service||!out||!service->now||!service->set||!service->read||
    cmd->busy||cmd->uncertain||!c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT))return C3_TIMER_COMMAND_REFUSED;
 const void *ptrs[]={b,owner,cmd,service,out};
 const size_t sizes[]={sizeof *b,sizeof *owner,sizeof *cmd,sizeof *service,sizeof *out};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<i;j++)
  if(overlap(ptrs[i],sizes[i],ptrs[j],sizes[j]))return C3_TIMER_COMMAND_REFUSED;
 c3_sched_timer_service_t io=*service;
 uint32_t nc,nf;c3_iso_shadow_timer_plan_t plan;
 /* Busy also guards reentry through the time/read service callbacks. */
 cmd->busy=true;
 if(!sample(&io,&nc,&nf)||!c3_sched_bridge_valid(b)||b->calendar.uncertain||
    !c3_iso_shadow_timer_plan(&b->calendar,nc,nf,delay,&plan)||
    !c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  cmd->busy=false;return C3_TIMER_COMMAND_REFUSED;
 }
 c3_sched_timer_readback_t readback={0};
 if(io.set(io.context,plan.target)&&io.read(io.context,&readback)&&
    c3_sched_timer_readback_matches(&readback,plan.target)&&
    sample(&io,&nc,&nf)&&c3_sched_bridge_valid(b)&&!b->calendar.uncertain&&
    b->calendar.generation==plan.generation&&b->calendar.revision==plan.revision&&
    (plan.has_head?(b->calendar.count!=0&&b->calendar.pending[0].id==plan.head_id&&
                    target_ahead(plan.target,nc,nf)):(b->calendar.count==0))&&
    c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  cmd->busy=false;*out=plan.target;return C3_TIMER_COMMAND_CONFIRMED;
 }
 cmd->busy=false;cmd->uncertain=true;owner->uncertain=true;
 return C3_TIMER_COMMAND_UNKNOWN;
}
