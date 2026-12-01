#include "c3_sched_engine_native.h"
#include "c3_sched_rt.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ENGINE_NATIVE
#include "esp_memory_utils.h"
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool params_fast(const c3_sched_engine_native_t *s)
{
 return range(s,sizeof *s)&&!s->uncertain&&range(s->engine,sizeof *s->engine)&&
  range(s->capture,sizeof *s->capture)&&range(s->publication,sizeof *s->publication)&&range(s->publisher,sizeof *s->publisher)&&
  range(s->aux,sizeof *s->aux)&&range(s->aux_publisher,sizeof *s->aux_publisher)&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&!overlap(s,sizeof *s,s->capture,sizeof *s->capture)&&
  !overlap(s,sizeof *s,s->publication,sizeof *s->publication)&&!overlap(s,sizeof *s,s->publisher,sizeof *s->publisher)&&
  !overlap(s,sizeof *s,s->aux,sizeof *s->aux)&&!overlap(s,sizeof *s,s->aux_publisher,sizeof *s->aux_publisher)&&
  executable((uintptr_t)s->verify_context)&&executable((uintptr_t)s->source)&&
  executable((uintptr_t)s->publisher->read)&&executable((uintptr_t)s->publisher->write)&&
  executable((uintptr_t)s->aux_publisher->read)&&executable((uintptr_t)s->aux_publisher->write)&&
  range(s->clock,sizeof *s->clock)&&s->clock->hs_owner==&s->engine->hs_owner&&s->clock->hus_owner==&s->engine->hus_owner&&
  s->capture->bound&&!s->capture->busy&&!s->capture->uncertain&&s->publication->initialized&&!s->publication->busy&&!s->publication->uncertain&&
  s->aux->initialized&&!s->aux->busy&&!s->aux->uncertain&&
  s->capture->binding.engine==s->engine&&s->capture->binding.clock.hs_epoch==s->clock->hs_epoch&&
  s->capture->binding.clock.hus_epoch==s->clock->hus_epoch&&!s->engine->fault;
}
static C3_SCHED_RT bool params(const c3_sched_engine_native_t *s)
{return params_fast(s)&&c3_sched_engine_valid(s->engine);}
static C3_SCHED_RT bool ready_fast(const c3_sched_engine_native_t *s)
{return params_fast(s)&&c3_sched_rt_clock_irq_ready(s->clock);}
static C3_SCHED_RT bool ready(const c3_sched_engine_native_t *s)
{return params(s)&&c3_sched_rt_clock_irq_ready(s->clock);}
static C3_SCHED_RT bool now(void *context,uint32_t *c,uint32_t *f)
{c3_sched_engine_native_t *s=context;return ready_fast(s)&&!s->busy&&c3_sched_rt_clock_native_now((void *)s->clock,c,f);}
static C3_SCHED_RT bool gate(void *context,const c3_sched_callback_request_t *r)
{
 c3_sched_engine_native_t *s=context;
 return ready_fast(s)&&s->busy&&r->domain==s->request.domain&&r->key.id==s->request.key.id&&
  r->key.generation==s->request.key.generation&&r->target_raw==s->request.target_raw&&r->argument_raw==s->request.argument_raw&&
  s->verify_context(s->context,r);
}
static C3_SCHED_RT bool fail(c3_sched_engine_native_t *s)
{s->uncertain=true;s->busy=false;return false;}
static C3_SCHED_RT bool invoke(void *context,c3_sched_engine_callback_t kind,c3_sched_key_t key,
 uint32_t target,uintptr_t argument,c3_sched_engine_callback_receipt_t *receipt)
{
 c3_sched_engine_native_t *s=context;
 if(!ready(s)||s->busy||!range(receipt,sizeof *receipt)||overlap(s,sizeof *s,receipt,sizeof *receipt)||
    !s->engine->dispatch_busy||(kind!=C3_ENGINE_START&&kind!=C3_ENGINE_CANCEL&&kind!=C3_ENGINE_ALARM))return false;
 s->busy=true;s->backing=0;
 s->request=(c3_sched_callback_request_t){.domain=kind==C3_ENGINE_START?C3_NATIVE_CALLBACK_START:
  kind==C3_ENGINE_CANCEL?C3_NATIVE_CALLBACK_CANCEL:C3_NATIVE_CALLBACK_ALARM,.key=key,.target_raw=target,.argument_raw=argument};
 if(!c3_sched_publication_sync(s->publication,s->engine,s->publisher)||!c3_sched_aux_sync(s->aux,s->engine,s->aux_publisher)||
    !c3_sched_program_capture_native_read_software(s->capture,&s->before.software)||
    !c3_sched_engine_program_matches(s->engine,&s->before.software)||!s->verify_context(s->context,&s->request))return fail(s);
 if(kind==C3_ENGINE_START) {
  if(!s->source(s->context,&s->request,false,&s->before,&s->backing))return fail(s);
  for(unsigned i=0;i<16;i++)if(s->engine->programmer.slots[i].used&&s->engine->programmer.slots[i].backing==s->backing)return fail(s);
 }
 c3_sched_callback_native_gate_t g={.owner=kind==C3_ENGINE_ALARM?&s->engine->hs_owner:&s->engine->hus_owner,
  .epoch=kind==C3_ENGINE_ALARM?s->clock->hs_epoch:s->clock->hus_epoch,.context=s,.verify_context=gate};
 c3_sched_callback_native_result_t result=c3_sched_callback_native_invoke_irq(&s->callback,&g,s->clock,&s->request);
 if((result!=C3_NATIVE_CALLBACK_RETURNED&&result!=C3_NATIVE_CALLBACK_SKIPPED)||!s->busy||!ready(s)||
    !c3_sched_program_capture_native_read_software(s->capture,&s->after.software))return fail(s);
 c3_sched_program_observation_t o;
 if(!c3_sched_program_observe_publish(&s->before.software,&s->after.software,&o)||o.change==C3_PROGRAM_OBS_UNKNOWN)return fail(s);
 uintptr_t backing=s->backing;
 if(kind==C3_ENGINE_START&&(!s->source(s->context,&s->request,true,&s->after,&backing)||
    (s->backing&&backing!=s->backing)))return fail(s);
 if(o.change==C3_PROGRAM_OBS_ONE&&(kind!=C3_ENGINE_START||!backing))return fail(s);
 *receipt=(c3_sched_engine_callback_receipt_t){.scope_exclusive=true,.before=&s->before.software,.after=&s->after.software,
  .backing=o.change==C3_PROGRAM_OBS_ONE?backing:0};
 s->busy=false;return true;
}
bool c3_sched_engine_native_bind(c3_sched_engine_native_t *s,c3_sched_engine_driver_t *out)
{
 c3_sched_clock_binding_t clock;
 if(!params(s)||s->busy||!c3_sched_rt_clock_native_bind(s->clock,&clock)||!range(out,sizeof *out)||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(out,sizeof *out,s->engine,sizeof *s->engine)||overlap(out,sizeof *out,s->capture,sizeof *s->capture)||
    overlap(out,sizeof *out,s->publication,sizeof *s->publication)||overlap(out,sizeof *out,s->publisher,sizeof *s->publisher)||
    overlap(out,sizeof *out,s->aux,sizeof *s->aux)||overlap(out,sizeof *out,s->aux_publisher,sizeof *s->aux_publisher)||
    overlap(out,sizeof *out,s->clock,sizeof *s->clock))return false;
 *out=(c3_sched_engine_driver_t){s,now,invoke};return true;
}
#else
bool c3_sched_engine_native_bind(c3_sched_engine_native_t *s,c3_sched_engine_driver_t *out)
{(void)s;(void)out;return false;}
#endif
