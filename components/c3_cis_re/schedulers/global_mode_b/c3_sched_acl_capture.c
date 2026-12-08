#include "c3_sched_acl_capture.h"
#include "c3_sched_rt.h"
static C3_SCHED_RT bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT uint16_t half(const uint8_t *p)
{return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));}
C3_SCHED_RT bool c3_sched_acl_capture_decode(const c3_sched_acl_capture_image_t *v,
 const c3_coex_identity_t *metadata,uint32_t frame,uint32_t epoch,
 uint32_t coarse,uint32_t fine,c3_acl_timing_snapshot_t *out)
{
 if(!v||!metadata||!out||epoch<256u||epoch==UINT32_MAX||(epoch&255u)||
    overlap(out,sizeof *out,metadata,sizeof *metadata)||
    overlap(out,sizeof *out,v->environment,sizeof v->environment)||
    overlap(out,sizeof *out,v->radio,sizeof v->radio)||overlap(out,sizeof *out,&v->software,sizeof v->software)||
    overlap(out,sizeof *out,v->hardware,sizeof v->hardware))return false;
 const uint8_t *p=v->environment,*r=v->radio,*q=v->software.raw;
 c3_acl_timing_snapshot_t t={.lifecycle_epoch=epoch,.captured_coarse=coarse,.captured_fine=fine,
  .scheduled_coarse=word(p+4),.scheduled_fine=word(p+8),.duration_hus=word(p+16),
  .priority=p[22],.state_raw=p[143],.start_callback=word(p+24),.cancel_callback=word(p+32),.frame_callback=frame};
 t.identity=*metadata;c3_coex_identity_t *i=&t.identity;
 i->link_id=p[142];i->event_counter=half(p+124);i->record_id=half(r+2);i->control=half(r);
 i->phy=half(r+4);i->window=half(r+26);i->access_address=word(r+12);i->crc_init=word(r+16)&0xffffffu;
 i->consumer=q[256];i->producer=q[257];i->outstanding=q[258];
 i->queue_callback=0;i->queue_context=0;i->head_valid=0;
 if(i->consumer<16) {
  const uint8_t *head=q+16u*i->consumer;
  i->queue_callback=word(head+4);i->queue_context=word(head+8);i->head_valid=head[12];
 }
 uint8_t flags;
 if(((t.start_callback|t.cancel_callback|t.frame_callback)&1u)||
    !c3_acl_timing_classify(&t,i->link_id,&flags))return false;
 *out=t;return true;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ACL_CAPTURE
#include "sdkconfig.h"
#include "c3_acl_epoch.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 register width");
_Static_assert(CONFIG_ESP32C3_REV_MIN_FULL>=3,"Capture requires ECO3+");
extern uintptr_t *r_ip_funcs_p,*r_plf_funcs_p,lld_con_env[];
extern uint8_t *p_llm_env,sch_arb_env[],sch_prog_env[];
static C3_SCHED_RT bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((const void *)(a+n-1));}
static C3_SCHED_RT bool aligned(const void *p,size_t n)
{return !((uintptr_t)p&3u)&&range(p,n);}
static C3_SCHED_RT uint32_t load(uintptr_t p){return *(volatile const uint32_t *)p;}
static C3_SCHED_RT uintptr_t options(void)
{
 register uintptr_t a0 __asm__("a0");
 __asm__ volatile("call r_sdk_config_get_opts":"=r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return a0;
}
static C3_SCHED_RT uintptr_t map(uint32_t offset)
{
 register uintptr_t a0 __asm__("a0")=offset;
 __asm__ volatile("call r_emi_get_mem_addr_by_offset":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 return a0;
}
static C3_SCHED_RT bool routes(const c3_sched_acl_capture_binding_t *b)
{
 if(!aligned(b,sizeof *b)||!aligned(b->engine,sizeof *b->engine)||
    b->clock.hs_owner!=&b->engine->hs_owner||b->clock.hus_owner!=&b->engine->hus_owner||
    !aligned((void *)b->ip,2532)||!aligned((void *)b->plf,192)||
    (uintptr_t)r_ip_funcs_p!=b->ip||(uintptr_t)r_plf_funcs_p!=b->plf)return false;
 uintptr_t ctor,cleanup,mapper,getter;
 __asm__ volatile("la %0,__wrap_r_lld_con_start_eco":"=r"(ctor));
 __asm__ volatile("la %0,__wrap_r_lld_con_cleanup":"=r"(cleanup));
 __asm__ volatile("la %0,r_emi_get_mem_addr_by_offset":"=r"(mapper));
 __asm__ volatile("la %0,r_sdk_config_get_opts":"=r"(getter));
 return b->routes.start&&b->routes.cancel&&b->routes.frame&&
  !((b->routes.start|b->routes.cancel|b->routes.frame)&1u)&&
  load(b->ip+0x320)==cleanup&&load(b->ip+0x3b0)==ctor&&load(b->ip+0x890)==ctor&&
  load(b->ip+840)==b->routes.start&&load(b->ip+828)==b->routes.cancel&&load(b->ip+856)==b->routes.frame&&
  load(b->plf+188)==mapper&&load(b->plf+56)==getter;
}
static C3_SCHED_RT bool source(const c3_sched_acl_capture_binding_t *b)
{
 uint32_t epoch;
 if(!routes(b)||!b->count||b->count>10||b->id>=b->count||
    !c3_acl_lifetime_current(&epoch)||epoch!=b->lifetime_epoch||
    !aligned(lld_con_env,40)||!aligned(p_llm_env,12)||
    load((uintptr_t)p_llm_env+8)!=b->manager||
    !aligned((void *)b->manager,68u*b->count)||!aligned((void *)b->environment,156)||
    !range((void *)b->radio,90)||(b->radio&1u)||!range((void *)b->hardware,256)||(b->hardware&1u)||
    lld_con_env[b->id]!=b->environment||!aligned(sch_arb_env,16)||!aligned(sch_prog_env,259))return false;
 uintptr_t opts=options();
 return opts==b->options&&range((void *)opts,14)&&*(volatile const uint8_t *)(opts+13)==b->count&&
  map(0)==b->hardware&&map(0x400u+90u*b->id)==b->radio;
}
static C3_SCHED_RT void copy(uint8_t *out,uintptr_t from,size_t n)
{for(size_t i=0;i<n;i++)out[i]=*(volatile const uint8_t *)(from+i);}
static C3_SCHED_RT bool equal(const uint8_t *a,const uint8_t *b,size_t n)
{for(size_t i=0;i<n;i++)if(a[i]!=b[i])return false;return true;}
static C3_SCHED_RT bool output(const c3_sched_acl_capture_t *s,const void *out,size_t n)
{
 const c3_sched_acl_capture_binding_t *b=&s->binding;
 if(!aligned(out,n))return false;
 const void *regions[]={s,b->engine,(void *)b->ip,(void *)b->plf,(void *)b->options,(void *)b->manager,
  (void *)b->environment,(void *)b->radio,(void *)b->hardware,lld_con_env,p_llm_env,sch_arb_env,sch_prog_env,
  &r_ip_funcs_p,&r_plf_funcs_p,&p_llm_env,(void *)b->clock.modules,(void *)b->clock.osi};
 size_t sizes[]={sizeof *s,sizeof *b->engine,2532,192,14,68u*b->count,156,90,256,40,12,16,259,
  sizeof r_ip_funcs_p,sizeof r_plf_funcs_p,sizeof p_llm_env,0x2e0,28};
 for(unsigned i=0;i<sizeof sizes/sizeof sizes[0];i++)if(overlap(out,n,regions[i],sizes[i]))return false;
 return true;
}
static C3_SCHED_RT void metadata(c3_sched_acl_capture_t *s)
{
 const c3_sched_acl_capture_binding_t *b=&s->binding;
 c3_coex_identity_t *i=&s->metadata;*i=(c3_coex_identity_t){0};
 i->manager=b->manager;i->link_env=b->environment;i->record=b->radio;i->flags=7;i->count=b->count;
 for(unsigned j=0;j<10;j++)if(lld_con_env[j])i->link_mask|=(uint16_t)(1u<<j);
 for(unsigned j=0;j<b->count;j++)i->states[j]=*(volatile const uint8_t *)(b->manager+68u*j+64);
 i->arbiter_pending=load((uintptr_t)sch_arb_env);i->arbiter_active=load((uintptr_t)sch_arb_env+8);
 i->arbiter_secondary=load((uintptr_t)sch_arb_env+12);
}
bool c3_sched_acl_capture_native_prepare(c3_sched_acl_capture_t *out,const c3_sched_engine_t *engine,
 const c3_sched_rt_clock_t *clock,uint8_t id,c3_sched_acl_capture_routes_t expected)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!aligned(out,sizeof *out)||
    out->bound||out->busy||out->uncertain||!aligned(engine,sizeof *engine)||!clock||id>=10||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||
    overlap(out,sizeof *out,engine,sizeof *engine)||overlap(out,sizeof *out,clock,sizeof *clock)||
    !c3_sched_engine_valid(engine)||engine->fault||engine->dispatch_busy)return false;
 c3_sched_clock_binding_t checked;
 if(!c3_sched_rt_clock_native_bind(clock,&checked))return false;
 uint32_t life,after;
 c3_acl_timing_snapshot_t snapshot;
 if(!c3_acl_lifetime_current(&life)||!c3_coex_acl_timing_capture(id,&snapshot)||
    !snapshot.lifecycle_epoch||!c3_acl_lifetime_current(&after)||life!=after)return false;
 c3_sched_acl_capture_binding_t b={.clock=*clock,.engine=engine,.ip=(uintptr_t)r_ip_funcs_p,
  .plf=(uintptr_t)r_plf_funcs_p,.manager=snapshot.identity.manager,.environment=snapshot.identity.link_env,
  .radio=snapshot.identity.record,.lifetime_epoch=life,.routes=expected,.id=id,.count=snapshot.identity.count};
 if(!routes(&b))return false;
 b.options=options();b.hardware=map(0);
 if(!source(&b)||!c3_sched_rt_clock_native_bind(clock,&checked)||!c3_acl_lifetime_current(&after)||after!=life||
    snapshot.start_callback!=expected.start||snapshot.cancel_callback!=expected.cancel||snapshot.frame_callback!=expected.frame)return false;
 /* Check aliases using a small binding view, not a whole capture on the stack. */
 if(overlap(out,sizeof *out,(void *)b.ip,2532)||overlap(out,sizeof *out,(void *)b.plf,192)||
    overlap(out,sizeof *out,(void *)b.options,14)||overlap(out,sizeof *out,(void *)b.manager,68u*b.count)||overlap(out,sizeof *out,(void *)b.environment,156)||
    overlap(out,sizeof *out,(void *)b.radio,90)||overlap(out,sizeof *out,(void *)b.hardware,256)||
    overlap(out,sizeof *out,(void *)b.clock.modules,0x2e0)||overlap(out,sizeof *out,(void *)b.clock.osi,28)||
    overlap(out,sizeof *out,lld_con_env,40)||overlap(out,sizeof *out,p_llm_env,12)||
    overlap(out,sizeof *out,sch_arb_env,16)||overlap(out,sizeof *out,sch_prog_env,259)||
    overlap(out,sizeof *out,&r_ip_funcs_p,sizeof r_ip_funcs_p)||overlap(out,sizeof *out,&r_plf_funcs_p,sizeof r_plf_funcs_p)||
    overlap(out,sizeof *out,&p_llm_env,sizeof p_llm_env))return false;
 out->binding=b;out->bound=true;return true;
}
C3_SCHED_RT bool c3_sched_acl_capture_native_read(c3_sched_acl_capture_t *s,
 const c3_sched_callback_request_t *request,c3_sched_acl_capture_image_t *out)
{
 if(!aligned(s,sizeof *s)||!s->bound||s->busy||s->uncertain||!aligned(request,sizeof *request)||
    !c3_sched_rt_clock_irq_ready(&s->binding.clock)||!output(s,out,sizeof *out)||
    overlap(request,sizeof *request,s,sizeof *s)||overlap(request,sizeof *request,out,sizeof *out)||
    !c3_sched_callback_request_valid(request)||
    (request->domain!=C3_NATIVE_CALLBACK_START&&request->domain!=C3_NATIVE_CALLBACK_CANCEL)||
    request->argument_raw!=s->binding.environment)return false;
 const c3_sched_callback_request_t selected=*request;
 uint32_t epoch,end;
 if(!source(&s->binding)){s->uncertain=true;return false;}
 if(!c3_acl_epoch_current(&epoch))return false;
 s->busy=true;
 copy(s->image.environment,s->binding.environment,156);copy(s->image.radio,s->binding.radio,90);
 copy(s->image.software.raw,(uintptr_t)sch_prog_env,259);copy(s->image.hardware,s->binding.hardware,256);
 __asm__ volatile("fence iorw,iorw":::"memory");
 copy(s->verify_environment,s->binding.environment,156);copy(s->verify_radio,s->binding.radio,90);
 copy(s->verify_software,(uintptr_t)sch_prog_env,259);copy(s->verify_hardware,s->binding.hardware,256);
 bool stable=equal(s->image.environment,s->verify_environment,156)&&equal(s->image.radio,s->verify_radio,90)&&
  equal(s->image.software.raw,s->verify_software,259)&&equal(s->image.hardware,s->verify_hardware,256);
 metadata(s);
 bool ok=stable&&c3_sched_rt_clock_native_now(&s->binding.clock,&s->image.source.captured_coarse,
  &s->image.source.captured_fine)&&
  c3_sched_acl_capture_decode(&s->image,&s->metadata,s->binding.routes.frame,epoch,
   s->image.source.captured_coarse,s->image.source.captured_fine,&s->image.source)&&c3_sched_callback_acl_matches(s->binding.engine,
   s->binding.clock.hs_epoch,s->binding.clock.hus_epoch,&s->image.source,epoch,&selected,s->image.environment,156);
 bool intact=source(&s->binding)&&c3_sched_rt_clock_irq_ready(&s->binding.clock);
 if(!intact)s->uncertain=true;
 ok=ok&&intact&&c3_acl_epoch_current(&end)&&end==epoch;
 s->busy=false;if(!ok)return false;
 *out=s->image;return true;
}
#else
bool c3_sched_acl_capture_native_prepare(c3_sched_acl_capture_t *out,const c3_sched_engine_t *e,
 const c3_sched_rt_clock_t *c,uint8_t id,c3_sched_acl_capture_routes_t routes)
{(void)out;(void)e;(void)c;(void)id;(void)routes;return false;}
C3_SCHED_RT bool c3_sched_acl_capture_native_read(c3_sched_acl_capture_t *s,
 const c3_sched_callback_request_t *r,c3_sched_acl_capture_image_t *out)
{(void)s;(void)r;(void)out;return false;}
#endif
