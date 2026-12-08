#include "c3_sched_insert_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_INSERT_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_insert_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool equal(const uint8_t *a,const uint8_t *b)
{
 if(!(((uintptr_t)a|(uintptr_t)b)&3u)) {
  const uint32_t *wa=(const uint32_t *)a,*wb=(const uint32_t *)b;
  for(unsigned i=0;i<9u;i++)if(wa[i]!=wb[i])return false;
  return true;
 }
 for(unsigned i=0;i<36;i++)if(a[i]!=b[i])return false;
 return true;
}
static C3_SCHED_RT void copy(uint8_t *out,const void *from)
{
 if(!(((uintptr_t)out|(uintptr_t)from)&3u)) {
  uint32_t *dst=(uint32_t *)out;const volatile uint32_t *src=(const volatile uint32_t *)from;
  for(unsigned i=0;i<9u;i++)dst[i]=src[i];
  return;
 }
 const volatile uint8_t *p=from;for(unsigned i=0;i<36;i++)out[i]=p[i];
}
static C3_SCHED_RT bool params(const c3_sched_insert_native_t *s)
{
 return range(s,sizeof *s)&&!s->uncertain&&range(s->owner,sizeof *s->owner)&&
  !overlap(s,sizeof *s,s->owner,sizeof *s->owner)&&range(s->owner->engine,sizeof *s->owner->engine)&&
  !overlap(s,sizeof *s,s->owner->engine,sizeof *s->owner->engine)&&executable((uintptr_t)s->source)&&
  s->original_insert==0x40001500u&&*(volatile const uint32_t *)(uintptr_t)0x40001500u==0x7422e06fu;
}
static bool insert_native_publish(void *);
static bool insert_native_now(void *,uint32_t *,uint32_t *);
static bool insert_native_write(void *,uintptr_t,const uint8_t [36],const uint8_t [36]);
static bool insert_native_rearm(void *);
static bool insert_native_sw(void *);
static C3_SCHED_RT bool insert_native_fast_ok(const c3_sched_insert_native_t *s)
{
 return s&&!s->uncertain&&s->bound&&active==s&&s->owner&&!s->owner->uncertain&&
  s->owner->engine&&!s->owner->engine->fault&&s->service.initialized&&s->service.engine==s->owner->engine;
}
static C3_SCHED_RT bool insert_native_guard(void *p)
{
 c3_sched_insert_native_t *s=p;
 return insert_native_fast_ok(s)&&
  s->service.driver.context==s&&s->service.driver.guard==insert_native_guard&&s->service.driver.now==insert_native_now&&
  s->service.driver.publish==insert_native_publish&&s->service.driver.write_candidate==insert_native_write&&
  s->service.driver.rearm==insert_native_rearm&&s->service.driver.request_sw==insert_native_sw&&
  c3_sched_remove_native_ready(s->owner);
}
static C3_SCHED_RT bool insert_native_publish(void *p)
{c3_sched_insert_native_t *s=p;return insert_native_fast_ok(s)&&c3_sched_remove_native_publish(s->owner)&&insert_native_fast_ok(s);}
static C3_SCHED_RT bool insert_native_now(void *p,uint32_t *c,uint32_t *f)
{c3_sched_insert_native_t *s=p;return insert_native_fast_ok(s)&&s->owner->timer->now(s->owner->timer->context,c,f)&&insert_native_fast_ok(s);}
static C3_SCHED_RT bool outside(const c3_sched_insert_native_t *s,uintptr_t node)
{
 const c3_sched_remove_native_t *o=s->owner;
 if(!range((void *)node,36))return false;
 const void *p[]={s,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer,(void *)o->clock->modules,(void *)o->clock->osi,&active};
 size_t n[]={sizeof *s,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer,0x2e0,28,sizeof active};
 for(unsigned i=0;i<12;i++)if(overlap((void *)node,36,p[i],n[i]))return false;
 return true;
}
static C3_SCHED_RT bool insert_native_write(void *p,uintptr_t node,const uint8_t before[36],const uint8_t after[36])
{
 c3_sched_insert_native_t *s=p;
 if(!insert_native_fast_ok(s)||node!=s->node||!outside(s,node)||before!=s->service.prefix||after!=s->service.translated.staged_prefix)return false;
 for(unsigned i=0;i<36;i++)if((i<4||i>=8)&&before[i]!=after[i])return false;
 copy(s->verify,(void *)node);if(!equal(s->verify,before))return false;
 volatile uint8_t *out=(void *)node;for(unsigned i=4;i<8;i++)out[i]=after[i];
 __asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,(void *)node);
 return equal(s->verify,after)&&insert_native_fast_ok(s);
}
static C3_SCHED_RT bool insert_native_rearm(void *p)
{c3_sched_insert_native_t *s=p;return insert_native_fast_ok(s)&&c3_sched_remove_native_rearm(s->owner)&&insert_native_fast_ok(s);}
static C3_SCHED_RT bool insert_native_sw(void *p)
{
 c3_sched_insert_native_t *s=p;if(!insert_native_fast_ok(s))return false;
 uintptr_t table=s->owner->clock->modules,target;
 __asm__ volatile("la %0,r_rwip_sw_int_req":"=r"(target));
 if(!executable(target)||*(volatile const uint32_t *)(table+0x2c0)!=target)return false;
 /* Original ROM4002f4b0..4ea consumes no input. It retains native interrupt
  * request and wake/control side effects. No guessed register write here. */
 __asm__ volatile("call r_rwip_sw_int_req":::"ra","a0","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return insert_native_fast_ok(s)&&table==s->owner->clock->modules&&*(volatile const uint32_t *)(table+0x2c0)==target;
}
static C3_SCHED_RT __attribute__((noreturn)) void insert_native_stop(c3_sched_insert_native_t *s)
{
 if(s){s->uncertain=true;s->service.uncertain=true;s->owner->uncertain=true;s->owner->engine->fault=true;
  s->owner->engine->hs_owner.uncertain=true;s->owner->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT uint32_t insert_native_entry(uint32_t node)
{
 c3_sched_insert_native_t *s=active;if(!s||!params(s))insert_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");uint32_t raw;
 if(!insert_native_guard(s)||s->entry_busy||s->service.busy||!outside(s,node))insert_native_stop(s);
 s->entry_busy=true;s->node=node;copy(s->snapshot,(void *)(uintptr_t)node);__asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,(void *)(uintptr_t)node);
 s->family=(c3_sched_family_t)0;s->hook=(c3_sched_arb_hook_t){0};
 if(!equal(s->snapshot,s->verify)||!s->source(s->context,s->owner->engine,node,s->snapshot,&s->family,&s->hook)||
    !insert_native_fast_ok(s)||s->hook.profile!=C3_ARB_PROFILE_ROM_REV3||!s->hook.verified)insert_native_stop(s);
 copy(s->verify,(void *)(uintptr_t)node);
 if(!equal(s->snapshot,s->verify)||c3_sched_insert_service_run(&s->service,s->family,node,s->snapshot,36,&s->hook,&raw)!=C3_INSERT_SERVICE_DONE)insert_native_stop(s);
 s->entry_busy=false;__asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return raw;
}
static C3_SCHED_RT bool conflict_capture(c3_sched_insert_native_t *s,uint32_t node,uint8_t out[36])
{
 if(!outside(s,node))return false;
 copy(out,(void *)(uintptr_t)node);__asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,(void *)(uintptr_t)node);
 s->family=(c3_sched_family_t)0;s->hook=(c3_sched_arb_hook_t){0};
 if(!equal(out,s->verify)||!s->source(s->context,s->owner->engine,node,out,&s->family,&s->hook)||
    !insert_native_guard(s)||s->family<C3_SCHED_ADV||s->family>C3_SCHED_PRIVACY||s->hook.profile!=C3_ARB_PROFILE_ROM_REV3||!s->hook.verified)return false;
 copy(s->verify,(void *)(uintptr_t)node);return equal(out,s->verify);
}
static C3_SCHED_RT void retry_native_entry(uint32_t node)
{
 c3_sched_insert_native_t *s=active;if(!s||!params(s))insert_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!insert_native_guard(s)||s->entry_busy||s->service.busy)insert_native_stop(s);
 s->entry_busy=true;
 if(!insert_native_publish(s)||!conflict_capture(s,node,s->snapshot))insert_native_stop(s);
 c3_sched_engine_t *e=s->owner->engine;c3_sched_key_t selected={0};unsigned found=0;
 for(unsigned i=0;i<e->bridge.calendar.count;i++)for(unsigned j=0;j<C3_ISO_SCHED_CAPACITY;j++) {
  const c3_sched_engine_record_t *r=&e->records[j];
  if(r->used&&r->admission.key.id==e->bridge.calendar.pending[i].id&&r->admission.producer_cookie==node) {
   selected=r->admission.key;found++;
   if(r->admission.family!=s->family||!c3_sched_native_event_decode(s->snapshot,36,&s->service.decoded)||
      s->service.decoded.timing.start_hus!=r->current.start_hus||s->service.decoded.timing.duration_hus!=r->current.duration_hus||
      s->service.decoded.timing.priority!=r->current.priority||s->service.decoded.options_raw!=r->retry_options)insert_native_stop(s);
  }
 }
 if(found!=1||c3_sched_engine_retry(e,selected,C3_SCHED_RETRY_PASS_ROM_REV3,&s->service.retry)!=C3_SCHED_RETRY_OK||
    !insert_native_publish(s)||(s->service.retry.software_interrupt_needed&&!insert_native_sw(s)))insert_native_stop(s);
 s->entry_busy=false;__asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
}
static C3_SCHED_RT uint32_t conflict_native_entry(uint32_t a,uint32_t b)
{
 c3_sched_insert_native_t *s=active;if(!s||!params(s))insert_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");uint32_t result;
 if(!insert_native_guard(s)||s->entry_busy||s->service.busy)insert_native_stop(s);
 s->entry_busy=true;
 if(!conflict_capture(s,a,s->snapshot)||!conflict_capture(s,b,s->second)||
    !c3_sched_arb_native_conflict(s->snapshot,36,s->second,36,&result)||!insert_native_guard(s))insert_native_stop(s);
 copy(s->verify,(void *)(uintptr_t)a);if(!equal(s->snapshot,s->verify))insert_native_stop(s);
 copy(s->verify,(void *)(uintptr_t)b);if(!equal(s->second,s->verify))insert_native_stop(s);
 s->entry_busy=false;__asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return result;
}
static bool output(uint32_t *out){return range(out,4)&&!overlap(out,4,&active,sizeof active);}
/* Component producers enter through the same installed route as the LLD. */
C3_SCHED_RT uint32_t c3_sched_insert_native_dispatch(uint32_t node)
{
 extern uintptr_t *r_ip_funcs_p;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 const volatile uintptr_t *table=*(uintptr_t *volatile *)&r_ip_funcs_p;
 uint32_t rc=UINT32_MAX;
 if(active&&table&&
    table[0x6b0u/sizeof(uintptr_t)]==(uintptr_t)insert_native_entry)
  rc=insert_native_entry(node);
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 return rc;
}

bool c3_sched_insert_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 *out=(uint32_t)(uintptr_t)insert_native_entry;return true;
}
bool c3_sched_conflict_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 *out=(uint32_t)(uintptr_t)conflict_native_entry;return true;
}
bool c3_sched_retry_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 *out=(uint32_t)(uintptr_t)retry_native_entry;return true;
}
bool c3_sched_insert_native_bind(c3_sched_insert_native_t *s,uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->retired||s->entry_busy||!output(out)||!c3_sched_remove_native_bound(s->owner))return false;
 const c3_sched_remove_native_t *o=s->owner;
 const void *p[]={s,o,o->engine,o->clock,o->arbiter,o->arbiter_driver,o->aux,o->aux_driver,o->timer};
 size_t n[]={sizeof *s,sizeof *o,sizeof *o->engine,sizeof *o->clock,sizeof *o->arbiter,sizeof *o->arbiter_driver,sizeof *o->aux,sizeof *o->aux_driver,sizeof *o->timer};
 for(unsigned i=0;i<9;i++)if(overlap(out,4,p[i],n[i])||(i>1&&overlap(s,sizeof *s,p[i],n[i])))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");bool ok=false;
 if(!active&&params(s)&&!s->service.initialized) {
  c3_sched_insert_driver_t d={s,insert_native_guard,insert_native_now,insert_native_publish,insert_native_write,insert_native_rearm,insert_native_sw};
  if(c3_sched_insert_service_init(&s->service,s->owner->engine,&d,s->owner->prog_delay)) {
   s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");*out=(uint32_t)(uintptr_t)insert_native_entry;ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return ok;
}
bool c3_sched_insert_native_release(c3_sched_insert_native_t *s)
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
bool c3_sched_insert_native_release(c3_sched_insert_native_t *s){(void)s;return false;}
bool c3_sched_retry_native_target(uint32_t *out){(void)out;return false;}
bool c3_sched_conflict_native_target(uint32_t *out){(void)out;return false;}
bool c3_sched_insert_native_target(uint32_t *out){(void)out;return false;}
bool c3_sched_insert_native_bind(c3_sched_insert_native_t *s,uint32_t *out){(void)s;(void)out;return false;}
#endif
