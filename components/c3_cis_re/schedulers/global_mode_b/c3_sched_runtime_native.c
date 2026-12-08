#include "c3_sched_runtime_native.h"
#include "c3_sched_rt.h"
#include "c3_sched_init_entry.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RUNTIME_NATIVE
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
static DRAM_ATTR c3_sched_runtime_native_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool params_links(const c3_sched_runtime_native_t *s)
{
 if(!range(s,sizeof *s)||s->uncertain||!range(s->callbacks,sizeof *s->callbacks)||!range(s->finish,sizeof *s->finish)||
    !range(s->finish_io,sizeof *s->finish_io)||!range(s->callbacks->engine,sizeof *s->callbacks->engine)||
    !range(s->finish_io->callback,sizeof *s->finish_io->callback)||!range(s->hs,sizeof *s->hs)||!range(s->hus,sizeof *s->hus)||
    !range(s->callbacks->capture,sizeof *s->callbacks->capture)||!range(s->callbacks->publication,sizeof *s->callbacks->publication)||
    !range(s->callbacks->aux,sizeof *s->callbacks->aux)||
    !executable((uintptr_t)s->verify_context)||!executable((uintptr_t)s->hs->now)||!executable((uintptr_t)s->hs->set)||!executable((uintptr_t)s->hs->read)||
    !executable((uintptr_t)s->hus->now)||!executable((uintptr_t)s->hus->set)||!executable((uintptr_t)s->hus->read)||
    ((s->finish_observer_begin||s->finish_observer_end)&&
     (!executable((uintptr_t)s->finish_observer_begin)||!executable((uintptr_t)s->finish_observer_end))))return false;
 return s->finish_io->capture==s->callbacks->capture&&s->finish_io->callback&&
  s->finish_io->callback->engine==s->callbacks->engine&&s->finish_io->callback->clock==s->callbacks->clock;
}
static C3_SCHED_RT bool params(const c3_sched_runtime_native_t *s)
{
 if(!params_links(s))return false;
 const void *p[]={s,s->callbacks,s->finish,s->finish_io,s->hs,s->hus,s->callbacks->engine,
  s->callbacks->capture,s->callbacks->publication,s->finish_io->callback,s->callbacks->aux};
 const size_t n[]={sizeof *s,sizeof *s->callbacks,sizeof *s->finish,sizeof *s->finish_io,sizeof *s->hs,sizeof *s->hus,sizeof *s->callbacks->engine,
  sizeof *s->callbacks->capture,sizeof *s->callbacks->publication,sizeof *s->finish_io->callback,sizeof *s->callbacks->aux};
 for(unsigned i=0;i<11;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 return true;
}
static C3_SCHED_RT bool guard(void *context)
{
 c3_sched_runtime_native_t *s=context;
 if(!s||s->uncertain||!s->callbacks||!s->callbacks->engine||!s->callbacks->clock||!s->verify_context)return false;
 if(s->initialized) {
  bool ready=s->disarming
   ?(!xPortInIsrContext()&&c3_sched_rt_clock_excluded_ready(s->callbacks->clock))
   :c3_sched_rt_clock_irq_ready(s->callbacks->clock);
  if(!ready)return false;
 }
 return s->verify_context(s->context);
}
static C3_SCHED_RT bool deliver(void *context,c3_sched_dispatch_t *d,const c3_sched_engine_t *e,c3_sched_dispatch_ticket_t t)
{c3_sched_runtime_native_t *s=context;return c3_sched_entry_native_transfer_irq(d,e,t,s->callbacks->clock);}
static C3_SCHED_RT bool publish(void *context)
{c3_sched_runtime_native_t *s=context;return c3_sched_publication_sync(s->callbacks->publication,s->callbacks->engine,s->callbacks->publisher)&&
 c3_sched_aux_sync(s->callbacks->aux,s->callbacks->engine,s->callbacks->aux_publisher);}
static C3_SCHED_RT c3_sched_kick_result_t kick(void *context,c3_sched_dispatch_t *d,c3_sched_engine_t *e,c3_sched_dispatch_ticket_t t,uint32_t serial)
{c3_sched_runtime_native_t *s=context;return c3_sched_kick_native_service(d,e,t,serial,s->callbacks->clock,s->finish,s->finish_io);}
bool c3_sched_runtime_native_prepare(c3_sched_runtime_native_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->initialized||s->armed||s->disarming||s->runtime.initialized||
    !c3_sched_engine_native_bind(s->callbacks,&s->driver))return false;
 c3_sched_runtime_driver_t d={.context=s,.guard=guard,.deliver=deliver,.publish=publish,.kick=kick,
  .callbacks=s->driver,.hs=s->hs,.hus=s->hus,.prog_delay=s->prog_delay};
 if(!c3_sched_runtime_init(&s->runtime,s->callbacks->engine,&d)){s->uncertain=true;return false;}
 s->initialized=true;return true;
}
static C3_SCHED_RT void fail(c3_sched_runtime_native_t *s)
{
 s->uncertain=true;s->runtime.uncertain=true;s->runtime.dispatch.uncertain=true;
 s->callbacks->engine->fault=true;s->callbacks->engine->hs_owner.uncertain=true;s->callbacks->engine->hus_owner.uncertain=true;
}
static C3_SCHED_RT __attribute__((noreturn)) void runtime_native_stop(c3_sched_runtime_native_t *s)
{
 if(s)fail(s);
 __builtin_trap();
}
C3_SCHED_RT c3_sched_runtime_result_t c3_sched_runtime_native_run(c3_sched_runtime_native_t *s,unsigned budget)
{
 if(!params_links(s)||!s->initialized||!s->armed||s->disarming||active!=s||!c3_sched_rt_clock_irq_ready(s->callbacks->clock))return C3_RUNTIME_REFUSED;
 c3_sched_runtime_result_t r=c3_sched_runtime_run(&s->runtime,budget);
 if(r==C3_RUNTIME_UNCONFIRMED)fail(s);
 return r;
}
static C3_SCHED_RT void entry(uint8_t bits,c3_sched_finish_kind_t finish)
{
 c3_sched_runtime_native_t *s=active;
 if(!s||!params_links(s))runtime_native_stop(NULL);
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 if(!s->initialized||!s->armed||s->disarming||!guard(s))runtime_native_stop(s);
 if(finish) {
  if(s->runtime.busy)runtime_native_stop(s);
  unsigned obs_token=0;
  if(s->finish_observer_begin)obs_token=s->finish_observer_begin(s->finish_observer_context,finish);
  c3_sched_finish_result_t r=c3_sched_finish_native_run(s->finish,s->callbacks->engine,finish,s->finish_io);
  if(r==C3_FINISH_REFUSED||r==C3_FINISH_UNCONFIRMED)runtime_native_stop(s);
  if(s->finish_observer_end)s->finish_observer_end(s->finish_observer_context,finish,obs_token,r);
 }
 if(bits&&!c3_sched_dispatch_post(&s->runtime.dispatch,s->callbacks->engine,s->runtime.ticket,bits))runtime_native_stop(s);
 if(!s->runtime.busy && (bits || s->runtime.dispatch.pending || s->runtime.dispatch.rearm ||
    s->runtime.dispatch.kick_pending || s->callbacks->engine->bridge.calendar.cancel_count ||
    c3_sched_entry_native_has_pending())) {
  for(unsigned pass=0;pass<32u;pass++) {
   c3_sched_runtime_result_t r=c3_sched_runtime_native_run(s,3);
   if(r==C3_RUNTIME_REFUSED||r==C3_RUNTIME_UNCONFIRMED)runtime_native_stop(s);
   if(r!=C3_RUNTIME_PROGRESS)break;
   if(!s->runtime.dispatch.pending&&!s->runtime.dispatch.rearm)break;
   if(!(s->runtime.result.attempted&~s->runtime.result.blocked))break;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
}
static C3_SCHED_RT void hs(void){entry(C3_DISPATCH_HS,0);}
static C3_SCHED_RT void hus(void){entry(C3_DISPATCH_HUS,0);}
static C3_SCHED_RT void sw(void){entry(C3_DISPATCH_SW,0);}
static C3_SCHED_RT void end(void){entry(0,C3_FINISH_END);}
static C3_SCHED_RT void skip(void){entry(0,C3_FINISH_SKIP);}
C3_SCHED_RT bool c3_sched_runtime_native_finish_dispatch(c3_sched_finish_kind_t kind)
{
 extern uintptr_t *r_ip_funcs_p;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 c3_sched_runtime_native_t *s=active;
 const volatile uintptr_t *table=*(uintptr_t *volatile *)&r_ip_funcs_p;
 bool ok=false;
 if(s&&params_links(s)&&s->initialized&&s->armed&&!s->disarming&&guard(s)&&table) {
  if(kind==C3_FINISH_END && table[0x6c0u/sizeof(uintptr_t)]==(uintptr_t)end) {
   end();ok=true;
  } else if(kind==C3_FINISH_SKIP && table[0x6d0u/sizeof(uintptr_t)]==(uintptr_t)skip) {
   skip();ok=true;
  }
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 return ok;
}
C3_SCHED_RT bool c3_sched_runtime_native_reconcile(void)
{
 c3_sched_runtime_native_t *s=active;
 if(!s||!params(s)||!s->initialized||!s->armed||s->disarming||!guard(s)||s->runtime.busy||
    s->finish->busy)return false;
 c3_sched_program_capture_image_t *image=&s->finish->image;
 for(unsigned i=0;i<=16u;i++) {
  if(!c3_sched_program_capture_native_read(s->finish_io->capture,image)||
     !c3_sched_engine_program_matches(s->callbacks->engine,&image->software))break;
  const unsigned count=image->software.raw[258];
  if(!count)return c3_sched_program_capture_native_idle(s->finish_io->capture);
  const unsigned slot=image->software.raw[256];
  uint16_t control;
  if(i==16u||!c3_sched_program_capture_control(image,slot,&control))break;
  const unsigned state=(control>>3)&7u;
  c3_sched_finish_kind_t kind;
  if(state==6u)kind=C3_FINISH_SKIP;
  else if(state>=3u&&state<=5u)kind=C3_FINISH_END;
  else break;
  const c3_sched_finish_result_t result=c3_sched_finish_native_run(
      s->finish,s->callbacks->engine,kind,s->finish_io);
  if((result!=C3_FINISH_RETIRED&&result!=C3_FINISH_SCAN_DONE)||
     image->software.raw[258]>=count)break;
 }
 fail(s);
 return false;
}
bool c3_sched_runtime_native_targets(c3_sched_runtime_native_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!range(out,sizeof *out)||overlap(out,sizeof *out,&active,sizeof active))return false;
 *out=(c3_sched_runtime_native_targets_t){.dispatch={(uint32_t)(uintptr_t)hs,(uint32_t)(uintptr_t)hus,(uint32_t)(uintptr_t)sw},
  .end=(uint32_t)(uintptr_t)end,.skip=(uint32_t)(uintptr_t)skip};return true;
}
bool c3_sched_runtime_native_arm(c3_sched_runtime_native_t *s,c3_sched_runtime_native_targets_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||!s->initialized||s->armed||s->disarming||s->retired||active||
    !range(out,sizeof *out)||overlap(s,sizeof *s,out,sizeof *out)||
    overlap(out,sizeof *out,s->callbacks,sizeof *s->callbacks)||overlap(out,sizeof *out,s->finish,sizeof *s->finish)||
    overlap(out,sizeof *out,s->callbacks->engine,sizeof *s->callbacks->engine)||
    overlap(out,sizeof *out,s->callbacks->capture,sizeof *s->callbacks->capture)||
    overlap(out,sizeof *out,s->callbacks->publication,sizeof *s->callbacks->publication)||
    overlap(out,sizeof *out,s->callbacks->aux,sizeof *s->callbacks->aux)||
    overlap(out,sizeof *out,s->finish_io,sizeof *s->finish_io)||overlap(out,sizeof *out,s->finish_io->callback,sizeof *s->finish_io->callback)||
    !s->verify_context(s->context))return false;
 c3_sched_clock_binding_t clock;
 if(!c3_sched_rt_clock_native_bind(s->callbacks->clock,&clock)||!c3_sched_entry_native_arm(s->runtime.ticket))return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);s->armed=true;active=s;
 __asm__ volatile("fence rw,rw":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);
 return c3_sched_runtime_native_targets(out);
}
bool c3_sched_runtime_native_disarm(c3_sched_runtime_native_t *s,
 const c3_sched_timer_quiescence_t *hs_evidence,const c3_sched_timer_quiescence_t *hus_evidence)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||!s->initialized||!s->armed||s->disarming||s->retired||active!=s||
    !c3_sched_init_entry_empty(s->callbacks->engine))return false;
 s->disarming=true;
 bool paused=c3_sched_runtime_pause(&s->runtime,hs_evidence,hus_evidence);
 s->disarming=false;
 if(!paused)return false;
 if(!c3_sched_entry_native_disarm(s->runtime.ticket)) {
  /* A refused mailbox disarm preserves its state. Undo only our pause. */
  s->runtime.paused=false;
  return false;
 }
 active=NULL;
 s->armed=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}

#else
bool c3_sched_runtime_native_prepare(c3_sched_runtime_native_t *s){(void)s;return false;}
bool c3_sched_runtime_native_targets(c3_sched_runtime_native_targets_t *out){(void)out;return false;}
bool c3_sched_runtime_native_arm(c3_sched_runtime_native_t *s,c3_sched_runtime_native_targets_t *out)
{(void)s;(void)out;return false;}
C3_SCHED_RT c3_sched_runtime_result_t c3_sched_runtime_native_run(c3_sched_runtime_native_t *s,unsigned budget)
{(void)s;(void)budget;return C3_RUNTIME_REFUSED;}
bool c3_sched_runtime_native_disarm(c3_sched_runtime_native_t *s,
 const c3_sched_timer_quiescence_t *hs,const c3_sched_timer_quiescence_t *hus)
{(void)s;(void)hs;(void)hus;return false;}
#endif
