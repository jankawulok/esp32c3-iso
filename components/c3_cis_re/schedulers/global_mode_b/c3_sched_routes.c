#include "c3_sched_routes.h"
#include <string.h>
const uint16_t c3_sched_route_offsets[C3_SCHED_ROUTE_COUNT]={
0x6a0,0x6a4,0x6a8,0x6ac,0x6b0,0x6b4,0x6b8,0x6bc,0x6c0,0x6c4,0x6c8,0x6cc,0x6d0,0x6d4,0x6d8,0x6dc,0x6e0,0x6e4,0x6e8,0x6ec,0x6f0,0x6f4,0x6f8,0x6fc,0x700,0x704,0x708,0x70c,0x710,0x714,0x718,0x71c,0x720,0x724,0x728,0x72c,0x730,0x7a8,0x7ac,0x860,0x864,0x8fc,0x900,0x904,0x908,0x920
};
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
bool c3_sched_routes_decode(const uint32_t *ip,size_t ni,const uint32_t *m,size_t nm,c3_sched_routes_t *out)
{
 if(!ip||!m||!out||ni<0x924u/4u||nm<0x2e0u/4u||
    overlap(ip,0x924,out,sizeof *out)||overlap(m,0x2e0,out,sizeof *out))return false;
 c3_sched_routes_t r={0};
 for(unsigned i=0;i<C3_SCHED_ROUTE_COUNT;i++)r.targets[i]=ip[c3_sched_route_offsets[i]/4];
 r.timer_setter=m[0x2dc/4];r.ip_table=(uintptr_t)ip;r.modules_table=(uintptr_t)m;
 *out=r;return true;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ROUTE_SNAPSHOT
#include "esp_memory_utils.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
extern uintptr_t *r_ip_funcs_p,*r_modules_funcs_p;
_Static_assert(sizeof(uintptr_t)==4,"C3 table word width");
static portMUX_TYPE route_mux=portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR c3_sched_route_image_t full_scratch;
static bool range(const void *p,size_t n)
{
 uintptr_t a=(uintptr_t)p;
 return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&
        esp_ptr_in_dram((const void *)(a+n-1));
}
bool c3_sched_routes_capture(c3_sched_routes_t *out)
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle())return false;
 bool ok=false;
 c3_sched_routes_t snapshot;
 portENTER_CRITICAL(&route_mux);
 const uint32_t *ip=(const uint32_t *)r_ip_funcs_p,*m=(const uint32_t *)r_modules_funcs_p;
 if(range(ip,0x924)&&range(m,0x2e0)&&
    !overlap(ip,0x924,out,sizeof *out)&&!overlap(m,0x2e0,out,sizeof *out))
  ok=c3_sched_routes_decode(ip,0x924/4,m,0x2e0/4,&snapshot);
 if(ip!=(const uint32_t *)r_ip_funcs_p||m!=(const uint32_t *)r_modules_funcs_p)ok=false;
 portEXIT_CRITICAL(&route_mux);
 /* Publish only a complete advisory snapshot; failed reads leave output intact. */
 if(ok)*out=snapshot;
 return ok;
}
bool c3_sched_route_table_capture(c3_sched_route_capture_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!range(out,sizeof *out)||
    overlap(out,sizeof *out,&r_ip_funcs_p,sizeof r_ip_funcs_p)||
    overlap(out,sizeof *out,&r_modules_funcs_p,sizeof r_modules_funcs_p)||
    overlap(out,sizeof *out,&full_scratch,sizeof full_scratch)||
    overlap(out,sizeof *out,&route_mux,sizeof route_mux))return false;
 bool ok=false;
 portENTER_CRITICAL(&route_mux);
 const volatile uint32_t *ip=(const volatile uint32_t *)*(uintptr_t *volatile *)&r_ip_funcs_p;
 const uint32_t *m=(const uint32_t *)*(uintptr_t *volatile *)&r_modules_funcs_p;
 if(range((const void *)ip,C3_SCHED_ROUTE_IMAGE_BYTES)&&range(m,0x2e0)&&
    !overlap((const void *)ip,C3_SCHED_ROUTE_IMAGE_BYTES,out,sizeof *out)&&
    !overlap(m,0x2e0,out,sizeof *out)&&
    !overlap((const void *)ip,C3_SCHED_ROUTE_IMAGE_BYTES,&full_scratch,sizeof full_scratch)) {
  for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)full_scratch.words[i]=ip[i];
  ok=true;
  for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)if(full_scratch.words[i]!=ip[i]){ok=false;break;}
  if((uintptr_t)ip!=(uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p||
     (uintptr_t)m!=(uintptr_t)*(uintptr_t *volatile *)&r_modules_funcs_p)ok=false;
  /* Keep scratch serialized through output copy; never expose its address. */
  if(ok) {
   out->ip_table=(uintptr_t)ip;
   for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)out->image.words[i]=full_scratch.words[i];
  }
 }
 portEXIT_CRITICAL(&route_mux);
 return ok;
}
uint32_t c3_sched_startup_ble_irq_status(void)
{
 return *(volatile const uint32_t *)(uintptr_t)0x60031010u;
}
extern uintptr_t *r_plf_funcs_p;

bool c3_sched_startup_program_controls(uint16_t out[16])
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !range(out,16*sizeof *out))return false;
 uintptr_t mapper;
 __asm__ volatile("la %0,r_emi_get_mem_addr_by_offset":"=r"(mapper));
 const void *plf=*(void *volatile *)&r_plf_funcs_p;
 if(!range(plf,192)||*(volatile const uint32_t *)((uintptr_t)plf+188)!=mapper)
  return false;
 register uintptr_t a0 __asm__("a0")=0;
 __asm__ volatile("call r_emi_get_mem_addr_by_offset":"+r"(a0)::
  "ra","a1","a2","a3","a4","a5","a6","a7","t0","t1","t2","t3","t4","t5","t6","memory");
 uintptr_t base=a0;
 if(!range((const void *)base,256)||overlap(out,16*sizeof *out,(const void *)base,256))
  return false;
 uint16_t controls[16];
 for(unsigned i=0;i<16;i++)controls[i]=*(volatile const uint16_t *)(base+16*i);
 __asm__ volatile("fence iorw,iorw":::"memory");
 for(unsigned i=0;i<16;i++)if(controls[i]!=*(volatile const uint16_t *)(base+16*i))
  return false;
 if(plf!=*(void *volatile *)&r_plf_funcs_p)return false;
 for(unsigned i=0;i<16;i++)out[i]=controls[i];
 return true;
}

extern uint8_t sch_arb_env[],sch_alarm_env[],sch_plan_env[];

extern uintptr_t *r_osi_funcs_p;
bool c3_sched_startup_clock_routes(c3_sched_clock_routes_t *out)
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!range(out,sizeof *out))return false;
 const volatile uint8_t *osi=(const volatile uint8_t *)*(uintptr_t *volatile *)&r_osi_funcs_p;
 const volatile uint32_t *modules=(const volatile uint32_t *)*(uintptr_t *volatile *)&r_modules_funcs_p;
 if(!range((const void *)osi,28)||!range((const void *)modules,0x2c8)||
    overlap(out,sizeof *out,(const void *)osi,28)||
    overlap(out,sizeof *out,(const void *)modules,0x2c8)||
    overlap(out,sizeof *out,&r_osi_funcs_p,sizeof r_osi_funcs_p)||
    overlap(out,sizeof *out,&r_modules_funcs_p,sizeof r_modules_funcs_p)||
    overlap(out,sizeof *out,&r_ip_funcs_p,sizeof r_ip_funcs_p))return false;
 uintptr_t expected;
 __asm__ volatile("la %0,r_rwip_time_get":"=r"(expected));
 const uint32_t getter=modules[0x2c4/4];
 if(getter!=expected)return false;
 uint8_t prefix[28];
 for(size_t i=0;i<sizeof prefix;i++)prefix[i]=osi[i];
 __asm__ volatile("fence iorw,iorw":::"memory");
 for(size_t i=0;i<sizeof prefix;i++)if(prefix[i]!=osi[i])return false;
 if(modules[0x2c4/4]!=getter||
    (uintptr_t)modules!=(uintptr_t)*(uintptr_t *volatile *)&r_modules_funcs_p||
    (uintptr_t)osi!=(uintptr_t)*(uintptr_t *volatile *)&r_osi_funcs_p)return false;
 c3_sched_clock_routes_t routes;
 if(!c3_sched_clock_routes_decode(getter,prefix,sizeof prefix,&routes))return false;
 if(!(esp_ptr_in_iram((const void *)(uintptr_t)routes.disable)||
      (routes.disable>=SOC_IROM_MASK_LOW&&routes.disable<SOC_IROM_MASK_HIGH))||
    !(esp_ptr_in_iram((const void *)(uintptr_t)routes.restore)||
      (routes.restore>=SOC_IROM_MASK_LOW&&routes.restore<SOC_IROM_MASK_HIGH)))return false;
 *out=routes;
 return true;
}

extern uint8_t sch_slice_env[],sch_slice_params[],g_time_msb;
extern uint32_t g_conflict_elt;

bool c3_sched_startup_image_capture(c3_sched_startup_image_t *out)
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !range(out,sizeof *out))return false;
 c3_sched_startup_image_t image={0};
 const void *sources[]={sch_arb_env,sch_alarm_env,sch_plan_env,sch_slice_env,
                       sch_slice_params,&g_time_msb,&g_conflict_elt};
 void *targets[]={image.arbiter,image.auxiliary.alarm,image.auxiliary.plan,
                  image.auxiliary.slice,image.auxiliary.params,
                  &image.auxiliary.msb,&image.auxiliary.conflict};
 const size_t lengths[]={sizeof image.arbiter,sizeof image.auxiliary.alarm,
  sizeof image.auxiliary.plan,sizeof image.auxiliary.slice,sizeof image.auxiliary.params,
  sizeof image.auxiliary.msb,sizeof image.auxiliary.conflict};
 for(unsigned region=0;region<sizeof lengths/sizeof lengths[0];region++) {
  uintptr_t address=(uintptr_t)sources[region];
  size_t bytes=lengths[region];
  if(!address||address>UINTPTR_MAX-(bytes-1)||!esp_ptr_in_dram(sources[region])||
     !esp_ptr_in_dram((const void *)(address+bytes-1))||
     overlap(out,sizeof *out,sources[region],bytes))return false;
 }
 for(unsigned pass=0;pass<2;pass++) {
  for(unsigned region=0;region<sizeof lengths/sizeof lengths[0];region++) {
   const volatile uint8_t *source=sources[region];
   uint8_t *target=targets[region];
   for(size_t byte=0;byte<lengths[region];byte++) {
    uint8_t value=source[byte];
    if(!pass)target[byte]=value;
    else if(value!=target[byte])return false;
   }
  }
  __asm__ volatile("fence iorw,iorw":::"memory");
 }
 *out=image;
 return true;
}

bool c3_sched_startup_roots(uint32_t out[9])
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !range(out,9*sizeof *out))return false;
 const uint8_t *roots[]={sch_arb_env,sch_alarm_env,sch_plan_env};
 const unsigned counts[]={5,2,2};
 uint32_t snapshot[9];
 for(unsigned group=0;group<3;group++)
  if(!range(roots[group],4*counts[group])||
     overlap(out,9*sizeof *out,roots[group],4*counts[group]))return false;
 for(unsigned pass=0;pass<2;pass++) {
  unsigned k=0;
  for(unsigned group=0;group<3;group++) {
   const volatile uint32_t *words=(const volatile uint32_t *)roots[group];
   for(unsigned i=0;i<counts[group];i++,k++) {
    uint32_t value=words[i];
    if(!pass)snapshot[k]=value;
    else if(snapshot[k]!=value)return false;
   }
  }
  __asm__ volatile("fence iorw,iorw":::"memory");
 }
 for(unsigned i=0;i<9;i++)out[i]=snapshot[i];
 return true;
}

extern uint8_t sch_prog_env[];
bool c3_sched_program_indices_capture(uint8_t out[3])
{
 if(!out||xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !range(sch_prog_env,259)||overlap(out,3,sch_prog_env,259))return false;
 const volatile uint8_t *indices=sch_prog_env+256;
 uint8_t observed[3];
 portENTER_CRITICAL(&route_mux);
 for(unsigned i=0;i<3;i++)observed[i]=indices[i];
 __asm__ volatile("fence iorw,iorw":::"memory");
 bool stable=true;
 for(unsigned i=0;i<3;i++)if(observed[i]!=indices[i])stable=false;
 portEXIT_CRITICAL(&route_mux);
 if(!stable||observed[0]>=16||observed[1]>=16||observed[2]>16)return false;
 for(unsigned i=0;i<3;i++)out[i]=observed[i];
 return true;
}
#else
bool c3_sched_routes_capture(c3_sched_routes_t *out){(void)out;return false;}
bool c3_sched_route_table_capture(c3_sched_route_capture_t *out){(void)out;return false;}
#endif
#if !defined(ESP_PLATFORM) || !C3_CIS_RE_SCHED_ROUTE_SNAPSHOT
uint32_t c3_sched_startup_ble_irq_status(void){return UINT32_MAX;}
bool c3_sched_startup_image_capture(c3_sched_startup_image_t *out){(void)out;return false;}
bool c3_sched_startup_clock_routes(c3_sched_clock_routes_t *out){(void)out;return false;}
bool c3_sched_startup_roots(uint32_t out[9]){(void)out;return false;}
bool c3_sched_startup_program_controls(uint16_t out[16]){(void)out;return false;}
bool c3_sched_program_indices_capture(uint8_t out[3]){(void)out;return false;}
#endif


bool c3_sched_startup_image_verify(void *context,const uint8_t roots[20],const c3_sched_aux_image_t *expected)
{
 (void)context;
 c3_sched_startup_image_t current={0};
 if(!roots||!expected||!c3_sched_startup_image_capture(&current))return false;
 const c3_sched_aux_image_t *aux=&current.auxiliary;
 return !memcmp(roots,current.arbiter,sizeof current.arbiter)&&
  !memcmp(expected->alarm,aux->alarm,sizeof aux->alarm)&&
  !memcmp(expected->plan,aux->plan,sizeof aux->plan)&&
  !memcmp(expected->slice,aux->slice,sizeof aux->slice)&&
  !memcmp(expected->params,aux->params,sizeof aux->params)&&
  expected->msb==aux->msb&&expected->conflict==aux->conflict;
}
