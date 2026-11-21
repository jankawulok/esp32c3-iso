#include "c3_sched_program_capture.h"
#include "c3_sched_program_finish.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool equal(const void *a,const void *b,size_t n)
{const uint8_t *x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return false;return true;}
static C3_SCHED_RT bool geometry(const c3_sched_program_snapshot_t *s)
{c3_sched_program_observation_t o;return c3_sched_program_observe_publish(s,s,&o)&&o.change==C3_PROGRAM_OBS_NONE;}
C3_SCHED_RT bool c3_sched_program_capture_stable(const c3_sched_program_capture_image_t *a,
 const c3_sched_program_capture_image_t *b,c3_sched_program_capture_image_t *out)
{
 if(!a||!b||!out||overlap(a,sizeof *a,out,sizeof *out)||overlap(b,sizeof *b,out,sizeof *out)||
    !geometry(&a->software)||!equal(a->software.raw,b->software.raw,sizeof a->software.raw)||
    !equal(a->hardware,b->hardware,sizeof a->hardware))return false;
 *out=*a;return true;
}
C3_SCHED_RT bool c3_sched_program_capture_control(const c3_sched_program_capture_image_t *image,
 unsigned slot,uint16_t *out)
{
 if(!image||!out||slot>=16||overlap(image,sizeof *image,out,sizeof *out)||
    !geometry(&image->software)||image->software.raw[16*slot+12]!=1)return false;
 const uint8_t *p=image->hardware+16*slot;*out=(uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));return true;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PROGRAM_CAPTURE
#include "sdkconfig.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 raw register width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Queue capture requires ECO3+");
extern uintptr_t *r_plf_funcs_p;
extern uint8_t sch_prog_env[];
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((void *)(a+n-1));}
static C3_SCHED_RT bool aligned(const void *p,size_t n)
{return !((uintptr_t)p&3u)&&range(p,n);}
static C3_SCHED_RT bool executable(uintptr_t p)
{return p&&!(p&1u)&&(esp_ptr_in_iram((void *)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static C3_SCHED_RT uintptr_t map(void)
{
 register uintptr_t a0 __asm__("a0")=0;
 __asm__ volatile("call r_emi_get_mem_addr_by_offset":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return a0;
}
static C3_SCHED_RT bool binding(const c3_sched_program_capture_binding_t *b)
{
 if(!aligned(b,sizeof *b)||!aligned(b->engine,sizeof *b->engine)||
    !aligned((void *)b->plf,192)||b->plf!=(uintptr_t)r_plf_funcs_p||
    !aligned(sch_prog_env,259)||!range((void *)b->hardware,256)||(b->hardware&1u)||
    b->clock.hs_owner!=&b->engine->hs_owner||b->clock.hus_owner!=&b->engine->hus_owner)return false;
 uintptr_t mapper;__asm__ volatile("la %0,r_emi_get_mem_addr_by_offset":"=r"(mapper));
 return executable(mapper)&&*(volatile const uint32_t *)(b->plf+188)==mapper;
}
static C3_SCHED_RT bool outside(const c3_sched_program_capture_binding_t *b,const void *p,size_t n)
{
 return range(p,n)&&!overlap(p,n,b->engine,sizeof *b->engine)&&!overlap(p,n,(void *)b->plf,192)&&
  !overlap(p,n,(void *)b->hardware,256)&&!overlap(p,n,sch_prog_env,259)&&
  !overlap(p,n,(void *)b->clock.modules,0x2e0)&&!overlap(p,n,(void *)b->clock.osi,28)&&
  !overlap(p,n,&r_plf_funcs_p,sizeof r_plf_funcs_p);
}
uintptr_t c3_sched_program_capture_native_mapping(void)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    (RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED)return 0;
 const uintptr_t plf=(uintptr_t)*(uintptr_t *volatile *)&r_plf_funcs_p;
 uintptr_t mapper;
 __asm__ volatile("la %0,r_emi_get_mem_addr_by_offset":"=r"(mapper));
 if(!aligned((void *)plf,192)||!executable(mapper)||
    *(const volatile uint32_t *)(plf+188)!=mapper)return 0;
 const uintptr_t hardware=map();
 if(!range((void *)hardware,256)||(hardware&1u)||
    (uintptr_t)*(uintptr_t *volatile *)&r_plf_funcs_p!=plf||
    *(const volatile uint32_t *)(plf+188)!=mapper||
    (RV_READ_CSR(mstatus)&MSTATUS_MIE))return 0;
 return hardware;
}

bool c3_sched_program_capture_native_prepare(c3_sched_program_capture_t *s,const c3_sched_engine_t *e,
 const c3_sched_rt_clock_t *clock,void *context,
 bool (*verify_context)(void *,const c3_sched_program_capture_binding_t *))
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!aligned(s,sizeof *s)||s->bound||s->busy||s->uncertain||
    !aligned(e,sizeof *e)||!aligned(clock,sizeof *clock)||!executable((uintptr_t)verify_context)||
    overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,clock,sizeof *clock)||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||
    !c3_sched_engine_valid(e)||e->fault||e->dispatch_busy)return false;
 c3_sched_clock_binding_t checked;
 if(!c3_sched_rt_clock_native_bind(clock,&checked))return false;
 c3_sched_program_capture_binding_t b={.engine=e,.clock=*clock,.plf=(uintptr_t)r_plf_funcs_p};
 b.hardware=c3_sched_program_capture_native_mapping();
 if(!binding(&b)||!outside(&b,s,sizeof *s)||!c3_sched_rt_clock_native_bind(clock,&checked))return false;
 s->binding=b;s->context=context;s->verify_context=verify_context;s->bound=true;return true;
}
static C3_SCHED_RT void copy(void *to,uintptr_t from,size_t n)
{uint8_t *out=to;for(size_t i=0;i<n;i++)out[i]=*(volatile const uint8_t *)(from+i);}
static C3_SCHED_RT bool capture_context_ready(const c3_sched_rt_clock_t *clock,bool excluded_task)
{
 if(excluded_task)
  return !xPortInIsrContext()&&c3_sched_rt_clock_excluded_ready(clock);
 return c3_sched_rt_clock_irq_ready(clock);
}

static C3_SCHED_RT bool read(c3_sched_program_capture_t *s,bool excluded_task)
{
 if(!aligned(s,sizeof *s)||!s->bound||s->busy||s->uncertain||s->captures==UINT32_MAX||
    !executable((uintptr_t)s->verify_context)||!capture_context_ready(&s->binding.clock,excluded_task))return false;
 if(!binding(&s->binding)||!outside(&s->binding,s,sizeof *s)){s->uncertain=true;return false;}
 /* No full capture on the ISR stack. Binding/gate copies exclude redirection
  * by an accidentally mutating verifier; snapshots remain in fixed storage. */
 c3_sched_program_capture_binding_t saved=s->binding;
 bool (*verify_context)(void *,const c3_sched_program_capture_binding_t *)=s->verify_context;
 void *context=s->context;uint32_t captures=s->captures;s->busy=true;
 bool ok=verify_context(context,&saved);
 bool intact=s->busy&&!s->uncertain&&s->captures==captures&&s->context==context&&s->verify_context==verify_context&&
  equal(&saved,&s->binding,sizeof saved)&&binding(&saved)&&capture_context_ready(&saved.clock,excluded_task);
 if(!ok||!intact)goto failed;
 if(map()!=saved.hardware)goto failed;
 copy(s->image.software.raw,(uintptr_t)sch_prog_env,259);copy(s->image.hardware,saved.hardware,256);
 __asm__ volatile("fence iorw,iorw":::"memory");
 copy(s->verify.software.raw,(uintptr_t)sch_prog_env,259);copy(s->verify.hardware,saved.hardware,256);
 ok=geometry(&s->image.software)&&equal(s->image.software.raw,s->verify.software.raw,259)&&
  equal(s->image.hardware,s->verify.hardware,256);
 intact=verify_context(context,&saved)&&s->busy&&!s->uncertain&&s->captures==captures&&
  s->context==context&&s->verify_context==verify_context&&equal(&saved,&s->binding,sizeof saved)&&
  binding(&saved)&&capture_context_ready(&saved.clock,excluded_task)&&map()==saved.hardware;
 if(!intact)goto failed;
 s->busy=false;if(!ok)return false;s->captures++;return true;
 failed:s->uncertain=true;s->busy=false;return false;
}
static C3_SCHED_RT bool output(c3_sched_program_capture_t *s,const void *out,size_t n)
{return aligned(s,sizeof *s)&&s->bound&&!overlap(out,n,s,sizeof *s)&&outside(&s->binding,out,n);}
C3_SCHED_RT bool c3_sched_program_capture_native_read(c3_sched_program_capture_t *s,c3_sched_program_capture_image_t *out)
{if(!output(s,out,sizeof *out)||!read(s,false))return false;*out=s->image;return true;}
C3_SCHED_RT bool c3_sched_program_capture_native_frame(void *context,c3_sched_program_snapshot_t *out,bool *exclusive)
{
 c3_sched_program_capture_t *s=context;
 if(!output(s,out,sizeof *out)||!output(s,exclusive,sizeof *exclusive)||
    overlap(out,sizeof *out,exclusive,sizeof *exclusive)||!read(s,false))return false;
 *out=s->image.software;*exclusive=true;return true;
}
#else
uintptr_t c3_sched_program_capture_native_mapping(void){return 0;}
bool c3_sched_program_capture_native_prepare(c3_sched_program_capture_t *s,const c3_sched_engine_t *e,
 const c3_sched_rt_clock_t *clock,void *context,bool (*verify_context)(void *,const c3_sched_program_capture_binding_t *))
{(void)s;(void)e;(void)clock;(void)context;(void)verify_context;return false;}
C3_SCHED_RT bool c3_sched_program_capture_native_read(c3_sched_program_capture_t *s,c3_sched_program_capture_image_t *out)
{(void)s;(void)out;return false;}
C3_SCHED_RT bool c3_sched_program_capture_native_frame(void *context,c3_sched_program_snapshot_t *out,bool *exclusive)
{(void)context;(void)out;(void)exclusive;return false;}
#endif

#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_PROGRAM_FINISH
C3_SCHED_RT bool c3_sched_program_capture_native_commit(c3_sched_program_capture_t *s,const c3_sched_finish_plan_t *p)
{
 if(!output(s,p,sizeof *p)||!c3_sched_finish_plan_valid(p)||!read(s,false)||
    !c3_sched_engine_program_matches(s->binding.engine,&s->image.software)||
    s->binding.engine->frame.live||s->binding.engine->dispatch_busy||
    !equal(&s->image.software,&p->before,sizeof p->before))return false;
 if(p->kind!=C3_FINISH_NORMALIZE) {
  uint16_t control;
  const c3_sched_frame_scope_t *f=&s->binding.engine->frame;
  if(!c3_sched_program_capture_control(&s->image,p->slot,&control)||control!=p->control||
     !(s->binding.engine->frame_claimed&(1u<<p->slot))||
     f->ticket.slot!=p->slot||f->ticket.status_raw!=p->status)return false;
 }
 s->busy=true;volatile uint8_t *q=sch_prog_env;
 /* Original native store order; only independently planned bytes can differ.
  * Never touch hardware descriptors, callbacks, tokens or opaque bytes. */
 if(p->kind==C3_FINISH_NORMALIZE)q[257]=p->after.raw[257];
 else {
  if(p->kind==C3_FINISH_SKIP)q[256]=p->after.raw[256];
  q[16*p->slot+12]=0;q[258]=p->after.raw[258];
  if(p->kind==C3_FINISH_END)q[256]=p->after.raw[256];
 }
 __asm__ volatile("fence iorw,iorw":::"memory");s->busy=false;
 if(!read(s,false)||!equal(&s->image.software,&p->after,sizeof p->after)) {s->uncertain=true;return false;}
 return true;
}
C3_SCHED_RT bool c3_sched_program_capture_native_observe_empty(c3_sched_program_capture_t *s)
{
 return read(s,true)&&!s->image.software.raw[258]&&
  c3_sched_engine_program_matches(s->binding.engine,&s->image.software);
}
C3_SCHED_RT bool c3_sched_program_capture_native_idle(c3_sched_program_capture_t *s)
{
 if(!read(s,false)||s->image.software.raw[258]||!c3_sched_engine_program_matches(s->binding.engine,&s->image.software))return false;
 uintptr_t clear;__asm__ volatile("la %0,r_rwip_prevent_sleep_clear_hack":"=r"(clear));
 if(!executable(clear)||*(volatile const uint32_t *)(s->binding.clock.modules+688)!=clear)return false;
 s->busy=true;
 register uint32_t a0 __asm__("a0")=512;
 __asm__ volatile("call r_rwip_prevent_sleep_clear_hack":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 s->busy=false;
 if(!read(s,false)||s->image.software.raw[258]||!c3_sched_engine_program_matches(s->binding.engine,&s->image.software)) {
  s->uncertain=true;return false;
 }
 return true;
}
#else
C3_SCHED_RT bool c3_sched_program_capture_native_commit(c3_sched_program_capture_t *s,const c3_sched_finish_plan_t *p)
{(void)s;(void)p;return false;}
C3_SCHED_RT bool c3_sched_program_capture_native_observe_empty(c3_sched_program_capture_t *s)
{(void)s;return false;}
C3_SCHED_RT bool c3_sched_program_capture_native_idle(c3_sched_program_capture_t *s)
{(void)s;return false;}
#endif
