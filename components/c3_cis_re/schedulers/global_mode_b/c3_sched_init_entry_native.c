#include "c3_sched_init_entry.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
extern uint8_t sch_arb_env[],sch_plan_env[],sch_alarm_env[],sch_slice_env[],sch_slice_params[],g_time_msb,rwip_param[];
extern uint32_t g_conflict_elt;
static DRAM_ATTR c3_sched_init_entry_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;}
static C3_SCHED_RT void copy(void *to,const void *from,size_t n)
{uint8_t *x=to;const volatile uint8_t *y=from;for(size_t i=0;i<n;i++)x[i]=y[i];}
static C3_SCHED_RT void store(void *to,const void *from,size_t n)
{volatile uint8_t *x=to;const uint8_t *y=from;for(size_t i=0;i<n;i++)x[i]=y[i];}
static C3_SCHED_RT void zero(uint8_t *p,size_t n){for(size_t i=0;i<n;i++)p[i]=0;}
static C3_SCHED_RT void word(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static C3_SCHED_RT bool images(const c3_sched_aux_image_t *a,const c3_sched_aux_image_t *b)
{return equal(a->alarm,b->alarm,8)&&equal(a->plan,b->plan,8)&&equal(a->slice,b->slice,96)&&equal(a->params,b->params,8)&&a->msb==b->msb&&a->conflict==b->conflict;}
static C3_SCHED_RT bool params(const c3_sched_init_entry_native_t *s)
{
 if(!range(s,sizeof *s)||((uintptr_t)s&3u)||s->uncertain||!range(s->owner,sizeof *s->owner)||((uintptr_t)s->owner&3u)||
    !range(s->owner->engine,sizeof *s->owner->engine)||((uintptr_t)s->owner->engine&3u)||
    !range(s->owner->clock,sizeof *s->owner->clock)||((uintptr_t)s->owner->clock&3u)||
    !range(s->owner->arbiter,sizeof *s->owner->arbiter)||((uintptr_t)s->owner->arbiter&3u)||
    !range(s->owner->aux,sizeof *s->owner->aux)||((uintptr_t)s->owner->aux&3u)||
    !executable((uintptr_t)s->lifecycle)||
    !(s->parameter_prepared?(s->parameter.verified&&s->parameter_getter&&!(s->parameter_getter&1u)&&
      (executable(s->parameter_getter)||(s->parameter_getter>=SOC_IROM_LOW&&s->parameter_getter<SOC_IROM_HIGH))):executable(s->parameter_getter))||
    (s->insert_hook_enabled&&!executable(s->original_insert_hook))||
    !range(sch_arb_env,20)||!range(sch_plan_env,8)||!range(sch_alarm_env,8)||!range(sch_slice_env,96)||
    !range(sch_slice_params,8)||!range(&g_time_msb,1)||!range(&g_conflict_elt,4)||!range(rwip_param,4))return false;
 const void *p[]={s,s->owner,s->owner->engine,s->owner->clock,s->owner->arbiter,s->owner->aux,
 sch_arb_env,sch_plan_env,sch_alarm_env,sch_slice_env,sch_slice_params,&g_time_msb,&g_conflict_elt,rwip_param};
 size_t n[]={sizeof *s,sizeof *s->owner,sizeof *s->owner->engine,sizeof *s->owner->clock,sizeof *s->owner->arbiter,sizeof *s->owner->aux,20,8,8,96,8,1,4,4};
 for(unsigned i=0;i<14;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 return *(volatile const uint32_t *)rwip_param==s->parameter_getter;
}
static C3_SCHED_RT bool guard(c3_sched_init_entry_native_t *s)
{return params(s)&&s->bound&&active==s&&c3_sched_remove_native_ready(s->owner);}
static C3_SCHED_RT bool evidence(const c3_sched_timer_quiescence_t *q,uint32_t epoch)
{return q->epoch==epoch&&q->complete&&q->serialized&&q->producer_frozen&&q->timer_disabled&&q->sleep_mirror_disabled&&
 q->irq_quiescent&&q->callbacks_quiescent&&q->programmer_empty&&q->calendar_empty;}
static C3_SCHED_RT bool lifecycle(c3_sched_init_entry_native_t *s,c3_sched_init_operation_t op,uint8_t reason)
{
 s->hs=(c3_sched_timer_quiescence_t){0};s->hus=(c3_sched_timer_quiescence_t){0};
 return guard(s)&&c3_sched_init_entry_empty(s->owner->engine)&&
  s->lifecycle(s->context,s->owner->engine,op,reason,&s->hs,&s->hus)&&guard(s)&&
  c3_sched_init_entry_empty(s->owner->engine)&&evidence(&s->hs,s->owner->clock->hs_epoch)&&evidence(&s->hus,s->owner->clock->hus_epoch);
}
static C3_SCHED_RT void capture(c3_sched_aux_image_t *a,uint8_t arb[20])
{
 copy(arb,sch_arb_env,20);copy(a->alarm,sch_alarm_env,8);copy(a->plan,sch_plan_env,8);copy(a->slice,sch_slice_env,96);copy(a->params,sch_slice_params,8);
 a->msb=*(volatile const uint8_t *)&g_time_msb;a->conflict=*(volatile const uint32_t *)&g_conflict_elt;
}
static C3_SCHED_RT bool parameter(c3_sched_init_entry_native_t *s)
{
 if(s->parameter_prepared) {
  if(!guard(s)||!s->parameter.verified)return false;
  s->parameter_observed=s->parameter;return true;
 }
 s->parameter_observed=(c3_sched_init_parameter_t){.length=2};
 register uintptr_t a0 __asm__("a0")=23;
 register uintptr_t a1 __asm__("a1")=(uintptr_t)&s->parameter_observed.length;
 register uintptr_t a2 __asm__("a2")=(uintptr_t)&s->parameter_observed.value;
 register uintptr_t target __asm__("s1")=s->parameter_getter;
 __asm__ volatile("jalr ra,0(%3)":"+r"(a0),"+r"(a1),"+r"(a2):"r"(target):
  "ra","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 s->parameter_observed.status=(uint32_t)a0;
 if(!guard(s)||*(volatile const uint32_t *)rwip_param!=s->parameter_getter)return false;
 s->parameter_observed.verified=true;return true;
}
static C3_SCHED_RT __attribute__((noreturn)) void stop(c3_sched_init_entry_native_t *s)
{
 if(s){s->uncertain=true;s->owner->uncertain=true;s->owner->engine->fault=true;
  s->owner->engine->hs_owner.uncertain=true;s->owner->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT void init_native_run(c3_sched_init_operation_t op,uint32_t reason)
{
 c3_sched_init_entry_native_t *s=active;if(!s||!params(s))stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!guard(s)||s->busy)stop(s);
 if(((reason-1u)&255u)>1u){RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return;}
 s->busy=true;
 if(!lifecycle(s,op,(uint8_t)reason)||s->owner->arbiter->commits==UINT32_MAX||s->owner->aux->commits==UINT32_MAX)stop(s);
 capture(&s->before,s->arb_before);__asm__ volatile("fence iorw,iorw":::"memory");capture(&s->verify,s->arb_verify);
 if(!images(&s->before,&s->verify)||!equal(s->arb_before,s->arb_verify,20)||
    !images(&s->before,&s->owner->aux->expected)||!equal(s->arb_before,s->owner->arbiter->expected,20)||s->before.conflict!=s->owner->aux->conflict)stop(s);
 if(op==C3_INIT_ENTRY_SLICE&&!parameter(s))stop(s);
 if(!lifecycle(s,op,(uint8_t)reason))stop(s);
 capture(&s->verify,s->arb_verify);
 if(!images(&s->before,&s->verify)||!equal(s->arb_before,s->arb_verify,20))stop(s);
 if(!c3_sched_init_entry_apply(s->owner->engine,op,reason,op==C3_INIT_ENTRY_SLICE?&s->parameter_observed:NULL,&s->receipt)||!s->receipt.changed)stop(s);
 s->after=s->before;copy(s->arb_after,s->arb_before,20);
 if(op==C3_INIT_ENTRY_ARB)zero(s->arb_after,20);
 else if(op==C3_INIT_ENTRY_PLAN){zero(s->after.plan,8);s->after.msb=0;}
 else if(op==C3_INIT_ENTRY_ALARM)zero(s->after.alarm,8);
 else {zero(s->after.slice,96);word(s->after.slice+4,UINT32_MAX);s->after.slice[92]=(uint8_t)s->receipt.max_hus;s->after.slice[93]=(uint8_t)(s->receipt.max_hus>>8);
  word(s->after.params,UINT32_MAX);s->after.params[4]=(uint8_t)s->receipt.max_hus;s->after.params[5]=(uint8_t)(s->receipt.max_hus>>8);}
 if(!lifecycle(s,op,(uint8_t)reason))stop(s);
 capture(&s->verify,s->arb_verify);
 if(!images(&s->before,&s->verify)||!equal(s->arb_before,s->arb_verify,20))stop(s);
 if(op==C3_INIT_ENTRY_ARB)store(sch_arb_env,s->arb_after,20);
 else if(op==C3_INIT_ENTRY_PLAN){store(sch_plan_env,s->after.plan,8);*(volatile uint8_t *)&g_time_msb=s->after.msb;}
 else if(op==C3_INIT_ENTRY_ALARM)store(sch_alarm_env,s->after.alarm,8);
 else {store(sch_slice_env,s->after.slice,96);store(sch_slice_params,s->after.params,6);}
 __asm__ volatile("fence iorw,iorw":::"memory");capture(&s->verify,s->arb_verify);
 if(!images(&s->after,&s->verify)||!equal(s->arb_after,s->arb_verify,20)||!lifecycle(s,op,(uint8_t)reason))stop(s);
 capture(&s->verify,s->arb_verify);
 if(!images(&s->after,&s->verify)||!equal(s->arb_after,s->arb_verify,20))stop(s);
 if(op==C3_INIT_ENTRY_ARB){copy(s->owner->arbiter->expected,s->arb_after,20);s->owner->arbiter->commits++;}
 else {s->owner->aux->expected=s->after;s->owner->aux->commits++;}
 s->busy=false;__asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
}
static C3_SCHED_RT void arb_init_entry(uint32_t reason){init_native_run(C3_INIT_ENTRY_ARB,reason);}
static C3_SCHED_RT void plan_init_entry(uint32_t reason){init_native_run(C3_INIT_ENTRY_PLAN,reason);}
static C3_SCHED_RT void alarm_init_entry(uint32_t reason){init_native_run(C3_INIT_ENTRY_ALARM,reason);}
static C3_SCHED_RT void slice_init_entry(uint32_t reason){init_native_run(C3_INIT_ENTRY_SLICE,reason);}
static C3_SCHED_RT uint32_t insert_hook_entry(void)
{
 c3_sched_init_entry_native_t *s=active;if(!s||!params(s))stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!guard(s)||s->busy||!s->insert_hook_enabled)stop(s);
 copy(s->hook_body,(void *)(uintptr_t)s->original_insert_hook,4);
 if(!c3_sched_init_default_hook(s->original_insert_hook,s->original_insert_hook,s->hook_body)||!guard(s))stop(s);
 uint8_t verify[4];copy(verify,(void *)(uintptr_t)s->original_insert_hook,4);if(!equal(verify,s->hook_body,4))stop(s);
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return 0;
}
static bool output(c3_sched_init_entry_targets_t *p){return range(p,sizeof *p)&&!((uintptr_t)p&3u)&&!overlap(p,sizeof *p,&active,sizeof active);}
static void targets(c3_sched_init_entry_targets_t *out)
{*out=(c3_sched_init_entry_targets_t){(uint32_t)(uintptr_t)arb_init_entry,(uint32_t)(uintptr_t)plan_init_entry,(uint32_t)(uintptr_t)alarm_init_entry,(uint32_t)(uintptr_t)slice_init_entry,(uint32_t)(uintptr_t)insert_hook_entry};}
bool c3_sched_init_entry_native_targets(c3_sched_init_entry_targets_t *out)
{if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;targets(out);return true;}
bool c3_sched_init_entry_native_bind(c3_sched_init_entry_native_t *s,c3_sched_init_entry_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->retired||s->busy||!output(out)||!c3_sched_remove_native_bound(s->owner))return false;
 const void *p[]={s,s->owner,s->owner->engine,s->owner->clock,s->owner->arbiter,s->owner->aux,sch_arb_env,sch_plan_env,sch_alarm_env,sch_slice_env,sch_slice_params,&g_time_msb,&g_conflict_elt,rwip_param};
 size_t n[]={sizeof *s,sizeof *s->owner,sizeof *s->owner->engine,sizeof *s->owner->clock,sizeof *s->owner->arbiter,sizeof *s->owner->aux,20,8,8,96,8,1,4,4};
 for(unsigned i=0;i<14;i++)if(overlap(out,sizeof *out,p[i],n[i]))return false;
 if(s->insert_hook_enabled){copy(s->hook_body,(void *)(uintptr_t)s->original_insert_hook,4);
  if(!c3_sched_init_default_hook(s->original_insert_hook,s->original_insert_hook,s->hook_body))return false;}
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");bool ok=false;
 if(!active&&params(s)&&!s->bound){s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");targets(out);ok=true;}
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return ok;
}
bool c3_sched_init_entry_native_release(c3_sched_init_entry_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||active!=s||!s->bound||s->retired||
    s->busy||
    !c3_sched_init_entry_empty(s->owner->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_init_entry_native_release(c3_sched_init_entry_native_t *s){(void)s;return false;}
bool c3_sched_init_entry_native_targets(c3_sched_init_entry_targets_t *out){(void)out;return false;}
bool c3_sched_init_entry_native_bind(c3_sched_init_entry_native_t *s,c3_sched_init_entry_targets_t *out){(void)s;(void)out;return false;}
#endif
