#include "c3_sched_callback_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_CALLBACK
#include "sdkconfig.h"
#include "esp_memory_utils.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 callback operand width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned ECO3+ callbacks");
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool ready(const c3_sched_callback_native_gate_t *g,const c3_sched_rt_clock_t *clock,
 const c3_sched_callback_request_t *r)
{
 if(!range(g,sizeof *g)||!range(r,sizeof *r)||!c3_sched_rt_clock_irq_ready(clock)||
    !c3_sched_callback_request_valid(r)||!executable((uintptr_t)g->verify_context)||
    (r->target_raw&&!executable(r->target_raw))||
    !((g->owner==clock->hs_owner&&g->epoch==clock->hs_epoch)||(g->owner==clock->hus_owner&&g->epoch==clock->hus_epoch)))return false;
 return r->domain==C3_NATIVE_CALLBACK_PLAN_TAG||range((void *)r->argument_raw,r->domain==C3_NATIVE_CALLBACK_ALARM?12:36);
}
C3_SCHED_RT c3_sched_callback_native_result_t c3_sched_callback_native_invoke_irq(
 c3_sched_callback_native_state_t *s,const c3_sched_callback_native_gate_t *g,
 const c3_sched_rt_clock_t *clock,const c3_sched_callback_request_t *r)
{
 if(!range(s,sizeof *s)||s->in_call||s->uncertain||s->returned_calls==UINT32_MAX||!ready(g,clock,r)||
    overlap(s,sizeof *s,g,sizeof *g)||overlap(s,sizeof *s,r,sizeof *r)||
    overlap(s,sizeof *s,clock,sizeof *clock)||overlap(s,sizeof *s,clock->hs_owner,sizeof *clock->hs_owner)||
    overlap(s,sizeof *s,clock->hus_owner,sizeof *clock->hus_owner))return C3_NATIVE_CALLBACK_REFUSED;
 c3_sched_callback_native_gate_t gate=*g;c3_sched_callback_request_t request=*r;
 uint32_t calls=s->returned_calls;s->in_call=true;
 if(!gate.verify_context(gate.context,&request)||!s->in_call||s->uncertain||s->returned_calls!=calls||!ready(&gate,clock,&request)) {
  s->uncertain=true;s->in_call=false;return C3_NATIVE_CALLBACK_UNCONFIRMED;
 }
 if(!request.target_raw){s->in_call=false;return C3_NATIVE_CALLBACK_SKIPPED;}
 register uintptr_t a0 __asm__("a0")=request.argument_raw;
 register uintptr_t entry __asm__("s1")=request.target_raw;
 __asm__ volatile("jalr ra,0(%1)":"+r"(a0):"r"(entry):
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 bool intact=s->in_call&&!s->uncertain&&s->returned_calls==calls&&ready(&gate,clock,&request);
 if(s->returned_calls==calls)s->returned_calls++;
 s->in_call=false;
 if(!intact){s->uncertain=true;return C3_NATIVE_CALLBACK_UNCONFIRMED;}
 return C3_NATIVE_CALLBACK_RETURNED;
}
#else
C3_SCHED_RT c3_sched_callback_native_result_t c3_sched_callback_native_invoke_irq(
 c3_sched_callback_native_state_t *s,const c3_sched_callback_native_gate_t *g,
 const c3_sched_rt_clock_t *clock,const c3_sched_callback_request_t *r)
{(void)s;(void)g;(void)clock;(void)r;return C3_NATIVE_CALLBACK_REFUSED;}
#endif
