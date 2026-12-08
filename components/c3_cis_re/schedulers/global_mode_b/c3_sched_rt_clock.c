#include "c3_sched_rt_clock.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
bool c3_sched_clock_routes_decode(uint32_t getter,const void *raw,size_t n,c3_sched_clock_routes_t *out)
{
 if(!raw||!out||n<28||overlap(raw,n,out,sizeof *out)||!getter||(getter&1u))return false;
 const uint8_t *p=raw;
 if(get(p)!=0xfadebeadu||get(p+4)!=0x0001000bu)return false;
 c3_sched_clock_routes_t r={getter,get(p+20),get(p+24)};
 if(!r.disable||!r.restore||(r.disable&1u)||(r.restore&1u))return false;
 *out=r;return true;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_CLOCK
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 table word width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"RT clock requires pinned ECO3+");
#if CONFIG_SECURE_ENABLE_TEE
#error "RT clock MIE context gate does not support TEE/user mode"
#endif
extern uintptr_t *r_modules_funcs_p,*r_osi_funcs_p;
static C3_SCHED_RT bool range(const void *p,size_t n)
{
 uintptr_t a=(uintptr_t)p;
 return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((const void *)(a+n-1));
}
static C3_SCHED_RT bool executable(uint32_t a)
{return a&&!(a&1u)&&(esp_ptr_in_iram((const void *)(uintptr_t)a)||(a>=SOC_IROM_MASK_LOW&&a<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT uintptr_t modules(void)
{return (uintptr_t)*(uintptr_t *volatile *)&r_modules_funcs_p;}
static C3_SCHED_RT uintptr_t osi(void)
{return (uintptr_t)*(uintptr_t *volatile *)&r_osi_funcs_p;}
static C3_SCHED_RT uint32_t load(uintptr_t a){return *(volatile const uint32_t *)a;}
static C3_SCHED_RT bool params(const c3_sched_rt_clock_t *s)
{
 if(!range(s,sizeof *s)||!range(s->hs_owner,sizeof *s->hs_owner)||!range(s->hus_owner,sizeof *s->hus_owner)||
    overlap(s,sizeof *s,s->hs_owner,sizeof *s->hs_owner)||overlap(s,sizeof *s,s->hus_owner,sizeof *s->hus_owner)||
    overlap(s->hs_owner,sizeof *s->hs_owner,s->hus_owner,sizeof *s->hus_owner)||
    !range((const void *)s->modules,0x2c8)||!range((const void *)s->osi,28)||
    !c3_sched_timer_owner_matches(s->hs_owner,s->hs_epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(s->hus_owner,s->hus_epoch,C3_TIMER_COMPONENT)||
    modules()!=s->modules||osi()!=s->osi)return false;
 uintptr_t expected;__asm__ volatile("la %0,r_rwip_time_get":"=r"(expected));
 return s->routes.getter==expected&&executable(s->routes.disable)&&executable(s->routes.restore)&&
  load(s->modules+0x2c4)==s->routes.getter&&load(s->osi)==0xfadebeadu&&load(s->osi+4)==0x1000bu&&
  load(s->osi+20)==s->routes.disable&&load(s->osi+24)==s->routes.restore&&
  modules()==s->modules&&osi()==s->osi;
}
static C3_SCHED_RT bool params_fast(const c3_sched_rt_clock_t *s)
{
 return s&&s->hs_owner&&s->hus_owner&&
  c3_sched_timer_owner_matches(s->hs_owner,s->hs_epoch,C3_TIMER_COMPONENT)&&
  c3_sched_timer_owner_matches(s->hus_owner,s->hus_epoch,C3_TIMER_COMPONENT)&&
  modules()==s->modules&&osi()==s->osi&&load(s->modules+0x2c4)==s->routes.getter;
}
C3_SCHED_RT bool c3_sched_rt_clock_irq_ready(const c3_sched_rt_clock_t *s)
{return !(RV_READ_CSR(mstatus)&MSTATUS_MIE)&&xPortInIsrContext()&&params_fast(s);}
C3_SCHED_RT bool c3_sched_rt_clock_excluded_ready(const c3_sched_rt_clock_t *s)
{
#if C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY
 /* Pinned FreeRTOS tasks.c declares volatile TCB pointers in pxCurrentTCBs;
  * C3 has one core. Same-image getter disassembly is exactly a word load from
  * this DRAM symbol and ret. Do not dereference or declare a TCB structure. */
 extern TaskHandle_t volatile pxCurrentTCBs[];
 return !(RV_READ_CSR(mstatus)&MSTATUS_MIE)&&params_fast(s)&&
  (xPortInIsrContext()||(pxCurrentTCBs[0]!=NULL));
#else
 (void)s;return false;
#endif
}
static C3_SCHED_RT bool read_now(void *context,uint32_t *coarse,uint32_t *fine,bool excluded)
{
 const c3_sched_rt_clock_t *s=context;
 if(!(excluded?c3_sched_rt_clock_excluded_ready(s):c3_sched_rt_clock_irq_ready(s))||!range(coarse,4)||!range(fine,4)||overlap(coarse,4,fine,4))return false;
 const void *p[]={s,s->hs_owner,s->hus_owner,(const void *)s->modules,(const void *)s->osi,
  &r_modules_funcs_p,&r_osi_funcs_p};
 size_t sizes[]={sizeof *s,sizeof *s->hs_owner,sizeof *s->hus_owner,0x2c8,28,sizeof r_modules_funcs_p,sizeof r_osi_funcs_p};
 for(unsigned i=0;i<7;i++)if(overlap(coarse,4,p[i],sizes[i])||overlap(fine,4,p[i],sizes[i]))return false;
#if C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY
 if(excluded) {
  extern TaskHandle_t volatile pxCurrentTCBs[];
  if(overlap(coarse,4,(const void *)pxCurrentTCBs,sizeof(TaskHandle_t))||
     overlap(fine,4,(const void *)pxCurrentTCBs,sizeof(TaskHandle_t)))return false;
 }
#endif
 register uint32_t a0 __asm__("a0");register uint32_t a1 __asm__("a1");
 __asm__ volatile("call r_rwip_time_get":"=r"(a0),"=r"(a1)::
  "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 uint32_t c=a0,f=a1;
 if(c>0x0fffffffu||f>=625||(RV_READ_CSR(mstatus)&MSTATUS_MIE))return false;
 *coarse=c;*fine=f;return true;
}
C3_SCHED_RT bool c3_sched_rt_clock_native_now(void *s,uint32_t *c,uint32_t *f)
{return read_now(s,c,f,false);}
C3_SCHED_RT bool c3_sched_rt_clock_excluded_now(void *s,uint32_t *c,uint32_t *f)
{return read_now(s,c,f,true);}
static bool task(void){return !xPortInIsrContext()&&xTaskGetCurrentTaskHandle();}
bool c3_sched_rt_clock_native_prepare(c3_sched_rt_clock_t *out,
 const c3_sched_timer_owner_t *hs,uint32_t he,const c3_sched_timer_owner_t *hus,uint32_t hue,
 c3_sched_clock_routes_t expected)
{
 if(!task()||esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||!range(out,sizeof *out)||
    !range(hs,sizeof *hs)||!range(hus,sizeof *hus)||overlap(out,sizeof *out,hs,sizeof *hs)||
    overlap(out,sizeof *out,hus,sizeof *hus))return false;
 c3_sched_rt_clock_t s={hs,hus,he,hue,modules(),osi(),expected};
 /* params requires a DRAM snapshot; s is task-stack storage on this target. */
 if(!params(&s)||overlap(out,sizeof *out,(const void *)s.modules,0x2c8)||
    overlap(out,sizeof *out,(const void *)s.osi,28))return false;
 *out=s;return true;
}
bool c3_sched_rt_clock_native_bind(const c3_sched_rt_clock_t *s,c3_sched_clock_binding_t *out)
{
 if(!task()||esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||!params(s)||!range(out,sizeof *out)||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(out,sizeof *out,s->hs_owner,sizeof *s->hs_owner)||
    overlap(out,sizeof *out,s->hus_owner,sizeof *s->hus_owner)||
    overlap(out,sizeof *out,(const void *)s->modules,0x2c8)||overlap(out,sizeof *out,(const void *)s->osi,28))return false;
 *out=(c3_sched_clock_binding_t){(void *)s,c3_sched_rt_clock_native_now};return true;
}
#else
C3_SCHED_RT bool c3_sched_rt_clock_excluded_now(void *s,uint32_t *c,uint32_t *f)
{(void)s;(void)c;(void)f;return false;}
C3_SCHED_RT bool c3_sched_rt_clock_excluded_ready(const c3_sched_rt_clock_t *s)
{(void)s;return false;}
C3_SCHED_RT bool c3_sched_rt_clock_irq_ready(const c3_sched_rt_clock_t *s)
{(void)s;return false;}
C3_SCHED_RT bool c3_sched_rt_clock_native_now(void *s,uint32_t *c,uint32_t *f)
{(void)s;(void)c;(void)f;return false;}
bool c3_sched_rt_clock_native_prepare(c3_sched_rt_clock_t *o,const c3_sched_timer_owner_t *hs,
 uint32_t he,const c3_sched_timer_owner_t *hus,uint32_t hue,c3_sched_clock_routes_t e)
{(void)o;(void)hs;(void)he;(void)hus;(void)hue;(void)e;return false;}
bool c3_sched_rt_clock_native_bind(const c3_sched_rt_clock_t *s,c3_sched_clock_binding_t *out)
{(void)s;(void)out;return false;}
#endif
