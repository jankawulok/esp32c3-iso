#include "c3_sched_alarm_entry_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_alarm_entry_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT void copy(uint8_t out[12],const void *p)
{const volatile uint8_t *in=p;for(unsigned i=0;i<12;i++)out[i]=in[i];}
static C3_SCHED_RT bool equal(const uint8_t a[12],const uint8_t b[12])
{for(unsigned i=0;i<12;i++)if(a[i]!=b[i])return false;return true;}
static C3_SCHED_RT bool params(const c3_sched_alarm_entry_native_t *s)
{
 return range(s,sizeof *s)&&!s->uncertain&&range(s->owner,sizeof *s->owner)&&range(s->hs,sizeof *s->hs)&&
  !overlap(s,sizeof *s,s->owner,sizeof *s->owner)&&!overlap(s,sizeof *s,s->hs,sizeof *s->hs)&&
  !overlap(s->owner,sizeof *s->owner,s->hs,sizeof *s->hs)&&range(s->owner->engine,sizeof *s->owner->engine)&&
  !overlap(s,sizeof *s,s->owner->engine,sizeof *s->owner->engine)&&executable((uintptr_t)s->source)&&
  executable((uintptr_t)s->hs->now)&&executable((uintptr_t)s->hs->set)&&executable((uintptr_t)s->hs->read);
}
static bool alarm_native_publish(void *);
static C3_SCHED_RT bool alarm_native_guard(void *p)
{
 c3_sched_alarm_entry_native_t *s=p;
 return params(s)&&s->bound&&active==s&&s->service.initialized&&s->service.engine==s->owner->engine&&s->service.hs==s->hs&&
  s->service.driver.context==s&&s->service.driver.guard==alarm_native_guard&&s->service.driver.publish==alarm_native_publish&&
  c3_sched_remove_native_ready(s->owner);
}
static C3_SCHED_RT bool alarm_native_publish(void *p)
{c3_sched_alarm_entry_native_t *s=p;return alarm_native_guard(s)&&c3_sched_remove_native_publish(s->owner)&&alarm_native_guard(s);}
static C3_SCHED_RT bool outside(const c3_sched_alarm_entry_native_t *s,uintptr_t node)
{
 const c3_sched_remove_native_t *o=s->owner;if(!range((void *)node,12))return false;
 const void *p[]={s,s->hs,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer,
  (void *)o->clock->modules,(void *)o->clock->osi,&active};
 size_t n[]={sizeof *s,sizeof *s->hs,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,
  sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer,0x2e0,28,sizeof active};
 for(unsigned i=0;i<13;i++)if(overlap((void *)node,12,p[i],n[i]))return false;
 return true;
}
static C3_SCHED_RT __attribute__((noreturn)) void alarm_native_stop(c3_sched_alarm_entry_native_t *s)
{
 if(s){s->uncertain=true;s->service.uncertain=true;s->owner->uncertain=true;s->owner->engine->fault=true;
  s->owner->engine->hs_owner.uncertain=true;s->owner->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT uint32_t alarm_native_run(c3_sched_alarm_entry_operation_t op,uint32_t cookie)
{
 c3_sched_alarm_entry_native_t *s=active;if(!s||!params(s))alarm_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!alarm_native_guard(s)||s->entry_busy||s->service.busy)alarm_native_stop(s);
 s->entry_busy=true;const uint8_t *prefix=NULL;size_t length=0;
 if(op==C3_ALARM_ENTRY_SET) {
  if(!outside(s,cookie))alarm_native_stop(s);
  copy(s->snapshot,(void *)(uintptr_t)cookie);__asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,(void *)(uintptr_t)cookie);
  if(!equal(s->snapshot,s->verify)||!s->source(s->context,s->owner->engine,cookie,s->snapshot)||!alarm_native_guard(s))alarm_native_stop(s);
  copy(s->verify,(void *)(uintptr_t)cookie);if(!equal(s->snapshot,s->verify))alarm_native_stop(s);
  prefix=s->snapshot;length=12;
 }
 if(c3_sched_alarm_entry_run(&s->service,op,cookie,prefix,length,&s->receipt)!=C3_ALARM_ENTRY_DONE)alarm_native_stop(s);
 uint32_t raw=s->receipt.raw_status;s->entry_busy=false;
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return raw;
}
static C3_SCHED_RT uint32_t alarm_native_clear(uint32_t cookie){return alarm_native_run(C3_ALARM_ENTRY_CLEAR,cookie);}
static C3_SCHED_RT void alarm_native_program(void){(void)alarm_native_run(C3_ALARM_ENTRY_PROGRAM,0);}
static C3_SCHED_RT void alarm_native_set(uint32_t cookie){(void)alarm_native_run(C3_ALARM_ENTRY_SET,cookie);}
static bool output(c3_sched_alarm_entry_targets_t *out)
{return range(out,sizeof *out)&&!overlap(out,sizeof *out,&active,sizeof active);}
static void targets(c3_sched_alarm_entry_targets_t *out)
{*out=(c3_sched_alarm_entry_targets_t){(uint32_t)(uintptr_t)alarm_native_clear,(uint32_t)(uintptr_t)alarm_native_program,(uint32_t)(uintptr_t)alarm_native_set};}
bool c3_sched_alarm_entry_native_targets(c3_sched_alarm_entry_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 targets(out);return true;
}
bool c3_sched_alarm_entry_native_bind(c3_sched_alarm_entry_native_t *s,c3_sched_alarm_entry_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->retired||s->entry_busy||!output(out)||
    !c3_sched_remove_native_bound(s->owner))return false;
 const c3_sched_remove_native_t *o=s->owner;
 const void *p[]={s,s->hs,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer};
 size_t n[]={sizeof *s,sizeof *s->hs,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,
  sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer};
 for(unsigned i=0;i<10;i++)if(overlap(out,sizeof *out,p[i],n[i])||(i>2&&overlap(s,sizeof *s,p[i],n[i])))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");bool ok=false;
 if(!active&&params(s)&&!s->service.initialized) {
  c3_sched_alarm_entry_driver_t d={s,alarm_native_guard,alarm_native_publish};
  if(c3_sched_alarm_entry_init(&s->service,s->owner->engine,s->hs,&d)) {
   s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");targets(out);ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return ok;
}
bool c3_sched_alarm_entry_native_release(c3_sched_alarm_entry_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||active!=s||!s->bound||s->retired||
    s->entry_busy||s->service.busy||s->service.uncertain||
    !c3_sched_init_entry_empty(s->owner->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_alarm_entry_native_release(c3_sched_alarm_entry_native_t *s){(void)s;return false;}
bool c3_sched_alarm_entry_native_targets(c3_sched_alarm_entry_targets_t *out){(void)out;return false;}
bool c3_sched_alarm_entry_native_bind(c3_sched_alarm_entry_native_t *s,c3_sched_alarm_entry_targets_t *out){(void)s;(void)out;return false;}
#endif
