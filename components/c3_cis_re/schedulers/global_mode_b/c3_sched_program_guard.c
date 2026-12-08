#include "c3_sched_program_guard.h"
#include "c3_sched_init_entry.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT uint16_t half(const uint8_t *p)
{return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));}
C3_SCHED_RT bool c3_sched_program_guard_publication(const uint8_t d[32],
 const c3_sched_program_capture_image_t *before,const c3_sched_program_capture_image_t *after)
{
 if(!d||!before||!after||!word(d)||(word(d)&1u)||word(d+4)>0x0fffffffu||word(d+8)>=625)return false;
 c3_sched_program_observation_t o;
 if(!c3_sched_program_observe_publish(&before->software,&after->software,&o)||o.change!=C3_PROGRAM_OBS_ONE||
    o.entry.callback_raw!=word(d)||o.entry.coarse_raw!=word(d+4)||o.entry.token_raw!=word(d+16))return false;
 const uint8_t *p=after->hardware+16u*o.slot;
 return half(p+2)==(uint16_t)word(d+4)&&half(p+4)==(uint16_t)(word(d+4)>>16)&&
  half(p+6)==624u-word(d+8)&&half(p+8)==(uint16_t)((0x400u+90u*d[24])>>1);
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PROGRAM_GUARD
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned programmer ABI width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Pinned ECO3 programmer");
static DRAM_ATTR c3_sched_program_guard_t *active;
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{
 if(!(((uintptr_t)a|(uintptr_t)b)&3u)) {
  const uint32_t *wa=a,*wb=b;size_t words=n/4u,tail=n&3u;
  for(size_t i=0;i<words;i++)if(wa[i]!=wb[i])return false;
  const uint8_t *xa=(const uint8_t *)a+(n-tail),*xb=(const uint8_t *)b+(n-tail);
  for(size_t i=0;i<tail;i++)if(xa[i]!=xb[i])return false;
  return true;
 }
 const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;
}
static C3_SCHED_RT void copy(void *to,const void *from,size_t n)
{
 if(!(((uintptr_t)to|(uintptr_t)from)&3u)) {
  uint32_t *wx=to;const volatile uint32_t *wy=from;size_t words=n/4u,tail=n&3u;
  for(size_t i=0;i<words;i++)wx[i]=wy[i];
  uint8_t *x=(uint8_t *)to+(n-tail);const volatile uint8_t *y=(const volatile uint8_t *)from+(n-tail);
  for(size_t i=0;i<tail;i++)x[i]=y[i];
  return;
 }
 uint8_t *x=to;const volatile uint8_t *y=from;for(size_t i=0;i<n;i++)x[i]=y[i];
}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT bool params(const c3_sched_program_guard_t *s)
{
 return range(s,sizeof *s)&&!((uintptr_t)s&3u)&&!s->uncertain&&range(s->engine,sizeof *s->engine)&&
  range(s->capture,sizeof *s->capture)&&!overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&
  !overlap(s,sizeof *s,s->capture,sizeof *s->capture)&&s->capture->bound&&!s->capture->uncertain&&
  s->capture->binding.engine==s->engine;
}
static C3_SCHED_RT void fault(c3_sched_program_guard_t *s)
{s->uncertain=true;s->busy=false;s->engine->fault=true;s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;}
static C3_SCHED_RT uintptr_t options(void)
{
 register uintptr_t a0 __asm__("a0");
 __asm__ volatile("call r_sdk_config_get_opts":"=r"(a0)::"ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");return a0;
}
static C3_SCHED_RT uintptr_t map(uint32_t offset)
{
 register uintptr_t a0 __asm__("a0")=offset;
 __asm__ volatile("call r_emi_get_mem_addr_by_offset":"+r"(a0)::"ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");return a0;
}
static C3_SCHED_RT void push(void *descriptor)
{
 c3_sched_program_guard_t *s=active;
 if(!s||!params(s))return;
 if(!s->bound||!s->armed||s->busy||s->observed||s->pushes==UINT32_MAX||!range(descriptor,32)||((uintptr_t)descriptor&3u)||
    !c3_sched_rt_clock_irq_ready(&s->capture->binding.clock)||!s->engine->dispatch_busy||
    overlap(descriptor,32,s,sizeof *s)||overlap(descriptor,32,s->engine,sizeof *s->engine)||
    overlap(descriptor,32,s->capture,sizeof *s->capture)){fault(s);return;}
 s->busy=true;copy(s->descriptor,descriptor,32);__asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,descriptor,32);
 if(!equal(s->descriptor,s->verify,32)||!executable(word(s->descriptor))||word(s->descriptor+4)>0x0fffffffu||word(s->descriptor+8)>=625)goto failed;
 if(!c3_sched_program_capture_native_read(s->capture,&s->before)||
    !c3_sched_engine_program_matches(s->engine,&s->before.software)||s->before.software.raw[258]>=14)goto failed;
 unsigned producer=s->before.software.raw[257];
 unsigned state=(half(s->before.hardware+16*producer)>>3)&7u;
 if(state==1||state==2||state==7||word(s->before.software.raw+16*((producer+15u)&15u))==word(s->descriptor+4))goto failed;
 uintptr_t getter;__asm__ volatile("la %0,r_sdk_config_get_opts":"=r"(getter));
 uintptr_t plf=s->capture->binding.plf;
 if(*(volatile const uint32_t *)(plf+56)!=getter||!executable(getter))goto failed;
 uintptr_t opts=options();if(!range((void *)opts,14))goto failed;
 unsigned count=*(volatile const uint8_t *)(opts+13),id=s->descriptor[24];
 if(!count||count>10||id>=count)goto failed;
 s->backing=map(0x400u+90u*id);
 if(!range((void *)s->backing,90)||(s->backing&1u)||overlap((void *)s->backing,90,s,sizeof *s)||
    overlap((void *)s->backing,90,s->engine,sizeof *s->engine)||overlap((void *)s->backing,90,s->capture,sizeof *s->capture))goto failed;
 for(unsigned i=0;i<16;i++)if(s->engine->programmer.slots[i].used&&s->engine->programmer.slots[i].backing==s->backing)goto failed;
 copy(s->verify,descriptor,32);if(!equal(s->descriptor,s->verify,32)||!c3_sched_rt_clock_irq_ready(&s->capture->binding.clock))goto failed;
 register uintptr_t a0 __asm__("a0")=(uintptr_t)descriptor;
 /* Pinned rev3 ROM ELF __call_r_sch_prog_push=40001540, a jump to
  * 40030df6. A normal symbol call is redirected by this project's existing
  * GNU --wrap and would reenter the diagnostic programmer wrapper. Call the
  * independently evidenced ROM entry directly; it still uses the installed
  * native BLE packer. This constant is NOT generalized to another chip/ROM. */
 register uintptr_t entry __asm__("s1")=0x40001540u;
 __asm__ volatile("jalr ra,0(%1)":"+r"(a0):"r"(entry):"ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 if(!s->busy||!s->armed||s->uncertain||!c3_sched_program_capture_native_read(s->capture,&s->after)||
    !c3_sched_program_guard_publication(s->descriptor,&s->before,&s->after))goto failed;
 s->observed=true;s->pushes++;s->busy=false;return;
 failed:fault(s);
}
C3_SCHED_RT bool c3_sched_program_guard_is_target(uintptr_t target)
{return target==(uintptr_t)push;}
C3_SCHED_RT c3_sched_guard_push_result_t c3_sched_program_guard_submit(void *descriptor)
{
 c3_sched_program_guard_t *s=active;
 if(!s)return C3_SCHED_PUSH_UNBOUND;
 if(!params(s)||!s->bound||!s->armed||s->busy||s->observed)
  return C3_SCHED_PUSH_REFUSED;
 push(descriptor);
 return active==s&&s->observed&&!s->uncertain?
  C3_SCHED_PUSH_CONFIRMED:C3_SCHED_PUSH_REFUSED;
}
bool c3_sched_program_guard_native_bind(c3_sched_program_guard_t *s,uint32_t *target)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!params(s)||s->bound||s->armed||s->busy||s->retired||active||!range(target,4)||((uintptr_t)target&3u)||overlap(target,4,&active,sizeof active)||
    overlap(target,4,s,sizeof *s)||overlap(target,4,s->engine,sizeof *s->engine)||overlap(target,4,s->capture,sizeof *s->capture))return false;
 c3_sched_clock_binding_t clock;
 if(!c3_sched_rt_clock_native_bind(&s->capture->binding.clock,&clock))return false;
 active=s;s->bound=true;*target=(uint32_t)(uintptr_t)push;return true;
}
bool c3_sched_program_guard_native_release(c3_sched_program_guard_t *s)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !params(s)||active!=s||!s->bound||s->armed||s->busy||s->retired||
    !c3_sched_init_entry_empty(s->engine))return false;
 active=NULL;
 s->bound=false;
 s->retired=true;
 __asm__ volatile("fence rw,rw":::"memory");
 return true;
}
bool c3_sched_program_guard_native_target(uint32_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!range(out,4)||((uintptr_t)out&3u)||overlap(out,4,&active,sizeof active))return false;
 *out=(uint32_t)(uintptr_t)push;return true;
}
C3_SCHED_RT bool c3_sched_program_guard_native_source(void *context,const c3_sched_callback_request_t *r,bool after,
 const c3_sched_program_capture_image_t *image,uintptr_t *backing)
{
 c3_sched_program_guard_t *s=context;
 if(!params(s)||!s->bound||active!=s||s->busy||!range(r,sizeof *r)||!range(image,sizeof *image)||!range(backing,sizeof *backing)||
    overlap(backing,sizeof *backing,s,sizeof *s)||overlap(backing,sizeof *backing,s->engine,sizeof *s->engine)||
    overlap(backing,sizeof *backing,s->capture,sizeof *s->capture)||overlap(backing,sizeof *backing,r,sizeof *r)||
    overlap(backing,sizeof *backing,image,sizeof *image)||
    !c3_sched_rt_clock_irq_ready(&s->capture->binding.clock)||r->domain!=C3_NATIVE_CALLBACK_START)return false;
 if(!after) {
  if(s->armed||!range((void *)r->argument_raw,36))return false;
  copy(s->before.software.raw,(void *)r->argument_raw,36);__asm__ volatile("fence iorw,iorw":::"memory");copy(s->verify,(void *)r->argument_raw,36);
  if(!equal(s->before.software.raw,s->verify,36))return false;
  if(!c3_sched_callback_owner_matches(s->engine,s->capture->binding.clock.hs_epoch,s->capture->binding.clock.hus_epoch,r,s->verify,36))return false;
  s->request=*r;s->observed=false;s->backing=0;s->armed=true;*backing=0;return true;
 }
 if(!s->armed||r->key.id!=s->request.key.id||r->key.generation!=s->request.key.generation||
    r->target_raw!=s->request.target_raw||r->argument_raw!=s->request.argument_raw)return false;
 if(s->observed&&!equal(&s->after.software,&image->software,sizeof image->software)){fault(s);return false;}
 *backing=s->observed?s->backing:0;s->armed=false;return true;
}
#else
C3_SCHED_RT bool c3_sched_program_guard_is_target(uintptr_t target){(void)target;return false;}
C3_SCHED_RT c3_sched_guard_push_result_t c3_sched_program_guard_submit(void *descriptor)
{(void)descriptor;return C3_SCHED_PUSH_UNBOUND;}
bool c3_sched_program_guard_native_release(c3_sched_program_guard_t *s){(void)s;return false;}
bool c3_sched_program_guard_native_bind(c3_sched_program_guard_t *s,uint32_t *target){(void)s;(void)target;return false;}
bool c3_sched_program_guard_native_target(uint32_t *out){(void)out;return false;}
C3_SCHED_RT bool c3_sched_program_guard_native_source(void *s,const c3_sched_callback_request_t *r,bool after,
 const c3_sched_program_capture_image_t *image,uintptr_t *backing)
{(void)s;(void)r;(void)after;(void)image;(void)backing;return false;}
#endif
