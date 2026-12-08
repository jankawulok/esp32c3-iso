#include "c3_sched_rt.h"
#include "c3_sched_callback_native.h"
C3_SCHED_RT bool c3_sched_callback_request_valid(const c3_sched_callback_request_t *r)
{
 if(!r||!r->key.id||!r->key.generation||(r->target_raw&1u))return false;
#if UINTPTR_MAX > UINT32_MAX
 if(r->argument_raw>UINT32_MAX)return false;
#endif
 switch(r->domain) {
 case C3_NATIVE_CALLBACK_START:case C3_NATIVE_CALLBACK_CANCEL:
  return r->argument_raw&&!(r->argument_raw&3u);
 case C3_NATIVE_CALLBACK_ALARM:
  return r->target_raw&&r->argument_raw&&!(r->argument_raw&3u);
 case C3_NATIVE_CALLBACK_PLAN_TAG:
  return r->argument_raw<=UINT16_MAX;
 default:return false;
 }
}
/* Byte decoding permits unaligned copied evidence without native struct casts. */
static C3_SCHED_RT uint32_t snapshot_u32(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
C3_SCHED_RT bool c3_sched_callback_request_matches_snapshot(const c3_sched_callback_request_t *r,
 uint32_t node,const void *snapshot,size_t length)
{
 if(!c3_sched_callback_request_valid(r)||!node||(node&3u)||!snapshot)return false;
 size_t offset;
 switch(r->domain) {
 case C3_NATIVE_CALLBACK_START:offset=24;break;
 case C3_NATIVE_CALLBACK_CANCEL:offset=32;break;
 case C3_NATIVE_CALLBACK_ALARM:offset=8;break;
 case C3_NATIVE_CALLBACK_PLAN_TAG:offset=24;break;
 default:return false;
 }
 if(length<offset+4)return false;
 const uint8_t *p=snapshot;
 uintptr_t argument=r->domain==C3_NATIVE_CALLBACK_PLAN_TAG?
  (uintptr_t)((uint16_t)p[20]|((uint16_t)p[21]<<8)):(uintptr_t)node;
 return r->target_raw==snapshot_u32(p+offset)&&r->argument_raw==argument;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_NATIVE_CALLBACK
#include "sdkconfig.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
_Static_assert(sizeof(uintptr_t)==4,"C3 raw register ABI width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned callback ABI requires C3 ECO3+");
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool target_and_argument(const c3_sched_callback_request_t *r)
{
 if(r->target_raw&&!esp_ptr_executable((const void *)(uintptr_t)r->target_raw))return false;
 if(r->domain==C3_NATIVE_CALLBACK_PLAN_TAG)return true;
 size_t prefix=r->domain==C3_NATIVE_CALLBACK_ALARM?12u:36u;
 uintptr_t a=r->argument_raw;
 return a<=UINTPTR_MAX-(prefix-1)&&esp_ptr_in_dram((const void *)a)&&
        esp_ptr_in_dram((const void *)(a+prefix-1));
}
c3_sched_callback_native_result_t c3_sched_callback_native_invoke(
 c3_sched_callback_native_state_t *s,const c3_sched_callback_native_gate_t *g,
 const c3_sched_callback_request_t *r)
{
 if(!s||!g||!g->owner||!g->verify_context||!c3_sched_callback_request_valid(r)||
    s->in_call||s->uncertain||s->returned_calls==UINT32_MAX||
    xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    overlap(s,sizeof *s,g,sizeof *g)||overlap(s,sizeof *s,r,sizeof *r)||
    overlap(s,sizeof *s,g->owner,sizeof *g->owner)||
    !c3_sched_timer_owner_matches(g->owner,g->epoch,C3_TIMER_COMPONENT)||
    !target_and_argument(r))return C3_NATIVE_CALLBACK_REFUSED;
 /* Copy before invoking a verifier so an internal context callback cannot
  * silently switch which code/argument this already-validated request uses. */
 c3_sched_callback_request_t request=*r;c3_sched_callback_native_gate_t gate=*g;
 s->in_call=true;
 if(!gate.verify_context(gate.context,&request)||s->uncertain||!s->in_call||
    !c3_sched_timer_owner_matches(gate.owner,gate.epoch,C3_TIMER_COMPONENT)) {
  s->in_call=false;return C3_NATIVE_CALLBACK_REFUSED;
 }
 if(!request.target_raw){s->in_call=false;return C3_NATIVE_CALLBACK_SKIPPED;}
 uint32_t calls_before=s->returned_calls;
 register uintptr_t a0 __asm__("a0")=request.argument_raw;
 register uintptr_t entry __asm__("s1")=request.target_raw;
 /* Caller-saved clobbers match the verified C3 register call convention. No
  * source return type is inferred from a return register the native ignores. */
 __asm__ volatile("jalr ra,0(%1)":"+r"(a0):"r"(entry):
   "ra","a1","a2","a3","a4","a5","a6","a7",
   "t0","t1","t2","t3","t4","t5","t6","memory");
 bool intact=s->in_call&&!s->uncertain&&s->returned_calls==calls_before;
 if(s->returned_calls==calls_before)s->returned_calls++;
 s->in_call=false;
 if(!intact||!c3_sched_timer_owner_matches(gate.owner,gate.epoch,C3_TIMER_COMPONENT)) {
  s->uncertain=true;return C3_NATIVE_CALLBACK_UNCONFIRMED;
 }
 return C3_NATIVE_CALLBACK_RETURNED;
}
#else
c3_sched_callback_native_result_t c3_sched_callback_native_invoke(
 c3_sched_callback_native_state_t *s,const c3_sched_callback_native_gate_t *g,
 const c3_sched_callback_request_t *r)
{(void)s;(void)g;(void)r;return C3_NATIVE_CALLBACK_REFUSED;}
#endif
