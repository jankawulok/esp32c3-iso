#include "c3_sched_kick.h"
#include "c3_sched_rt.h"
C3_SCHED_RT c3_sched_kick_result_t c3_sched_kick_observation(uint32_t a,uint32_t b)
{
 if(a>255u||b>255u||a!=b)return C3_SCHED_KICK_UNCERTAIN;
 return a?C3_SCHED_KICK_SKIP_PENDING:C3_SCHED_KICK_COMPLETED;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_KICK
#include "sdkconfig.h"
#include "esp_memory_utils.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 register width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Kick getter requires pinned ECO3+");
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool ready(const c3_sched_dispatch_t *d,const c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,uint32_t serial,const c3_sched_rt_clock_t *clock)
{
 if(!range(d,sizeof *d)||!range(e,sizeof *e)||!c3_sched_rt_clock_irq_ready(clock)||
    overlap(d,sizeof *d,e,sizeof *e)||overlap(clock,sizeof *clock,e,sizeof *e)||
    overlap(clock,sizeof *clock,d,sizeof *d)||clock->hs_owner!=&e->hs_owner||clock->hus_owner!=&e->hus_owner||
    clock->hs_epoch!=t.hs_epoch||clock->hus_epoch!=t.hus_epoch||
    !c3_sched_dispatch_start_pending_matches(d,e,t,serial))return false;
 uintptr_t getter;__asm__ volatile("la %0,ble_evt_kick_delay_get":"=r"(getter));
 return !(getter&1u)&&esp_ptr_in_iram((void *)getter);
}
static C3_SCHED_RT uint32_t get(void)
{
 register uint32_t a0 __asm__("a0");
 /* Archive getter consumes no input and returns lbu in a0. No native prototype. */
 __asm__ volatile("call ble_evt_kick_delay_get":"=r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return a0;
}
static C3_SCHED_RT c3_sched_kick_result_t unknown(c3_sched_dispatch_t *d,c3_sched_engine_t *e)
{
 d->uncertain=true;e->fault=true;e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;
 return C3_SCHED_KICK_UNCERTAIN;
}
C3_SCHED_RT c3_sched_kick_result_t c3_sched_kick_native_poll(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,uint32_t serial,const c3_sched_rt_clock_t *clock)
{
 if(!ready(d,e,t,serial,clock))return C3_SCHED_KICK_REFUSED;
 uint32_t a=get();__asm__ volatile("fence rw,rw":::"memory");uint32_t b=get();
 if(!ready(d,e,t,serial,clock))return unknown(d,e);
 c3_sched_kick_result_t observed=c3_sched_kick_observation(a,b);
 if(observed==C3_SCHED_KICK_UNCERTAIN)return unknown(d,e);
 if(observed==C3_SCHED_KICK_SKIP_PENDING)return observed;
 return c3_sched_dispatch_start_complete(d,e,t,serial)?C3_SCHED_KICK_COMPLETED:unknown(d,e);
}
#else
C3_SCHED_RT c3_sched_kick_result_t c3_sched_kick_native_poll(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,uint32_t serial,const c3_sched_rt_clock_t *clock)
{(void)d;(void)e;(void)t;(void)serial;(void)clock;return C3_SCHED_KICK_REFUSED;}
#endif

#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_KICK && C3_CIS_RE_SCHED_PROGRAM_FINISH
C3_SCHED_RT c3_sched_kick_result_t c3_sched_kick_native_service(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,uint32_t serial,const c3_sched_rt_clock_t *clock,
 c3_sched_finish_t *s,const c3_sched_finish_native_io_t *io)
{
 if(!ready(d,e,t,serial,clock)||!range(s,sizeof *s)||!c3_sched_finish_native_ready(io,e)||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(s,sizeof *s,clock,sizeof *clock)||
    overlap(s,sizeof *s,io,sizeof *io)||overlap(s,sizeof *s,io->capture,sizeof *io->capture)||
    overlap(s,sizeof *s,io->callback,sizeof *io->callback)||overlap(d,sizeof *d,io,sizeof *io)||
    overlap(d,sizeof *d,io->capture,sizeof *io->capture)||overlap(d,sizeof *d,io->callback,sizeof *io->callback)||
    s->busy||s->uncertain||s->frame.pending_retirement)return C3_SCHED_KICK_REFUSED;
 c3_sched_kick_result_t polled=c3_sched_kick_native_poll(d,e,t,serial,clock);
 if(polled!=C3_SCHED_KICK_SKIP_PENDING)return polled;
 if(!c3_sched_program_capture_native_read(io->capture,&s->image)||
    !c3_sched_engine_program_matches(e,&s->image.software)||!s->image.software.raw[258])return unknown(d,e);
 bool late=false;
 for(unsigned i=0;i<16;i++)if(s->image.software.raw[16*i+12]) {
  uint16_t control;if(!c3_sched_program_capture_control(&s->image,i,&control))return unknown(d,e);
  if(((control>>3)&7u)==6)late=true;
 }
 uintptr_t setter;__asm__ volatile("la %0,ble_evt_kick_delay_update":"=r"(setter));
 if(!late||!esp_ptr_in_iram((void *)setter)||!ready(d,e,t,serial,clock))return unknown(d,e);
 register uint32_t a0 __asm__("a0")=0;
 __asm__ volatile("call ble_evt_kick_delay_update":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 c3_sched_finish_result_t done=c3_sched_finish_native_run(s,e,C3_FINISH_SKIP,io);
 if(done==C3_FINISH_REFUSED||done==C3_FINISH_UNCONFIRMED)return unknown(d,e);
 return c3_sched_kick_native_poll(d,e,t,serial,clock);
}
#else
C3_SCHED_RT c3_sched_kick_result_t c3_sched_kick_native_service(c3_sched_dispatch_t *d,c3_sched_engine_t *e,
 c3_sched_dispatch_ticket_t t,uint32_t serial,const c3_sched_rt_clock_t *clock,
 c3_sched_finish_t *s,const c3_sched_finish_native_io_t *io)
{(void)d;(void)e;(void)t;(void)serial;(void)clock;(void)s;(void)io;return C3_SCHED_KICK_REFUSED;}
#endif
