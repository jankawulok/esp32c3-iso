#include "c3_sched_rt.h"
#include "c3_sched_timer_service.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  sample(const c3_sched_timer_service_t *io,uint32_t *c,uint32_t *f)
{*c=UINT32_MAX;*f=UINT32_MAX;return io->now(io->context,c,f)&&*c<=0x0fffffffu&&*f<625;}
static C3_SCHED_RT bool  same(const c3_iso_shadow_timer_plan_t *a,const c3_iso_shadow_timer_plan_t *b)
{return a->generation==b->generation&&a->revision==b->revision&&a->head_id==b->head_id&&
 a->has_head==b->has_head&&a->head_timing==b->head_timing&&
 a->target.coarse==b->target.coarse&&a->target.fine==b->target.fine;}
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
 uint32_t nc,nf;c3_iso_shadow_timer_plan_t plan,after;
 /* Busy also guards reentry through the time/read service callbacks. */
 cmd->busy=true;
 if(!sample(&io,&nc,&nf)||!c3_sched_bridge_timer(b,nc,nf,delay,&plan)||
    !c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  cmd->busy=false;return C3_TIMER_COMMAND_REFUSED;
 }
 c3_sched_timer_readback_t readback={0};
 if(io.set(io.context,plan.target)&&io.read(io.context,&readback)&&
    c3_sched_timer_readback_matches(&readback,plan.target)&&
    sample(&io,&nc,&nf)&&c3_sched_bridge_timer(b,nc,nf,delay,&after)&&
    same(&plan,&after)&&c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  cmd->busy=false;*out=plan.target;return C3_TIMER_COMMAND_CONFIRMED;
 }
 cmd->busy=false;cmd->uncertain=true;owner->uncertain=true;
 return C3_TIMER_COMMAND_UNKNOWN;
}
