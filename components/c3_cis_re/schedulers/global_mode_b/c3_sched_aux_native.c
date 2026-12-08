#include "c3_sched_aux_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_AUX_NATIVE
#include "esp_memory_utils.h"
extern uint8_t sch_alarm_env[],sch_plan_env[],sch_slice_env[],sch_slice_params[],g_time_msb;
extern uint32_t g_conflict_elt;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{
 if(!(((uintptr_t)a|(uintptr_t)b|(uintptr_t)n)&3u)) {
  const uint32_t *x=a,*y=b;
  for(size_t i=0;i<n/4u;i++)if(x[i]!=y[i])return false;
  return true;
 }
 const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;
}
static C3_SCHED_RT void copy(void *to,const void *from,size_t n)
{
 if(!(((uintptr_t)to|(uintptr_t)from|(uintptr_t)n)&3u)) {
  uint32_t *x=to;const volatile uint32_t *y=from;
  for(size_t i=0;i<n/4u;i++)x[i]=y[i];
  return;
 }
 uint8_t *x=to;const volatile uint8_t *y=from;for(size_t i=0;i<n;i++)x[i]=y[i];
}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool params(const c3_sched_aux_native_t *s)
{
 return range(s,sizeof *s)&&!((uintptr_t)s&3u)&&!s->uncertain&&(!s->allow_task_excluded||C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY)&&range(s->engine,sizeof *s->engine)&&range(s->clock,sizeof *s->clock)&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&!overlap(s,sizeof *s,s->clock,sizeof *s->clock)&&
  executable((uintptr_t)s->verify_context)&&range(sch_alarm_env,8)&&range(sch_plan_env,8)&&range(sch_slice_env,96)&&range(sch_slice_params,8)&&
  range(&g_time_msb,1)&&range(&g_conflict_elt,4)&&s->clock->hs_owner==&s->engine->hs_owner&&s->clock->hus_owner==&s->engine->hus_owner;
}
static C3_SCHED_RT bool outside(const c3_sched_aux_native_t *s,const void *p,size_t n)
{
 return range(p,n)&&!overlap(p,n,s,sizeof *s)&&!overlap(p,n,s->engine,sizeof *s->engine)&&!overlap(p,n,s->clock,sizeof *s->clock)&&
  !overlap(p,n,sch_alarm_env,8)&&!overlap(p,n,sch_plan_env,8)&&!overlap(p,n,sch_slice_env,96)&&!overlap(p,n,sch_slice_params,8)&&
  !overlap(p,n,&g_time_msb,1)&&!overlap(p,n,&g_conflict_elt,4)&&!overlap(p,n,(void *)s->clock->modules,0x2e0)&&!overlap(p,n,(void *)s->clock->osi,28);
}
static C3_SCHED_RT bool ready_fast(const c3_sched_aux_native_t *s)
{
 return s&&!s->uncertain&&s->engine&&!s->engine->fault&&s->clock&&s->verify_context&&
  (s->allow_task_excluded?c3_sched_rt_clock_excluded_ready(s->clock):c3_sched_rt_clock_irq_ready(s->clock));
}
static C3_SCHED_RT bool gate_verify(c3_sched_aux_native_t *s,uint32_t *a_out,uint32_t *p_out,uint32_t *c_out,uint32_t *g_out)
{
 const c3_sched_engine_t *e=s->engine;const c3_sched_rt_clock_t *clock=s->clock;
 bool allow_task=s->allow_task_excluded;
 void *context=s->context;bool (*verify)(void *,const c3_sched_engine_t *)=s->verify_context;
 uint32_t a=e->alarms.revision,p=e->plans.revision,c=e->slices.revision,g=e->bridge.events.generation;
 if(!verify(context,e)||s->engine!=e||s->clock!=clock||s->context!=context||s->verify_context!=verify||
    s->allow_task_excluded!=allow_task||e->fault||e->alarms.revision!=a||e->plans.revision!=p||
    e->slices.revision!=c||e->bridge.events.generation!=g)return false;
 *a_out=a;*p_out=p;*c_out=c;*g_out=g;return true;
}
static C3_SCHED_RT bool gate_tail(const c3_sched_aux_native_t *s,uint32_t a,uint32_t p,uint32_t c,uint32_t g)
{
 const c3_sched_engine_t *e=s->engine;
 return !s->uncertain&&e&&!e->fault&&e->alarms.revision==a&&e->plans.revision==p&&
  e->slices.revision==c&&e->bridge.events.generation==g;
}
static C3_SCHED_RT void capture(c3_sched_aux_image_t *out)
{
 copy(out->alarm,sch_alarm_env,8);copy(out->plan,sch_plan_env,8);copy(out->slice,sch_slice_env,96);copy(out->params,sch_slice_params,8);
 out->msb=*(volatile uint8_t *)&g_time_msb;out->conflict=*(volatile uint32_t *)&g_conflict_elt;
}
static C3_SCHED_RT bool image_equal(const c3_sched_aux_image_t *a,const c3_sched_aux_image_t *b)
{return equal(a->alarm,b->alarm,8)&&equal(a->plan,b->plan,8)&&equal(a->slice,b->slice,96)&&equal(a->params,b->params,8)&&a->msb==b->msb&&a->conflict==b->conflict;}
static C3_SCHED_RT bool read(void *context,c3_sched_aux_image_t *out,c3_sched_aux_source_t *nodes,unsigned cap,unsigned *count)
{
 c3_sched_aux_native_t *s=context;
 if(!ready_fast(s)||s->busy||cap!=C3_SCHED_AUX_NODES||!range(out,sizeof *out)||!range(nodes,cap*sizeof *nodes)||!range(count,sizeof *count)||
    overlap(out,sizeof *out,nodes,cap*sizeof *nodes)||overlap(out,sizeof *out,count,sizeof *count)||overlap(nodes,cap*sizeof *nodes,count,sizeof *count))return false;
 uint32_t ar,pr,sr,gr;
 s->busy=true;if(!gate_verify(s,&ar,&pr,&sr,&gr))goto failed;capture(out);unsigned n=0;
 for(unsigned list=0;list<2;list++) {
  unsigned len=list?s->engine->plans.count:s->engine->alarms.count;
  for(unsigned i=0;i<len;i++) {
   uintptr_t cookie=list?s->engine->plans.nodes[i].cookie:s->engine->alarms.pending[i].cookie;unsigned bytes=list?28:12;
   if(n>=cap||!cookie||(cookie&3u)||!range((void *)cookie,bytes))goto failed;
   nodes[n]=(c3_sched_aux_source_t){.kind=list?C3_AUX_PLAN:C3_AUX_ALARM,.id=list?s->engine->plans.nodes[i].id:s->engine->alarms.pending[i].id,.cookie=cookie};
   copy(nodes[n].raw,(void *)cookie,bytes);n++;
  }
 }
 if(!gate_tail(s,ar,pr,sr,gr))goto failed;
 *count=n;s->busy=false;return true;
 failed:s->uncertain=true;s->busy=false;return false;
}
static C3_SCHED_RT void store(void *to,const void *from,size_t n)
{
 if(!(((uintptr_t)to|(uintptr_t)from|(uintptr_t)n)&3u)) {
  volatile uint32_t *x=to;const uint32_t *y=from;
  for(size_t i=0;i<n/4u;i++)x[i]=y[i];
  return;
 }
 volatile uint8_t *x=to;const uint8_t *y=from;for(size_t i=0;i<n;i++)x[i]=y[i];
}
static C3_SCHED_RT bool write(void *context,const c3_sched_aux_plan_t *p)
{
 c3_sched_aux_native_t *s=context;
 if(!ready_fast(s)||s->busy||!outside(s,p,sizeof *p))return false;
 uint32_t ar,pr,sr,gr;
 s->busy=true;if(!gate_verify(s,&ar,&pr,&sr,&gr))goto failed;capture(&s->verify);if(!image_equal(&s->verify,&p->before))goto failed;
 for(unsigned i=0;i<p->count;i++) {
  const c3_sched_aux_source_t *n=&p->nodes[i].source;unsigned bytes=n->kind==C3_AUX_ALARM?12:28;
  if(!outside(s,(void *)n->cookie,bytes)||overlap((void *)n->cookie,bytes,p,sizeof *p))goto failed;
  copy(s->node,(void *)n->cookie,bytes);if(!equal(s->node,n->raw,bytes))goto failed;
 }
 if(!c3_sched_aux_valid(s->engine,p)||!gate_tail(s,ar,pr,sr,gr))goto failed;
 for(unsigned i=0;i<p->count;i++)store((void *)p->nodes[i].source.cookie,p->nodes[i].after,p->nodes[i].source.kind==C3_AUX_ALARM?12:28);
 __asm__ volatile("fence iorw,iorw":::"memory");
 store(sch_alarm_env,p->after.alarm,8);store(sch_plan_env,p->after.plan,8);store(sch_slice_env,p->after.slice,96);store(sch_slice_params,p->after.params,8);
 *(volatile uint8_t *)&g_time_msb=p->after.msb;*(volatile uint32_t *)&g_conflict_elt=p->after.conflict;
 __asm__ volatile("fence iorw,iorw":::"memory");capture(&s->verify);
 if(!image_equal(&s->verify,&p->after)||!gate_tail(s,ar,pr,sr,gr))goto failed;
 for(unsigned i=0;i<p->count;i++){unsigned bytes=p->nodes[i].source.kind==C3_AUX_ALARM?12:28;copy(s->node,(void *)p->nodes[i].source.cookie,bytes);if(!equal(s->node,p->nodes[i].after,bytes))goto failed;}
 s->busy=false;return true;
 failed:s->uncertain=true;s->busy=false;return false;
}
bool c3_sched_aux_native_bind(c3_sched_aux_native_t *s,c3_sched_aux_driver_t *out)
{
 c3_sched_clock_binding_t clock;
 if(!params(s)||!c3_sched_engine_valid(s->engine)||s->busy||!outside(s,out,sizeof *out)||!c3_sched_rt_clock_native_bind(s->clock,&clock))return false;
 *out=(c3_sched_aux_driver_t){s,read,write};return true;
}
#else
bool c3_sched_aux_native_bind(c3_sched_aux_native_t *s,c3_sched_aux_driver_t *out){(void)s;(void)out;return false;}
#endif
