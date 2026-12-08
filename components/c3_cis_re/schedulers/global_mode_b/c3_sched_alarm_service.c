#include "c3_sched_rt.h"
#include "c3_sched_alarm_service.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
C3_SCHED_RT bool  c3_sched_alarm_readback_matches(const c3_sched_alarm_readback_t *r,uint32_t c)
{
 if(!r||!r->complete||!r->stable)return false;
 if(c==UINT32_MAX)return !(r->control&0x400u)&&r->sleep_coarse==UINT32_MAX;
 return c<=0x0fffffffu&&(r->control&0x400u)&&r->sleep_coarse==c&&r->coarse==c;
}
C3_SCHED_RT bool  c3_sched_alarm_readback_pair(const c3_sched_alarm_readback_t *a,const c3_sched_alarm_readback_t *b,c3_sched_alarm_readback_t *out)
{
 if(!a||!b||!out||!a->complete||!b->complete||overlap(a,sizeof *a,out,sizeof *out)||overlap(b,sizeof *b,out,sizeof *out)||
    a->control!=b->control||a->sleep_coarse!=b->sleep_coarse||a->coarse!=b->coarse)return false;
 *out=*b;out->stable=true;return true;
}
static C3_SCHED_RT bool  sample(const c3_sched_alarm_service_t *s,uint32_t *c,uint32_t *f)
{*c=UINT32_MAX;*f=UINT32_MAX;return s->now(s->context,c,f)&&*c<=0x0fffffffu&&*f<625;}
C3_SCHED_RT c3_sched_timer_command_result_t  c3_sched_alarm_service_apply(c3_sched_alarm_t *a,
 c3_sched_timer_owner_t *owner,uint32_t epoch,c3_sched_timer_command_t *cmd,
 const c3_sched_alarm_service_t *service,uint32_t *out,c3_sched_alarm_t *work)
{
 if(!a||!owner||!cmd||!service||!out||!work||!service->now||!service->set||!service->read||cmd->busy||cmd->uncertain||
    !c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT))return C3_TIMER_COMMAND_REFUSED;
 const void *p[]={a,owner,cmd,service,out,work};
 const size_t sizes[]={sizeof *a,sizeof *owner,sizeof *cmd,sizeof *service,sizeof *out,sizeof *work};
 for(unsigned i=0;i<6;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],sizes[i],p[j],sizes[j]))return C3_TIMER_COMMAND_REFUSED;
 c3_sched_alarm_service_t io=*service;uint32_t nc,nf,target;
 cmd->busy=true;
 if(!sample(&io,&nc,&nf)){cmd->busy=false;return C3_TIMER_COMMAND_REFUSED;}
 uint32_t generation=a->generation,revision=a->revision;*work=*a;
 if(!c3_sched_alarm_program(work,nc,nf,&target)||!c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  cmd->busy=false;return C3_TIMER_COMMAND_REFUSED;
 }
 uint32_t planned_revision=work->revision;
 c3_sched_alarm_readback_t r={0};
 if(io.set(io.context,target)&&io.read(io.context,&r)&&c3_sched_alarm_readback_matches(&r,target)&&sample(&io,&nc,&nf)&&
    a->generation==generation&&a->revision==revision&&work->generation==generation&&work->revision==planned_revision&&
    (target==UINT32_MAX||(((target-nc)&0x0fffffffu)>0&&((target-nc)&0x0fffffffu)<=0x07fffffeu))&&
    c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT)) {
  *a=*work;cmd->busy=false;*out=target;return C3_TIMER_COMMAND_CONFIRMED;
 }
 cmd->busy=false;cmd->uncertain=true;owner->uncertain=true;return C3_TIMER_COMMAND_UNKNOWN;
}
C3_SCHED_RT bool  c3_sched_alarm_transfer_begin_readback(c3_sched_timer_owner_t *s,c3_timer_owner_t to,
 const c3_sched_timer_quiescence_t *q,const c3_sched_alarm_readback_t *r,c3_sched_timer_ticket_t *out)
{
 if(!s||!q||!r||!out||overlap(s,sizeof *s,q,sizeof *q)||overlap(s,sizeof *s,r,sizeof *r)||
    overlap(out,sizeof *out,q,sizeof *q)||overlap(out,sizeof *out,r,sizeof *r)||!c3_sched_alarm_readback_matches(r,UINT32_MAX))return false;
 c3_sched_timer_quiescence_t checked=*q;checked.timer_disabled=true;checked.sleep_mirror_disabled=true;
 return c3_sched_timer_transfer_begin(s,to,&checked,out);
}
C3_SCHED_RT bool  c3_sched_alarm_transfer_complete_readback(c3_sched_timer_owner_t *s,c3_sched_timer_ticket_t t,
 const c3_sched_timer_quiescence_t *q,const c3_sched_alarm_readback_t *r,bool routes)
{
 if(!s||!q||!r||overlap(s,sizeof *s,q,sizeof *q)||overlap(s,sizeof *s,r,sizeof *r)||!c3_sched_alarm_readback_matches(r,UINT32_MAX))return false;
 c3_sched_timer_quiescence_t checked=*q;checked.timer_disabled=true;checked.sleep_mirror_disabled=true;
 return c3_sched_timer_transfer_complete(s,t,&checked,routes);
}
