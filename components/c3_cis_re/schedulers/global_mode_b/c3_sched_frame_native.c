#include "c3_sched_frame_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_FRAME
#include "sdkconfig.h"
#include "esp_memory_utils.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 register ABI");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned frame ABI requires ECO3+");
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool ready(const c3_sched_frame_native_t *s,const c3_sched_frame_request_t *r)
{
 return range(s,sizeof *s)&&range(r,sizeof *r)&&range(s->engine,sizeof *s->engine)&&
  range(s->clock,sizeof *s->clock)&&!overlap(s,sizeof *s,r,sizeof *r)&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&!overlap(r,sizeof *r,s->engine,sizeof *s->engine)&&
  !overlap(s,sizeof *s,s->clock,sizeof *s->clock)&&!overlap(r,sizeof *r,s->clock,sizeof *s->clock)&&
  !overlap(s->engine,sizeof *s->engine,s->clock,sizeof *s->clock)&&
  executable((uintptr_t)s->verify_context)&&executable(r->target_raw)&&
  c3_sched_rt_clock_irq_ready(s->clock)&&s->clock->hs_owner==&s->engine->hs_owner&&
  s->clock->hus_owner==&s->engine->hus_owner&&s->clock->hs_epoch==r->ticket.hs_epoch&&
  s->clock->hus_epoch==r->ticket.hus_epoch&&s->engine&&!s->engine->fault&&s->engine->frame.live&&
  r->ticket.slot==s->engine->frame.ticket.slot&&r->ticket.status_raw==s->engine->frame.ticket.status_raw;
}
C3_SCHED_RT c3_sched_frame_result_t c3_sched_frame_native_invoke(void *context,const c3_sched_frame_request_t *r)
{
 c3_sched_frame_native_t *s=context;
 if(!ready(s,r)||s->in_call||s->uncertain||s->returned_calls==UINT32_MAX)return C3_FRAME_REFUSED;
 c3_sched_frame_request_t request=*r;c3_sched_frame_native_t binding=*s;
 s->in_call=true;
 if(!binding.verify_context(binding.context,&request)||!s->in_call||s->uncertain||
    s->returned_calls!=binding.returned_calls||s->engine!=binding.engine||s->clock!=binding.clock||
    s->context!=binding.context||s->verify_context!=binding.verify_context) {
  s->uncertain=true;s->in_call=false;return C3_FRAME_UNCONFIRMED;
 }
 register uint32_t a0 __asm__("a0")=request.coarse_raw;
 register uint32_t a1 __asm__("a1")=request.token_raw;
 register uint32_t a2 __asm__("a2")=request.ticket.status_raw;
 register uintptr_t entry __asm__("s1")=request.target_raw;
 /* sch_prog.o end+96..a2 and skip+b6..c0. No inferred source prototype or
  * return value. Callback may reenter routed admission/removal. */
 __asm__ volatile("jalr ra,0(%3)":"+r"(a0),"+r"(a1),"+r"(a2):"r"(entry):
  "ra","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 bool intact=s->in_call&&!s->uncertain&&s->returned_calls==binding.returned_calls&&
  s->engine==binding.engine&&s->clock==binding.clock&&s->context==binding.context&&
  s->verify_context==binding.verify_context&&c3_sched_rt_clock_irq_ready(s->clock);
 if(s->returned_calls==binding.returned_calls)s->returned_calls++;
 s->in_call=false;
 if(!intact){s->uncertain=true;return C3_FRAME_UNCONFIRMED;}
 return C3_FRAME_RETURNED;
}
#else
C3_SCHED_RT c3_sched_frame_result_t c3_sched_frame_native_invoke(void *context,const c3_sched_frame_request_t *r)
{(void)context;(void)r;return C3_FRAME_REFUSED;}
#endif
