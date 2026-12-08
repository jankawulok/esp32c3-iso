#include "c3_sched_entry.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_NATIVE_ENTRY
#include "sdkconfig.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 entry width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned C3 entry requires ECO3+");
#if CONFIG_SECURE_ENABLE_TEE
#error "Native entry MIE protocol is not qualified for TEE/user mode"
#endif
static DRAM_ATTR c3_sched_entry_box_t mailbox;
static inline __attribute__((always_inline)) unsigned lock(void)
{
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);
 __asm__ volatile("":::"memory");return saved;
}
static inline __attribute__((always_inline)) void unlock(unsigned saved)
{
 __asm__ volatile("":::"memory");
 RV_SET_CSR(mstatus,saved&MSTATUS_MIE);
 __asm__ volatile("":::"memory");
}
static void IRAM_ATTR entry(uint32_t bits)
{
 unsigned saved=lock();(void)c3_sched_entry_box_post(&mailbox,bits);unlock(saved);
}
static void IRAM_ATTR hs_entry(void){entry(C3_DISPATCH_HS);}
static void IRAM_ATTR hus_entry(void){entry(C3_DISPATCH_HUS);}
static void IRAM_ATTR sw_entry(void){entry(C3_DISPATCH_SW);}
static bool task(void){return !xPortInIsrContext()&&xTaskGetCurrentTaskHandle();}
bool c3_sched_entry_native_targets(c3_sched_entry_targets_t *out)
{
 if(!out||!task())return false;
 *out=(c3_sched_entry_targets_t){(uint32_t)(uintptr_t)hs_entry,
 (uint32_t)(uintptr_t)hus_entry,(uint32_t)(uintptr_t)sw_entry};return true;
}
bool c3_sched_entry_native_arm(c3_sched_dispatch_ticket_t ticket)
{
 if(!task())return false;
 unsigned saved=lock();bool ok=c3_sched_entry_box_arm(&mailbox,ticket);unlock(saved);return ok;
}
bool c3_sched_entry_native_disarm(c3_sched_dispatch_ticket_t ticket)
{
 if(!task())return false;
 unsigned saved=lock();bool ok=c3_sched_entry_box_disarm(&mailbox,ticket);unlock(saved);return ok;
}
bool c3_sched_entry_native_peek(c3_sched_entry_box_t *out)
{
 if(!out||!task())return false;
 unsigned saved=lock();c3_sched_entry_box_t copy=mailbox;unlock(saved);*out=copy;return true;
}
bool c3_sched_entry_native_transfer(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t ticket)
{
 if(!d||!e||!task())return false;
 uint32_t bits;unsigned saved=lock();bool ok=c3_sched_entry_box_take(&mailbox,ticket,&bits);unlock(saved);
 if(!ok)return false;
 if(!bits)return true;
 if(c3_sched_dispatch_post(d,e,ticket,(uint8_t)bits))return true;
 saved=lock();(void)c3_sched_entry_box_fail(&mailbox,ticket,bits);unlock(saved);return false;
}

#if C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY
#include "esp_memory_utils.h"
static C3_SCHED_RT bool delivery_overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool delivery_range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
C3_SCHED_RT bool c3_sched_entry_native_transfer_irq(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,const c3_sched_rt_clock_t *clock)
{
 if(!delivery_range(d,sizeof *d)||!delivery_range(e,sizeof *e)||
    !c3_sched_rt_clock_irq_ready(clock)||delivery_overlap(clock,sizeof *clock,d,sizeof *d)||
    delivery_overlap(clock,sizeof *clock,e,sizeof *e)||delivery_overlap(clock,sizeof *clock,&mailbox,sizeof mailbox)||clock->hs_owner!=&e->hs_owner||clock->hus_owner!=&e->hus_owner||
    clock->hs_epoch!=t.hs_epoch||clock->hus_epoch!=t.hus_epoch)return false;
 uint32_t bits=mailbox.pending;
 bool ok=c3_sched_entry_deliver(&mailbox,d,e,t);
 if(ok&&!c3_sched_rt_clock_irq_ready(clock)) {
  if(bits)(void)c3_sched_entry_box_fail(&mailbox,t,bits);else mailbox.fault=1;
  return false;
 }
 return ok;
}
#else
C3_SCHED_RT bool c3_sched_entry_native_transfer_irq(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,const c3_sched_rt_clock_t *c)
{(void)d;(void)e;(void)t;(void)c;return false;}
#endif
C3_SCHED_RT bool c3_sched_entry_native_has_pending(void)
{return mailbox.pending!=0u;}

#else
bool c3_sched_entry_native_targets(c3_sched_entry_targets_t *out){(void)out;return false;}
bool c3_sched_entry_native_arm(c3_sched_dispatch_ticket_t t){(void)t;return false;}
bool c3_sched_entry_native_disarm(c3_sched_dispatch_ticket_t t){(void)t;return false;}
bool c3_sched_entry_native_peek(c3_sched_entry_box_t *out){(void)out;return false;}
bool c3_sched_entry_native_transfer(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t){(void)d;(void)e;(void)t;return false;}
#endif

#if !(defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_NATIVE_ENTRY)
C3_SCHED_RT bool c3_sched_entry_native_transfer_irq(c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,const c3_sched_rt_clock_t *c)
{(void)d;(void)e;(void)t;(void)c;return false;}
C3_SCHED_RT bool c3_sched_entry_native_has_pending(void){return false;}
#endif
