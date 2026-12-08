#include "c3_sched_plan_entry_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_plan_entry_native_t *active;
static C3_SCHED_RT bool planner_native_range(const void *p,size_t n,unsigned align)
{uintptr_t a=(uintptr_t)p;return a&&!(a&(align-1))&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool planner_native_overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool planner_native_executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool planner_native_equal(const uint8_t *a,const uint8_t *b,unsigned n)
{for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return false;return true;}
static C3_SCHED_RT void planner_native_copy(void *to,const void *from,unsigned n)
{uint8_t *o=to;const volatile uint8_t *p=from;for(unsigned i=0;i<n;i++)o[i]=p[i];}
static C3_SCHED_RT bool planner_native_params(const c3_sched_plan_entry_native_t *s)
{
 if(!planner_native_range(s,sizeof *s,4)||s->uncertain||!planner_native_range(s->owner,sizeof *s->owner,4)||
    planner_native_overlap(s,sizeof *s,s->owner,sizeof *s->owner)||!planner_native_range(s->owner->engine,sizeof *s->owner->engine,4)||
    planner_native_overlap(s,sizeof *s,s->owner->engine,sizeof *s->owner->engine)||!planner_native_executable((uintptr_t)s->source)||
    !planner_native_executable((uintptr_t)s->notification)||!s->step_budget||!planner_native_executable(s->expected_hook))return false;
 const volatile uint8_t *body=(const void *)(uintptr_t)s->expected_hook;
 if(body[0]!=0x01||body[1]!=0x45||body[2]!=0x82||body[3]!=0x80)return false;
 if(s->set_profile==C3_PLAN_SET_ROM_COMBINED)
  return s->original_set==0x40001534u&&*(volatile const uint32_t *)(uintptr_t)0x40001534u==0x0242f06fu;
 if(s->set_profile==C3_PLAN_SET_ARCHIVE_APPEND) {
  uintptr_t expected;__asm__ volatile("la %0,r_sch_plan_set_hack":"=r"(expected));
  return s->original_set==expected;
 }
 return false;
}
static bool plan_publish(void *,uintptr_t);
static bool plan_now(void *,uint32_t *);
static bool plan_write(void *,const c3_sched_plan_native_proposal_t *,const uint8_t [32]);
static bool plan_refresh(void *,uintptr_t,uint8_t [28]);
static bool plan_notify(void *,uintptr_t,uint32_t,uint32_t);
static C3_SCHED_RT bool plan_guard(void *p)
{
 c3_sched_plan_entry_native_t *s=p;
 return planner_native_params(s)&&s->bound&&active==s&&s->service.initialized&&s->service.plan==&s->owner->engine->plans&&
  s->service.driver.context==s&&s->service.driver.guard==plan_guard&&s->service.driver.now==plan_now&&
  s->service.driver.publish==plan_publish&&s->service.driver.write_query==plan_write&&
  s->service.driver.refresh_node==plan_refresh&&s->service.driver.notify==plan_notify&&c3_sched_remove_native_ready(s->owner);
}
static C3_SCHED_RT bool planner_native_outside(const c3_sched_plan_entry_native_t *s,uintptr_t ptr,unsigned n,unsigned align)
{
 if(!planner_native_range((void *)ptr,n,align))return false;
 const c3_sched_remove_native_t *o=s->owner;
 const void *p[]={s,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer,(void *)o->clock->modules,(void *)o->clock->osi,&active};
 size_t z[]={sizeof *s,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer,0x2e0,28,sizeof active};
 for(unsigned i=0;i<12;i++)if(planner_native_overlap((void *)ptr,n,p[i],z[i]))return false;
 return true;
}
static C3_SCHED_RT bool planner_native_qualified(c3_sched_plan_entry_native_t *s,uintptr_t ptr,unsigned n,unsigned align,bool writable)
{return planner_native_outside(s,ptr,n,align)&&s->source(s->context,s->owner->engine,s->operation,ptr,n,writable)&&plan_guard(s);}
static C3_SCHED_RT bool planner_native_capture(c3_sched_plan_entry_native_t *s,uintptr_t ptr,void *out,unsigned n,unsigned align,bool writable)
{
 if(!planner_native_qualified(s,ptr,n,align,writable))return false;
 planner_native_copy(out,(void *)ptr,n);__asm__ volatile("fence iorw,iorw":::"memory");planner_native_copy(s->verify,(void *)ptr,n);
 return planner_native_equal(out,s->verify,n)&&planner_native_qualified(s,ptr,n,align,writable);
}
static C3_SCHED_RT bool plan_publish(void *p,uintptr_t planner_native_conflict)
{
 c3_sched_plan_entry_native_t *s=p;if(!plan_guard(s))return false;
 s->owner->aux->conflict=planner_native_conflict;return c3_sched_remove_native_publish(s->owner)&&plan_guard(s);
}
static C3_SCHED_RT bool plan_now(void *p,uint32_t *out)
{
 c3_sched_plan_entry_native_t *s=p;
 if(!plan_guard(s)||!s->owner->timer->now(s->owner->timer->context,&s->coarse,&s->fine)||!plan_guard(s))return false;
 *out=s->coarse;return s->coarse<=0x0fffffffu&&s->fine<625;
}
static C3_SCHED_RT bool plan_refresh(void *p,uintptr_t node,uint8_t out[28])
{c3_sched_plan_entry_native_t *s=p;return planner_native_capture(s,node,out,28,4,true);}
static C3_SCHED_RT bool plan_write(void *p,const c3_sched_plan_native_proposal_t *v,const uint8_t bytes[32])
{
 c3_sched_plan_entry_native_t *s=p;
 if(!plan_guard(s)||v!=&s->service.proposal||bytes!=s->service.written||v->origin[0]!=s->origins[0]||v->origin[1]!=s->origins[1])return false;
 bool planner_native_position=v->format==C3_PLAN_QUERY_POSITION;
 if(planner_native_position) {
  if(!planner_native_qualified(s,v->origin[0],2,2,true)||!planner_native_qualified(s,v->origin[1],2,2,true))return false;
  planner_native_copy(s->captured,(void *)(uintptr_t)v->origin[0],2);planner_native_copy(s->captured+2,(void *)(uintptr_t)v->origin[1],2);
 } else {
  if(!planner_native_qualified(s,v->origin[0],v->length,4,v->write_mask!=0))return false;
  planner_native_copy(s->captured,(void *)(uintptr_t)v->origin[0],v->length);
 }
 if(!planner_native_equal(s->captured,v->expected,v->length)||!plan_guard(s))return false;
 for(unsigned i=0;i<v->length;i++)if(v->write_mask&(UINT32_C(1)<<i)) {
  uintptr_t dest=planner_native_position?(uintptr_t)v->origin[i/2]+i%2:(uintptr_t)v->origin[0]+i;
  *(volatile uint8_t *)dest=bytes[i];
 }
 __asm__ volatile("fence iorw,iorw":::"memory");
 if(planner_native_position){planner_native_copy(s->captured,(void *)(uintptr_t)v->origin[0],2);planner_native_copy(s->captured+2,(void *)(uintptr_t)v->origin[1],2);}
 else planner_native_copy(s->captured,(void *)(uintptr_t)v->origin[0],v->length);
 return planner_native_equal(s->captured,bytes,v->length)&&plan_guard(s);
}
static C3_SCHED_RT bool plan_notify(void *p,uintptr_t cookie,uint32_t target,uint32_t tag)
{
 c3_sched_plan_entry_native_t *s=p;if(!plan_guard(s)||!planner_native_executable(target)||tag>UINT16_MAX||
    !planner_native_capture(s,cookie,s->captured,28,4,false))return false;
 uint32_t observed=(uint32_t)s->captured[24]|((uint32_t)s->captured[25]<<8)|((uint32_t)s->captured[26]<<16)|((uint32_t)s->captured[27]<<24);
 uint32_t rawtag=(uint32_t)s->captured[20]|((uint32_t)s->captured[21]<<8);
 if(observed!=target||rawtag!=tag||!s->notification(s->context,s->owner->engine,cookie,target,tag)||!plan_guard(s))return false;
 bool registered=false;
 for(unsigned i=0;i<s->owner->engine->plans.count;i++)if(s->owner->engine->plans.nodes[i].cookie==cookie)registered=true;
 planner_native_copy(s->notified,s->captured,28);
 register uintptr_t a0 __asm__("a0")=tag;register uintptr_t entry __asm__("s1")=target;
 __asm__ volatile("jalr ra,0(%1)":"+r"(a0):"r"(entry):"ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 if(!plan_guard(s))return false;
 if(registered&&(!planner_native_capture(s,cookie,s->captured,28,4,false)||!planner_native_equal(s->notified,s->captured,28)))return false;
 return true;
}
/* Exactly the recovered default body, ignoring every incoming argument. */
static __attribute__((naked)) C3_SCHED_RT uint32_t plan_default_hook(void)
{__asm__ volatile("li a0,0\nret");}
static C3_SCHED_RT bool planner_native_hook(c3_sched_plan_entry_native_t *s)
{
 extern uintptr_t *r_ip_funcs_p;
 uintptr_t table=(uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p;
 if(!planner_native_range((void *)table,0x868,4))return false;
 uint32_t actual=*(volatile const uint32_t *)(table+0x864);
 if((actual!=s->expected_hook&&actual!=(uint32_t)(uintptr_t)plan_default_hook)||!planner_native_executable(actual))return false;
 s->hook_witness=(c3_sched_plan_native_hook_t){.installed_target=actual,.body_target=actual};
 planner_native_copy(s->hook_witness.body,(void *)(uintptr_t)actual,4);
 return s->hook_witness.body[0]==0x01&&s->hook_witness.body[1]==0x45&&s->hook_witness.body[2]==0x82&&s->hook_witness.body[3]==0x80&&plan_guard(s);
}
static C3_SCHED_RT __attribute__((noreturn)) void planner_native_stop(c3_sched_plan_entry_native_t *s)
{
 if(s){s->uncertain=true;s->service.uncertain=true;s->owner->uncertain=true;s->owner->engine->fault=true;
  s->owner->engine->hs_owner.uncertain=true;s->owner->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT uint32_t planner_native_execute(c3_sched_plan_entry_operation_t op,uint32_t a0,uint32_t a1,uint32_t a2,uint32_t a3,uint32_t a4,uint32_t a5)
{
 c3_sched_plan_entry_native_t *s=active;if(!s||!planner_native_params(s))planner_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!plan_guard(s)||s->entry_busy||s->service.busy)planner_native_stop(s);
 s->entry_busy=true;s->operation=op;s->registers[0]=a0;s->registers[1]=a1;s->registers[2]=a2;s->registers[3]=a3;s->registers[4]=a4;s->registers[5]=a5;
 s->origins[0]=s->origins[1]=0;unsigned length=0;
 if(op==C3_PLAN_ENTRY_CHK){s->origins[0]=a0;length=14;}
 else if(op==C3_PLAN_ENTRY_INTERVAL){s->origins[0]=a0;length=24;}
 else if(op==C3_PLAN_ENTRY_REQUEST){s->origins[0]=a0;length=32;}
 else if(op==C3_PLAN_ENTRY_OFFSET){if(a0>1)planner_native_stop(s);s->origins[0]=a0?a3:a2;length=a0?14:32;}
 else if(op==C3_PLAN_ENTRY_SET||op==C3_PLAN_ENTRY_CONFLICT){s->origins[0]=a0;length=28;}
 else if(op==C3_PLAN_ENTRY_POSITION){s->origins[0]=a4;s->origins[1]=a5;length=4;}
 if(length) {
  if(op==C3_PLAN_ENTRY_POSITION) {
   if(!planner_native_capture(s,a4,s->captured,2,2,true)||!planner_native_capture(s,a5,s->captured+2,2,2,true))planner_native_stop(s);
  } else if(!planner_native_capture(s,s->origins[0],s->captured,length,4,op!=C3_PLAN_ENTRY_CHK&&op!=C3_PLAN_ENTRY_CONFLICT))planner_native_stop(s);
 }
 if((op==C3_PLAN_ENTRY_CHK||op==C3_PLAN_ENTRY_OFFSET||op==C3_PLAN_ENTRY_REQUEST)&&!planner_native_hook(s))planner_native_stop(s);
 if(c3_sched_plan_entry_run(&s->service,op,s->registers,s->origins,length?s->captured:NULL,length,
   (op==C3_PLAN_ENTRY_CHK||op==C3_PLAN_ENTRY_OFFSET||op==C3_PLAN_ENTRY_REQUEST)?&s->hook_witness:NULL)!=C3_PLAN_ENTRY_DONE)planner_native_stop(s);
 uint32_t result=s->service.status;s->entry_busy=false;
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return result;
}
static C3_SCHED_RT uint32_t planner_native_chk(uint32_t a){return planner_native_execute(C3_PLAN_ENTRY_CHK,a,0,0,0,0,0);}
static C3_SCHED_RT void planner_native_wrap(void){(void)planner_native_execute(C3_PLAN_ENTRY_WRAP,0,0,0,0,0,0);}
static C3_SCHED_RT void planner_native_interval(uint32_t a){(void)planner_native_execute(C3_PLAN_ENTRY_INTERVAL,a,0,0,0,0,0);}
static C3_SCHED_RT uint32_t planner_native_maximum(uint32_t a,uint32_t b,uint32_t c,uint32_t d){return planner_native_execute(C3_PLAN_ENTRY_OFFSET_MAX,a,b,c,d,0,0);}
static C3_SCHED_RT uint32_t planner_native_offset(uint32_t a,uint32_t b,uint32_t c,uint32_t d){return planner_native_execute(C3_PLAN_ENTRY_OFFSET,a,b,c,d,0,0);}
static C3_SCHED_RT uint32_t planner_native_position(uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t e,uint32_t f){return planner_native_execute(C3_PLAN_ENTRY_POSITION,a,b,c,d,e,f);}
static C3_SCHED_RT uint32_t planner_native_remove_entry(uint32_t a){return planner_native_execute(C3_PLAN_ENTRY_REMOVE,a,0,0,0,0,0);}
static C3_SCHED_RT uint32_t planner_native_request(uint32_t a){return planner_native_execute(C3_PLAN_ENTRY_REQUEST,a,0,0,0,0,0);}
static C3_SCHED_RT void planner_native_set(uint32_t a){(void)planner_native_execute(C3_PLAN_ENTRY_SET,a,0,0,0,0,0);}
static C3_SCHED_RT void planner_native_conflict(uint32_t a){(void)planner_native_execute(C3_PLAN_ENTRY_CONFLICT,a,0,0,0,0,0);}
static bool planner_native_output(c3_sched_plan_entry_native_targets_t *out)
{return planner_native_range(out,sizeof *out,4)&&!planner_native_overlap(out,sizeof *out,&active,sizeof active);}
static void planner_native_targets(c3_sched_plan_entry_native_targets_t *out)
{*out=(c3_sched_plan_entry_native_targets_t){(uint32_t)(uintptr_t)planner_native_chk,(uint32_t)(uintptr_t)planner_native_wrap,(uint32_t)(uintptr_t)planner_native_interval,
 (uint32_t)(uintptr_t)planner_native_maximum,(uint32_t)(uintptr_t)planner_native_offset,(uint32_t)(uintptr_t)planner_native_position,(uint32_t)(uintptr_t)planner_native_remove_entry,
 (uint32_t)(uintptr_t)planner_native_request,(uint32_t)(uintptr_t)planner_native_set,(uint32_t)(uintptr_t)plan_default_hook,(uint32_t)(uintptr_t)planner_native_conflict};}
bool c3_sched_plan_entry_native_targets(c3_sched_plan_entry_native_targets_t *out)
{if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!planner_native_output(out))return false;planner_native_targets(out);return true;}
bool c3_sched_plan_entry_native_bind(c3_sched_plan_entry_native_t *s,c3_sched_plan_entry_native_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!planner_native_params(s)||s->bound||s->retired||s->entry_busy||!planner_native_output(out)||!c3_sched_remove_native_bound(s->owner))return false;
 const c3_sched_remove_native_t *o=s->owner;
 const void *p[]={s,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer};
 size_t sizes[]={sizeof *s,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer};
 for(unsigned i=0;i<9;i++)if(planner_native_overlap(out,sizeof *out,p[i],sizes[i])||(i>1&&planner_native_overlap(s,sizeof *s,p[i],sizes[i])))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");bool ok=false;
 if(!active&&planner_native_params(s)&&!s->service.initialized) {
  c3_sched_plan_entry_driver_t d={s,plan_guard,plan_now,plan_publish,plan_write,plan_refresh,plan_notify};
  if(c3_sched_plan_entry_init(&s->service,&s->owner->engine->plans,&d,s->step_budget,s->set_profile)) {
   s->service.conflict=s->owner->aux->conflict;s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");planner_native_targets(out);ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return ok;
}
bool c3_sched_plan_entry_native_release(c3_sched_plan_entry_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !planner_native_params(s)||active!=s||!s->bound||s->retired||
    s->entry_busy||s->service.busy||s->service.uncertain||
    !c3_sched_init_entry_empty(s->owner->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_plan_entry_native_release(c3_sched_plan_entry_native_t *s){(void)s;return false;}
bool c3_sched_plan_entry_native_targets(c3_sched_plan_entry_native_targets_t *out){(void)out;return false;}
bool c3_sched_plan_entry_native_bind(c3_sched_plan_entry_native_t *s,c3_sched_plan_entry_native_targets_t *out){(void)s;(void)out;return false;}
#endif
