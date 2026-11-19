#include "c3_sched_rt_timers.h"
#include "c3_sched_rt.h"
C3_SCHED_RT bool c3_sched_rt_hs_target_valid(uint32_t c)
{return c==UINT32_MAX||c<=0x0fffffffu;}
C3_SCHED_RT bool c3_sched_rt_hus_target_valid(c3_iso_timer_target_t t)
{return t.fine<625&&(t.coarse==UINT32_MAX?t.fine==0:t.coarse<=0x0fffffffu);}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_TIMERS
#include "sdkconfig.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 register/table width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"RT timers require pinned ECO3+");
extern uint8_t rwip_env[]; /* Only original-ROM-confirmed offsets0/4 are read. */
extern uintptr_t *r_modules_funcs_p,*r_osi_funcs_p;
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool range(const void *p,size_t n)
{
 uintptr_t a=(uintptr_t)p;
 return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((const void *)(a+n-1));
}
static C3_SCHED_RT bool routes(const c3_sched_rt_timers_t *s)
{
 uintptr_t hs,hus;
 if(!range(s,sizeof *s)||!s->bound||s->uncertain||(s->allow_task_excluded&&!C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY)||!range((void *)s->clock.modules,0x2e0))return false;
 __asm__ volatile("la %0,r_rwip_timer_hs_set":"=r"(hs));
 __asm__ volatile("la %0,r_rwip_timer_hus_set":"=r"(hus));
 return *(volatile const uint32_t *)(s->clock.modules+0x2d4)==hs&&
        *(volatile const uint32_t *)(s->clock.modules+0x2dc)==hus;
}
static C3_SCHED_RT bool params(const c3_sched_rt_timers_t *s)
{return routes(s)&&(s->allow_task_excluded?c3_sched_rt_clock_excluded_ready(&s->clock):c3_sched_rt_clock_irq_ready(&s->clock));}
static C3_SCHED_RT bool ready(const c3_sched_rt_timers_t *s)
{return params(s)&&!s->busy;}
static C3_SCHED_RT bool output(const c3_sched_rt_timers_t *s,const void *out,size_t n)
{
 if(!range(out,n))return false;
 const void *p[]={s,s->clock.hs_owner,s->clock.hus_owner,(void *)s->clock.modules,
  (void *)s->clock.osi,rwip_env,&r_modules_funcs_p,&r_osi_funcs_p};
 size_t sizes[]={sizeof *s,sizeof *s->clock.hs_owner,sizeof *s->clock.hus_owner,0x2e0,28,8,
  sizeof r_modules_funcs_p,sizeof r_osi_funcs_p};
 for(unsigned i=0;i<8;i++)if(overlap(out,n,p[i],sizes[i]))return false;
 return true;
}
static C3_SCHED_RT void capture_hs(c3_sched_alarm_readback_t *r)
{
 *r=(c3_sched_alarm_readback_t){.control=*(volatile const uint32_t *)(uintptr_t)0x6003100c,
  .sleep_coarse=*(volatile const uint32_t *)(rwip_env+0),
  .coarse=*(volatile const uint32_t *)(uintptr_t)0x600310e8,.complete=true};
}
static C3_SCHED_RT void capture_hus(c3_sched_timer_readback_t *r)
{
 *r=(c3_sched_timer_readback_t){.control=*(volatile const uint32_t *)(uintptr_t)0x6003100c,
  .sleep_coarse=*(volatile const uint32_t *)(rwip_env+4),
  .coarse=*(volatile const uint32_t *)(uintptr_t)0x600310ec,
  .fine_raw=*(volatile const uint32_t *)(uintptr_t)0x600310f0,.complete=true};
}
static C3_SCHED_RT bool pairs(c3_sched_rt_timers_t *s,bool hs)
{
 __asm__ volatile("fence iorw,iorw":::"memory");
 if(hs)capture_hs(&s->hs_samples[0]);else capture_hus(&s->hus_samples[0]);
 __asm__ volatile("fence iorw,iorw":::"memory");
 if(hs)capture_hs(&s->hs_samples[1]);else capture_hus(&s->hus_samples[1]);
 __asm__ volatile("fence iorw,iorw":::"memory");
 return hs?c3_sched_alarm_readback_pair(&s->hs_samples[0],&s->hs_samples[1],&s->hs_result):
  c3_sched_timer_readback_pair(&s->hus_samples[0],&s->hus_samples[1],&s->hus_result);
}
static C3_SCHED_RT bool c3_sched_rt_timers_now(void *ctx,uint32_t *c,uint32_t *f)
{
 c3_sched_rt_timers_t *s=ctx;
 if(!ready(s)||!output(s,c,4)||!output(s,f,4)||overlap(c,4,f,4))return false;
 return s->allow_task_excluded?c3_sched_rt_clock_excluded_now(&s->clock,c,f):c3_sched_rt_clock_native_now(&s->clock,c,f);
}
static C3_SCHED_RT bool finish_write(c3_sched_rt_timers_t *s)
{
 bool ok=s->busy&&params(s);s->busy=false;if(!ok)s->uncertain=true;return ok;
}
static C3_SCHED_RT bool c3_sched_rt_hs_set(void *ctx,uint32_t coarse)
{
 c3_sched_rt_timers_t *s=ctx;
 if(!ready(s)||!c3_sched_rt_hs_target_valid(coarse))return false;
 s->busy=true;register uint32_t a0 __asm__("a0")=coarse;
 __asm__ volatile("call r_rwip_timer_hs_set":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return finish_write(s); /* invocation returned, not timer/readback confirmation */
}
static C3_SCHED_RT bool c3_sched_rt_hus_set(void *ctx,c3_iso_timer_target_t t)
{
 c3_sched_rt_timers_t *s=ctx;
 if(!ready(s)||!c3_sched_rt_hus_target_valid(t))return false;
 s->busy=true;register uint32_t a0 __asm__("a0")=t.coarse;register uint32_t a1 __asm__("a1")=t.fine;
 __asm__ volatile("call r_rwip_timer_hus_set":"+r"(a0),"+r"(a1)::
  "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return finish_write(s);
}
static C3_SCHED_RT bool c3_sched_rt_hs_read(void *ctx,c3_sched_alarm_readback_t *out)
{
 c3_sched_rt_timers_t *s=ctx;if(!ready(s)||!output(s,out,sizeof *out))return false;
 s->busy=true;bool ok=pairs(s,true)&&s->busy&&params(s);s->busy=false;
 if(!ok){s->uncertain=true;return false;}*out=s->hs_result;return true;
}
static C3_SCHED_RT bool c3_sched_rt_hus_read(void *ctx,c3_sched_timer_readback_t *out)
{
 c3_sched_rt_timers_t *s=ctx;if(!ready(s)||!output(s,out,sizeof *out))return false;
 s->busy=true;bool ok=pairs(s,false)&&s->busy&&params(s);s->busy=false;
 if(!ok){s->uncertain=true;return false;}*out=s->hus_result;return true;
}
static bool current(const c3_sched_rt_timers_t *s)
{
 uint32_t hs=(s->hs_result.control&0x400u)?s->hs_result.sleep_coarse:UINT32_MAX;
 c3_iso_timer_target_t hus={UINT32_MAX,0};
 if(s->hus_result.control&0x800u) {
  if(s->hus_result.fine_raw>624)return false;
  hus=(c3_iso_timer_target_t){s->hus_result.sleep_coarse,624u-s->hus_result.fine_raw};
 }
 return c3_sched_alarm_readback_matches(&s->hs_result,hs)&&c3_sched_timer_readback_matches(&s->hus_result,hus);
}
bool c3_sched_rt_timers_native_bind(c3_sched_rt_timers_t *out,const c3_sched_rt_clock_t *clock,
 c3_sched_alarm_service_t *hs,c3_sched_timer_service_t *hus)
{
 if(!out||!clock||!hs||!hus||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||!range(out,sizeof *out)||
    !range(hs,sizeof *hs)||!range(hus,sizeof *hus)||out->bound||out->busy||out->uncertain)return false;
 const void *p[]={out,clock,hs,hus};size_t sizes[]={sizeof *out,sizeof *clock,sizeof *hs,sizeof *hus};
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],sizes[i],p[j],sizes[j]))return false;
 c3_sched_clock_binding_t checked;if(!c3_sched_rt_clock_native_bind(clock,&checked))return false;
 c3_sched_rt_timers_t s={.clock=*clock,.allow_task_excluded=out->allow_task_excluded,.bound=true};
 if(!routes(&s)||!output(&s,out,sizeof *out)||!output(&s,hs,sizeof *hs)||!output(&s,hus,sizeof *hus))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 bool observed=pairs(&s,true)&&pairs(&s,false);__asm__ volatile("":::"memory");
 RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!observed||out->allow_task_excluded!=s.allow_task_excluded||!current(&s)||!c3_sched_rt_clock_native_bind(clock,&checked)||!routes(&s))return false;
 *out=s;*hs=(c3_sched_alarm_service_t){out,c3_sched_rt_timers_now,c3_sched_rt_hs_set,c3_sched_rt_hs_read};
 *hus=(c3_sched_timer_service_t){out,c3_sched_rt_timers_now,c3_sched_rt_hus_set,c3_sched_rt_hus_read};return true;
}
#else
bool c3_sched_rt_timers_native_bind(c3_sched_rt_timers_t *out,const c3_sched_rt_clock_t *clock,
 c3_sched_alarm_service_t *hs,c3_sched_timer_service_t *hus)
{(void)out;(void)clock;(void)hs;(void)hus;return false;}
#endif
