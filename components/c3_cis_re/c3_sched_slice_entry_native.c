#include "c3_sched_slice_entry_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_SLICE_ENTRY_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_slice_entry_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool params(const c3_sched_slice_entry_native_t *s)
{
 if(!range(s,sizeof *s)||s->uncertain||(s->allow_task_excluded&&!C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY)||!range(s->engine,sizeof *s->engine)||!range(s->clock,sizeof *s->clock)||
    !range(s->aux,sizeof *s->aux)||!range(s->aux_driver,sizeof *s->aux_driver)||!range(s->arbiter,sizeof *s->arbiter)||
    !range(s->arbiter_driver,sizeof *s->arbiter_driver)||!executable((uintptr_t)s->verify_context)||
    !executable((uintptr_t)s->aux_driver->read)||!executable((uintptr_t)s->aux_driver->write)||
    !executable((uintptr_t)s->arbiter_driver->read)||!executable((uintptr_t)s->arbiter_driver->write))return false;
 const void *p[]={s,s->engine,s->clock,s->aux,s->aux_driver,s->arbiter,s->arbiter_driver};
 size_t n[]={sizeof *s,sizeof *s->engine,sizeof *s->clock,sizeof *s->aux,sizeof *s->aux_driver,sizeof *s->arbiter,sizeof *s->arbiter_driver};
 for(unsigned i=0;i<7;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 return s->clock->hs_owner==&s->engine->hs_owner&&s->clock->hus_owner==&s->engine->hus_owner&&
  s->aux->initialized&&!s->aux->uncertain&&s->arbiter->initialized&&!s->arbiter->uncertain&&
  s->aux->generation==s->engine->bridge.events.generation&&s->arbiter->generation==s->engine->bridge.events.generation;
}
static C3_SCHED_RT bool execution_ready(const c3_sched_slice_entry_native_t *s)
{return s->allow_task_excluded?c3_sched_rt_clock_excluded_ready(s->clock):c3_sched_rt_clock_irq_ready(s->clock);}
static bool slice_native_publish(void *context);
static bool slice_native_restart(void *context);
static C3_SCHED_RT bool slice_native_guard(void *context)
{
 c3_sched_slice_entry_native_t *s=context;
 if(!params(s)||!s->bound||active!=s||!s->service.initialized||s->service.slice!=&s->engine->slices||
    s->service.driver.context!=s||s->service.driver.guard!=slice_native_guard||s->service.driver.publish!=slice_native_publish||s->service.driver.restart!=slice_native_restart||
    !execution_ready(s)||!c3_sched_engine_valid(s->engine)||s->engine->fault)return false;
 c3_sched_engine_t *e=s->engine;uint32_t g=e->bridge.events.generation;bool allow_task=s->allow_task_excluded;
 return s->verify_context(s->context,e)&&params(s)&&s->engine==e&&s->allow_task_excluded==allow_task&&e->bridge.events.generation==g&&
  execution_ready(s)&&c3_sched_engine_valid(e)&&!e->fault;
}
static C3_SCHED_RT bool slice_native_publish(void *context)
{
 c3_sched_slice_entry_native_t *s=context;
 return slice_native_guard(s)&&c3_sched_publication_sync(s->arbiter,s->engine,s->arbiter_driver)&&
  c3_sched_aux_sync(s->aux,s->engine,s->aux_driver)&&slice_native_guard(s);
}
static C3_SCHED_RT bool slice_native_restart(void *context)
{
 c3_sched_slice_entry_native_t *s=context;
 if(!slice_native_guard(s)||!range((void *)s->clock->modules,0x2e0))return false;
 extern uintptr_t *r_ip_funcs_p;
 uintptr_t table=(uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p,expected;
 __asm__ volatile("la %0,r_lld_scan_restart":"=r"(expected));
 if(!range((void *)table,0x430)||!executable(expected)||*(volatile const uint32_t *)(table+0x42c)!=expected)return false;
 /* Pinned original-ROM and archive normal body consumes no incoming argument;
  * a0 returns12 for absent scan environment,0 after the two-slot walk. It calls
  * arbiter remove/insert. verify_context must qualify those replacement routes. */
 register uint32_t a0 __asm__("a0");
 __asm__ volatile("call r_lld_scan_restart":"=r"(a0)::"ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 uint32_t status=a0;
 return (status==0||status==12)&&slice_native_guard(s)&&table==(uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p&&
  *(volatile const uint32_t *)(table+0x42c)==expected;
}
static C3_SCHED_RT __attribute__((noreturn)) void slice_native_stop(c3_sched_slice_entry_native_t *s)
{
 if(s){s->uncertain=true;s->service.uncertain=true;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;}
 __builtin_trap();
}
static C3_SCHED_RT void slice_native_run(c3_sched_slice_entry_operation_t op,uint32_t a0,uint32_t a1,uint32_t a2,uint32_t a3)
{
 c3_sched_slice_entry_native_t *s=active;
 if(!s||!params(s))slice_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);
 __asm__ volatile("":::"memory");
 uintptr_t r[4]={a0,a1,a2,a3};
 if(!slice_native_guard(s)||c3_sched_slice_service_run(&s->service,op,r)!=C3_SLICE_SERVICE_DONE)slice_native_stop(s);
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);
 __asm__ volatile("":::"memory");
}
static C3_SCHED_RT void slice_native_compute(void){slice_native_run(C3_SLICE_ENTRY_COMPUTE,0,0,0,0);}
static C3_SCHED_RT void slice_native_bg_add(uint32_t id){slice_native_run(C3_SLICE_ENTRY_BG_ADD,id,0,0,0);}
static C3_SCHED_RT void slice_native_bg_remove(uint32_t id){slice_native_run(C3_SLICE_ENTRY_BG_REMOVE,id,0,0,0);}
static C3_SCHED_RT void slice_native_fg_add(uint32_t type,uint32_t deadline){slice_native_run(C3_SLICE_ENTRY_FG_ADD,type,deadline,0,0);}
static C3_SCHED_RT void slice_native_fg_remove(uint32_t type){slice_native_run(C3_SLICE_ENTRY_FG_REMOVE,type,0,0,0);}
static C3_SCHED_RT void slice_native_per_add(uint32_t type,uint32_t row,uint32_t period,uint32_t duration){slice_native_run(C3_SLICE_ENTRY_PER_ADD,type,row,period,duration);}
static C3_SCHED_RT void slice_native_per_remove(uint32_t type,uint32_t row){slice_native_run(C3_SLICE_ENTRY_PER_REMOVE,type,row,0,0);}
static bool output(c3_sched_slice_entry_targets_t *out)
{return range(out,sizeof *out)&&!overlap(out,sizeof *out,&active,sizeof active);}
static void targets(c3_sched_slice_entry_targets_t *out)
{
 *out=(c3_sched_slice_entry_targets_t){(uint32_t)(uintptr_t)slice_native_compute,(uint32_t)(uintptr_t)slice_native_bg_add,
  (uint32_t)(uintptr_t)slice_native_bg_remove,(uint32_t)(uintptr_t)slice_native_fg_add,(uint32_t)(uintptr_t)slice_native_fg_remove,
  (uint32_t)(uintptr_t)slice_native_per_add,(uint32_t)(uintptr_t)slice_native_per_remove};
}
bool c3_sched_slice_entry_native_targets(c3_sched_slice_entry_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!output(out))return false;
 targets(out);return true;
}
bool c3_sched_slice_entry_native_bind(c3_sched_slice_entry_native_t *s,c3_sched_slice_entry_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->retired||!output(out)||
    overlap(out,sizeof *out,s,sizeof *s)||overlap(out,sizeof *out,s->engine,sizeof *s->engine)||
    overlap(out,sizeof *out,s->clock,sizeof *s->clock)||overlap(out,sizeof *out,s->aux,sizeof *s->aux)||
    overlap(out,sizeof *out,s->aux_driver,sizeof *s->aux_driver)||overlap(out,sizeof *out,s->arbiter,sizeof *s->arbiter)||
    overlap(out,sizeof *out,s->arbiter_driver,sizeof *s->arbiter_driver))return false;
 c3_sched_clock_binding_t clock;if(!c3_sched_rt_clock_native_bind(s->clock,&clock))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);
 __asm__ volatile("":::"memory");bool ok=false;
 if(!active&&params(s)&&!s->service.initialized) {
  c3_sched_slice_service_driver_t d={s,slice_native_guard,slice_native_publish,slice_native_restart};
  if(c3_sched_slice_service_init(&s->service,&s->engine->slices,&d)) {
   s->bound=true;active=s;__asm__ volatile("fence iorw,iorw":::"memory");targets(out);ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);
 __asm__ volatile("":::"memory");return ok;
}
bool c3_sched_slice_entry_native_release(c3_sched_slice_entry_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||active!=s||!s->bound||s->retired||
    s->service.busy||s->service.uncertain||
    !c3_sched_init_entry_empty(s->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_slice_entry_native_release(c3_sched_slice_entry_native_t *s){(void)s;return false;}
bool c3_sched_slice_entry_native_targets(c3_sched_slice_entry_targets_t *out){(void)out;return false;}
bool c3_sched_slice_entry_native_bind(c3_sched_slice_entry_native_t *s,c3_sched_slice_entry_targets_t *out){(void)s;(void)out;return false;}
#endif
