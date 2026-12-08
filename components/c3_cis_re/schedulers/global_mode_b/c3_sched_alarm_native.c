#include "c3_sched_alarm_native.h"
#if defined(ESP_PLATFORM) && (C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER || C3_CIS_RE_SCHED_TIMER_MMIO_READBACK)
#include "sdkconfig.h"
#include "c3_sched_routes.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
_Static_assert(sizeof(uintptr_t)==4,"C3 raw table/register width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned HS service requires C3 ECO3+");
extern uintptr_t *r_modules_funcs_p;
static uintptr_t *modules_live(void)
{return *(uintptr_t *volatile *)&r_modules_funcs_p;}
static bool task_ready(void)
{return !xPortInIsrContext()&&xTaskGetCurrentTaskHandle();}
static bool route(void)
{
 c3_sched_routes_t snapshot;uintptr_t expected;
 if(!c3_sched_routes_capture(&snapshot))return false;
 uintptr_t *modules=modules_live();
 /* The route capture already established DRAM bounds through offset2df.
  * Read only the independently verified HS slot; no native table cast/layout. */
 if((uintptr_t)modules!=snapshot.modules_table)return false;
 uint32_t actual=*(volatile const uint32_t *)((uintptr_t)modules+0x2d4u);
 __asm__ volatile("la %0,r_rwip_timer_hs_set":"=r"(expected));
 return actual==expected&&modules_live()==modules;
}
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER
#include "c3_bt_probe.h"
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool ready(const c3_sched_alarm_native_t *s)
{return s&&s->read&&task_ready()&&c3_sched_timer_owner_matches(s->owner,s->epoch,C3_TIMER_COMPONENT);}
static bool now(void *context,uint32_t *coarse,uint32_t *fine)
{
 const c3_sched_alarm_native_t *s=context;if(!ready(s))return false;
 c3_bt_probe_time_read(coarse,fine);return *coarse<=0x0fffffffu&&*fine<625;
}
static bool set(void *context,uint32_t coarse)
{
 const c3_sched_alarm_native_t *s=context;
 if(!ready(s)||!route()||(coarse!=UINT32_MAX&&coarse>0x0fffffffu))return false;
 register uint32_t a0 __asm__("a0")=coarse;
 __asm__ volatile("call r_rwip_timer_hs_set":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7",
  "t0","t1","t2","t3","t4","t5","t6","memory");
 return true; /* machine call returned; outer service must verify readback */
}
static bool read(void *context,c3_sched_alarm_readback_t *out)
{const c3_sched_alarm_native_t *s=context;return ready(s)&&route()&&s->read(s->read_context,out);}
bool c3_sched_alarm_native_bind(const c3_sched_alarm_native_t *s,c3_sched_alarm_service_t *out)
{
 if(!s||!out||!s->owner||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(s->owner,sizeof *s->owner,out,sizeof *out)||!ready(s)||!route())return false;
 c3_sched_alarm_readback_t before={0};
 if(!read((void *)s,&before))return false;
 uint32_t current=(before.control&0x400u)?before.sleep_coarse:UINT32_MAX;
 if(!c3_sched_alarm_readback_matches(&before,current))return false;
 *out=(c3_sched_alarm_service_t){.context=(void *)s,.now=now,.set=set,.read=read};return true;
}
#else
bool c3_sched_alarm_native_bind(const c3_sched_alarm_native_t *s,c3_sched_alarm_service_t *out)
{(void)s;(void)out;return false;}
#endif
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_TIMER_MMIO_READBACK
#include "esp_bt.h"
#include "esp_memory_utils.h"
extern uint8_t rwip_env[]; /* Known linker identity, only verified offset0 read. */
static c3_sched_alarm_readback_t operands(void)
{
 c3_sched_alarm_readback_t r={0};
 r.control=*(volatile const uint32_t *)(uintptr_t)0x6003100c;
 r.sleep_coarse=*(volatile const uint32_t *)(rwip_env+0);
 r.coarse=*(volatile const uint32_t *)(uintptr_t)0x600310e8;
 r.complete=true;return r;
}
bool c3_sched_alarm_native_readback(void *context,c3_sched_alarm_readback_t *out)
{
 (void)context;
 if(!out||!task_ready()||esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||
    (uintptr_t)out>UINTPTR_MAX-(sizeof *out-1)||!esp_ptr_in_dram(out)||
    !esp_ptr_in_dram((const uint8_t *)out+sizeof *out-1)||!route())return false;
 __asm__ volatile("fence iorw,iorw":::"memory");
 c3_sched_alarm_readback_t a=operands();
 __asm__ volatile("fence iorw,iorw":::"memory");
 c3_sched_alarm_readback_t b=operands();
 __asm__ volatile("fence iorw,iorw":::"memory");
 return c3_sched_alarm_readback_pair(&a,&b,out);
}
#else
bool c3_sched_alarm_native_readback(void *context,c3_sched_alarm_readback_t *out)
{(void)context;(void)out;return false;}
#endif
