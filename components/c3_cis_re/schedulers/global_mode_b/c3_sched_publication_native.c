#include "c3_sched_publication_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PUBLICATION
#include "esp_memory_utils.h"
extern uint8_t sch_arb_env[];
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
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
static C3_SCHED_RT bool params(const c3_sched_publication_native_t *s)
{
 return range(s,sizeof *s)&&!s->uncertain&&(!s->allow_task_excluded||C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY)&&range(s->engine,sizeof *s->engine)&&range(sch_arb_env,20)&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&!overlap(s,sizeof *s,sch_arb_env,20)&&
  executable((uintptr_t)s->verify_context)&&range(s->clock,sizeof *s->clock)&&
  s->clock->hs_owner==&s->engine->hs_owner&&s->clock->hus_owner==&s->engine->hus_owner&&
  c3_sched_engine_valid(s->engine)&&!s->engine->fault;
}
static C3_SCHED_RT bool ready(const c3_sched_publication_native_t *s)
{return params(s)&&(s->allow_task_excluded?c3_sched_rt_clock_excluded_ready(s->clock):c3_sched_rt_clock_irq_ready(s->clock));}
static C3_SCHED_RT bool outside(const c3_sched_publication_native_t *s,const void *p,size_t n)
{
 return range(p,n)&&!overlap(p,n,s,sizeof *s)&&!overlap(p,n,s->engine,sizeof *s->engine)&&!overlap(p,n,sch_arb_env,20)&&
  !overlap(p,n,s->clock,sizeof *s->clock)&&!overlap(p,n,(void *)s->clock->modules,0x2e0)&&!overlap(p,n,(void *)s->clock->osi,28);
}
static C3_SCHED_RT bool gate(c3_sched_publication_native_t *s)
{
 const c3_sched_engine_t *e=s->engine;const c3_sched_rt_clock_t *clock=s->clock;
 bool allow_task=s->allow_task_excluded;
 void *context=s->context;bool (*verify)(void *,const c3_sched_engine_t *)=s->verify_context;
 uint32_t generation=e->bridge.events.generation,revision=e->bridge.calendar.revision;
 return verify(context,e)&&s->engine==e&&s->clock==clock&&s->context==context&&s->verify_context==verify&&s->allow_task_excluded==allow_task&&
  ready(s)&&e->bridge.events.generation==generation&&e->bridge.calendar.revision==revision;
}
static C3_SCHED_RT bool read(void *context,uint8_t roots[20],c3_sched_publication_source_t *out,unsigned cap,unsigned *count)
{
 c3_sched_publication_native_t *s=context;
 if(!ready(s)||s->busy||cap!=C3_ISO_SCHED_CAPACITY||!outside(s,roots,20)||!outside(s,out,cap*sizeof *out)||
    !outside(s,count,sizeof *count)||overlap(roots,20,out,cap*sizeof *out)||overlap(roots,20,count,sizeof *count)||
    overlap(out,cap*sizeof *out,count,sizeof *count))return false;
 s->busy=true;if(!gate(s))goto failed;
 unsigned n=0;copy(roots,sch_arb_env,20);
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(s->engine->records[i].used) {
  const c3_sched_native_admission_t *a=&s->engine->records[i].admission;c3_sched_event_t event;
  if(!c3_sched_bridge_lookup(&s->engine->bridge,a->key,&event))goto failed;
  if(!(event.owners&C3_SCHED_OWNER_ARBITER))continue;
  if(n>=cap||!outside(s,(void *)event.producer_cookie,36)||
     overlap((void *)event.producer_cookie,36,out,cap*sizeof *out)||overlap((void *)event.producer_cookie,36,roots,20)||
     overlap((void *)event.producer_cookie,36,count,sizeof *count))goto failed;
  out[n].key=event.key;out[n].cookie=event.producer_cookie;copy(out[n].raw,(void *)event.producer_cookie,36);n++;
 }
 __asm__ volatile("fence iorw,iorw":::"memory");copy(s->roots,sch_arb_env,20);
 if(!equal(roots,s->roots,20))goto failed;
 for(unsigned i=0;i<n;i++){copy(s->verify[i].raw,(void *)out[i].cookie,36);if(!equal(out[i].raw,s->verify[i].raw,36))goto failed;}
 if(!gate(s))goto failed;
 *count=n;s->busy=false;return true;
 failed:s->uncertain=true;s->busy=false;return false;
}
static C3_SCHED_RT bool write(void *context,const c3_sched_publication_plan_t *p)
{
 c3_sched_publication_native_t *s=context;
 if(!ready(s)||s->busy||!outside(s,p,sizeof *p)||!c3_sched_publication_valid(s->engine,p))return false;
 s->busy=true;if(!gate(s))goto failed;
 copy(s->roots,sch_arb_env,20);if(!equal(s->roots,p->before,20))goto failed;
 for(unsigned i=0;i<p->count;i++) {
  const c3_sched_publication_node_t *n=&p->nodes[i];
  if(!outside(s,(void *)n->cookie,36)||overlap((void *)n->cookie,36,p,sizeof *p))goto failed;
  copy(s->verify[i].raw,(void *)n->cookie,36);if(!equal(s->verify[i].raw,n->before,36))goto failed;
 }
 if(!gate(s)||!c3_sched_publication_valid(s->engine,p))goto failed;
 for(unsigned i=0;i<p->count;i++) {
  volatile uint8_t *node=(void *)p->nodes[i].cookie;
  for(unsigned b=0;b<36;b++)if(p->nodes[i].before[b]!=p->nodes[i].after[b])node[b]=p->nodes[i].after[b];
 }
 __asm__ volatile("fence iorw,iorw":::"memory");
 volatile uint8_t *roots=sch_arb_env;
 for(unsigned b=0;b<20;b++)roots[b]=p->after[b];
 __asm__ volatile("fence iorw,iorw":::"memory");
 copy(s->roots,sch_arb_env,20);if(!equal(s->roots,p->after,20)||!gate(s))goto failed;
 for(unsigned i=0;i<p->count;i++){copy(s->verify[i].raw,(void *)p->nodes[i].cookie,36);if(!equal(s->verify[i].raw,p->nodes[i].after,36))goto failed;}
 s->busy=false;return true;
 failed:s->uncertain=true;s->busy=false;return false;
}
bool c3_sched_publication_native_bind(c3_sched_publication_native_t *s,c3_sched_publication_driver_t *out)
{
 c3_sched_clock_binding_t clock;
 if(!params(s)||s->busy||!outside(s,out,sizeof *out)||!c3_sched_rt_clock_native_bind(s->clock,&clock))return false;
 *out=(c3_sched_publication_driver_t){s,read,write};return true;
}
#else
bool c3_sched_publication_native_bind(c3_sched_publication_native_t *s,c3_sched_publication_driver_t *out)
{(void)s;(void)out;return false;}
#endif
