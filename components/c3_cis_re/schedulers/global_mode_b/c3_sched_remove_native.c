#include "c3_sched_remove_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_REMOVE_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_remove_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool params_links(const c3_sched_remove_native_t *s)
{
 if(!range(s,sizeof *s)||s->uncertain||(s->allow_task_excluded&&!C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY)||
    !range(s->engine,sizeof *s->engine)||!range(s->clock,sizeof *s->clock)||!range(s->arbiter,sizeof *s->arbiter)||
    !range(s->arbiter_driver,sizeof *s->arbiter_driver)||!range(s->aux,sizeof *s->aux)||
    !range(s->aux_driver,sizeof *s->aux_driver)||!range(s->timer,sizeof *s->timer)||
    !executable((uintptr_t)s->verify_context)||!executable((uintptr_t)s->arbiter_driver->read)||
    !executable((uintptr_t)s->arbiter_driver->write)||!executable((uintptr_t)s->aux_driver->read)||
    !executable((uintptr_t)s->aux_driver->write)||!executable((uintptr_t)s->timer->now)||
    !executable((uintptr_t)s->timer->set)||!executable((uintptr_t)s->timer->read))return false;
 return s->clock->hs_owner==&s->engine->hs_owner&&s->clock->hus_owner==&s->engine->hus_owner&&
  s->arbiter->initialized&&!s->arbiter->uncertain&&s->aux->initialized&&!s->aux->uncertain&&
  s->arbiter->generation==s->engine->bridge.events.generation&&s->aux->generation==s->engine->bridge.events.generation;
}
static C3_SCHED_RT bool params(const c3_sched_remove_native_t *s)
{
 if(!params_links(s))return false;
 const void *p[]={s,s->engine,s->clock,s->arbiter,s->arbiter_driver,s->aux,s->aux_driver,s->timer};
 size_t n[]={sizeof *s,sizeof *s->engine,sizeof *s->clock,sizeof *s->arbiter,sizeof *s->arbiter_driver,sizeof *s->aux,sizeof *s->aux_driver,sizeof *s->timer};
 for(unsigned i=0;i<8;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 return true;
}
static bool remove_native_publish(void *);
static bool remove_native_rearm(void *);
static C3_SCHED_RT bool execution_ready(const c3_sched_remove_native_t *s)
{return s->allow_task_excluded?c3_sched_rt_clock_excluded_ready(s->clock):c3_sched_rt_clock_irq_ready(s->clock);}
static C3_SCHED_RT bool remove_native_ready_fast(const c3_sched_remove_native_t *s)
{return s&&!s->uncertain&&s->bound&&active==s&&s->engine&&!s->engine->fault&&execution_ready(s);}
static C3_SCHED_RT bool remove_native_guard(void *p)
{
 c3_sched_remove_native_t *s=p;
 if(!s||s->uncertain||!s->bound||active!=s||!s->engine||s->engine->fault||
    !execution_ready(s)||!s->service.initialized||s->service.engine!=s->engine)return false;
 c3_sched_engine_t *e=s->engine;uint32_t g=e->bridge.events.generation;
 return s->verify_context(s->context,e)&&s->engine==e&&
  e->bridge.events.generation==g&&!e->fault;
}
static C3_SCHED_RT bool remove_native_publish(void *p)
{
 c3_sched_remove_native_t *s=p;
 return remove_native_ready_fast(s)&&c3_sched_publication_sync(s->arbiter,s->engine,s->arbiter_driver)&&
  remove_native_ready_fast(s);
}
static C3_SCHED_RT bool remove_native_rearm(void *p)
{
 c3_sched_remove_native_t *s=p;if(!remove_native_ready_fast(s))return false;
 return c3_sched_timer_service_apply(&s->engine->bridge,&s->engine->hus_owner,s->clock->hus_epoch,s->prog_delay,
  &s->engine->hus_command,s->timer,&s->confirmed)==C3_TIMER_COMMAND_CONFIRMED&&remove_native_ready_fast(s);
}
static C3_SCHED_RT __attribute__((noreturn)) void remove_native_stop(c3_sched_remove_native_t *s)
{
 if(s){s->uncertain=true;s->service.uncertain=true;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT uint32_t remove_native_entry(uint32_t cookie,uint32_t mode)
{
 c3_sched_remove_native_t *s=active;if(!s||s->uncertain||!s->bound||active!=s)remove_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 uint32_t raw;
 if(c3_sched_remove_service_run(&s->service,cookie,mode,&raw)!=C3_REMOVE_SERVICE_DONE)remove_native_stop(s);
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return raw;
}
static C3_SCHED_RT void arb_timer_native_entry(void)
{
 c3_sched_remove_native_t *s=active;if(!s||!params_links(s))remove_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(s->timer_entry_busy||!remove_native_guard(s))remove_native_stop(s);
 s->timer_entry_busy=true;
 if(!remove_native_publish(s)||!remove_native_rearm(s))remove_native_stop(s);
 s->timer_entry_busy=false;__asm__ volatile("":::"memory");
 RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
}
static bool output(uint32_t *p)
{return range(p,4)&&!overlap(p,4,&active,sizeof active);}
/* Component producers enter through the same installed route as the LLD. */
C3_SCHED_RT uint32_t c3_sched_remove_native_dispatch(uint32_t node, uint32_t mode)
{
 extern uintptr_t *r_ip_funcs_p;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 const volatile uintptr_t *table=*(uintptr_t *volatile *)&r_ip_funcs_p;
 uint32_t rc=UINT32_MAX;
 if(active&&table&&
    table[0x6b8u/sizeof(uintptr_t)]==(uintptr_t)remove_native_entry)
  rc=remove_native_entry(node,mode);
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 return rc;
}

bool c3_sched_remove_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 *out=(uint32_t)(uintptr_t)remove_native_entry;return true;
}
bool c3_sched_arb_timer_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 *out=(uint32_t)(uintptr_t)arb_timer_native_entry;return true;
}
bool c3_sched_remove_native_bind(c3_sched_remove_native_t *s,uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->retired||s->timer_entry_busy||!output(out))return false;
 const void *p[]={s,s->engine,s->clock,s->arbiter,s->arbiter_driver,s->aux,s->aux_driver,s->timer};
 size_t n[]={sizeof *s,sizeof *s->engine,sizeof *s->clock,sizeof *s->arbiter,sizeof *s->arbiter_driver,sizeof *s->aux,sizeof *s->aux_driver,sizeof *s->timer};
 for(unsigned i=0;i<8;i++)if(overlap(out,4,p[i],n[i]))return false;
 c3_sched_clock_binding_t clock;if(!c3_sched_rt_clock_native_bind(s->clock,&clock))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");bool ok=false;
 if(!active&&params(s)&&!s->service.initialized) {
  c3_sched_remove_driver_t d={s,remove_native_guard,remove_native_publish,remove_native_rearm};
  if(c3_sched_remove_service_init(&s->service,s->engine,&d)) {
   s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");*out=(uint32_t)(uintptr_t)remove_native_entry;ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");return ok;
}
bool c3_sched_remove_native_bound(const c3_sched_remove_native_t *s)
{return !xPortInIsrContext()&&xTaskGetCurrentTaskHandle()&&params(s)&&s->bound&&active==s&&s->service.initialized&&s->service.engine==s->engine;}
C3_SCHED_RT bool c3_sched_remove_native_ready(c3_sched_remove_native_t *s){return remove_native_guard(s);}
C3_SCHED_RT bool c3_sched_remove_native_publish(c3_sched_remove_native_t *s){return remove_native_publish(s);}
C3_SCHED_RT bool c3_sched_remove_native_rearm(c3_sched_remove_native_t *s){return remove_native_rearm(s);}
bool c3_sched_remove_native_release(c3_sched_remove_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||active!=s||!s->bound||s->retired||
    s->timer_entry_busy||s->service.busy||s->service.uncertain||
    !c3_sched_init_entry_empty(s->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_remove_native_release(c3_sched_remove_native_t *s){(void)s;return false;}
bool c3_sched_arb_timer_native_target(uint32_t *out){(void)out;return false;}
C3_SCHED_RT bool c3_sched_remove_native_ready(c3_sched_remove_native_t *s){(void)s;return false;}
C3_SCHED_RT bool c3_sched_remove_native_publish(c3_sched_remove_native_t *s){(void)s;return false;}
C3_SCHED_RT bool c3_sched_remove_native_rearm(c3_sched_remove_native_t *s){(void)s;return false;}
bool c3_sched_remove_native_bound(const c3_sched_remove_native_t *s){(void)s;return false;}
bool c3_sched_remove_native_target(uint32_t *out){(void)out;return false;}
bool c3_sched_remove_native_bind(c3_sched_remove_native_t *s,uint32_t *out){(void)s;(void)out;return false;}
#endif
