#include "c3_sched_timer_native.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_NATIVE_TIMER
#include "sdkconfig.h"
#include "c3_bt_probe.h"
#include "c3_sched_routes.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
_Static_assert(sizeof(uintptr_t)==4,"C3 raw register width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned native timer requires C3 ECO3 or newer");
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool ready(const c3_sched_timer_native_t *s)
{return s&&s->read&&!xPortInIsrContext()&&xTaskGetCurrentTaskHandle()&&
 c3_sched_timer_owner_matches(s->owner,s->epoch,C3_TIMER_COMPONENT);}
static bool route(void)
{
 c3_sched_routes_t r;uintptr_t expected;
 __asm__ volatile("la %0,r_rwip_timer_hus_set":"=r"(expected));
 return c3_sched_routes_capture(&r)&&r.timer_setter==expected;
}
static bool now(void *context,uint32_t *coarse,uint32_t *fine)
{
 const c3_sched_timer_native_t *s=context;
 if(!ready(s))return false;
 c3_bt_probe_time_read(coarse,fine);return *coarse<=0x0fffffffu&&*fine<625;
}
static bool set(void *context,c3_iso_timer_target_t target)
{
 const c3_sched_timer_native_t *s=context;
 if(!ready(s)||!route()||target.fine>=625||
    (target.coarse==UINT32_MAX?target.fine!=0:target.coarse>0x0fffffffu))return false;
 register uint32_t a0 __asm__("a0")=target.coarse;
 register uint32_t a1 __asm__("a1")=target.fine;
 /* Verified setter inputs, return registers intentionally ignored. */
 __asm__ volatile("call r_rwip_timer_hus_set":"+r"(a0),"+r"(a1)::
   "ra","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return true; /* invocation returned, NOT proof of successful programming */
}
static bool read(void *context,c3_sched_timer_readback_t *out)
{const c3_sched_timer_native_t *s=context;return ready(s)&&route()&&s->read(s->read_context,out);}
bool c3_sched_timer_native_bind(const c3_sched_timer_native_t *s,c3_sched_timer_service_t *out)
{
 if(!s||!out||!s->owner||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(s->owner,sizeof *s->owner,out,sizeof *out)||!ready(s)||!route())return false;
 /* Do not expose a setter if the supplied readback cannot observe even the
  * current timer consistently (including a disabled/stub reader). */
 c3_sched_timer_readback_t before={0};
 if(!read((void *)s,&before))return false;
 c3_iso_timer_target_t current={UINT32_MAX,0};
 if(before.control&0x800u) {
  if(before.fine_raw>624)return false;
  current=(c3_iso_timer_target_t){before.sleep_coarse,624u-before.fine_raw};
 }
 if(!c3_sched_timer_readback_matches(&before,current))return false;
 *out=(c3_sched_timer_service_t){.context=(void *)s,.now=now,.set=set,.read=read};
 return true;
}
#else
bool c3_sched_timer_native_bind(const c3_sched_timer_native_t *s,c3_sched_timer_service_t *out)
{(void)s;(void)out;return false;}
#endif

#if defined(ESP_PLATFORM) && (C3_CIS_RE_SCHED_TIMER_MMIO_READBACK || C3_CIS_RE_SPLIT_HUS_TIMER_OBSERVE)
#include "sdkconfig.h"
#include "c3_sched_routes.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Timer readback requires ECO3 or newer");
extern uint8_t rwip_env[]; /* linker identity; only verified +4 is accessed */
#include "esp_attr.h"
c3_sched_timer_readback_t IRAM_ATTR c3_sched_timer_sample_operands(void)
{
 c3_sched_timer_readback_t r={0};
 r.control=*(volatile const uint32_t *)(uintptr_t)0x6003100c;
 r.sleep_coarse=*(volatile const uint32_t *)(rwip_env+4);
 r.coarse=*(volatile const uint32_t *)(uintptr_t)0x600310ec;
 r.fine_raw=*(volatile const uint32_t *)(uintptr_t)0x600310f0;
 r.complete=true;return r;
}
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_TIMER_MMIO_READBACK
bool c3_sched_timer_native_readback(void *context,c3_sched_timer_readback_t *out)
{
 (void)context;
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||
    (uintptr_t)out>UINTPTR_MAX-(sizeof *out-1)||!esp_ptr_in_dram(out)||
    !esp_ptr_in_dram((const uint8_t *)out+sizeof *out-1))return false;
 c3_sched_routes_t routes;
 if(!c3_sched_routes_capture(&routes))return false;
 __asm__ volatile("fence iorw,iorw":::"memory");
 c3_sched_timer_readback_t a=c3_sched_timer_sample_operands();
 __asm__ volatile("fence iorw,iorw":::"memory");
 c3_sched_timer_readback_t b=c3_sched_timer_sample_operands();
 __asm__ volatile("fence iorw,iorw":::"memory");
 return c3_sched_timer_readback_pair(&a,&b,out);
}
#else
bool c3_sched_timer_native_readback(void *context,c3_sched_timer_readback_t *out)
{(void)context;(void)out;return false;}
#endif
