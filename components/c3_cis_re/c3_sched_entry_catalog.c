#include "c3_sched_entry_bootstrap.h"
_Static_assert(C3_SCHED_ROUTE_IMAGE_REQUIRED==34,"Pinned scheduler entry count");
static bool code(uint32_t p){return p&&!(p&1u);}
static const uint16_t programmer_offsets[]={0x6c0,0x6c8,0x6d0,0x904};
bool c3_sched_entry_catalog_complete(const c3_sched_entry_catalog_t *c)
{
 if(!c||c->core_count!=C3_SCHED_ROUTE_IMAGE_REQUIRED||c->programmer_count!=C3_SCHED_ENTRY_PROGRAMMER_COUNT)return false;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)if(c->core[i].offset!=c3_sched_route_image_offsets[i]||!code(c->core[i].target))return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)if(c->programmer[i].offset!=programmer_offsets[i]||!code(c->programmer[i].target))return false;
 return true;
}
bool c3_sched_entry_catalog_decode(const uint32_t *s,size_t n,c3_sched_entry_catalog_t *out)
{
 if(!s||!out||n!=C3_SCHED_ROUTE_IMAGE_WORDS||
    (uintptr_t)s%_Alignof(uint32_t)||(uintptr_t)out%_Alignof(c3_sched_entry_catalog_t))return false;
 uintptr_t a=(uintptr_t)s,b=(uintptr_t)out;
 if(a<=b?b-a<C3_SCHED_ROUTE_IMAGE_BYTES:a-b<sizeof *out)return false;
 c3_sched_entry_catalog_t c={.core_count=C3_SCHED_ROUTE_IMAGE_REQUIRED,.programmer_count=C3_SCHED_ENTRY_PROGRAMMER_COUNT};
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  c.core[i]=(c3_sched_entry_address_t){c3_sched_route_image_offsets[i],s[c3_sched_route_image_offsets[i]/4u]};
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  c.programmer[i]=(c3_sched_entry_address_t){programmer_offsets[i],s[programmer_offsets[i]/4u]};
 if(!c3_sched_entry_catalog_complete(&c))return false;
 *out=c;return true;
}
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ENTRY_CATALOG
#include "riscv/csr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
static bool executable(uint32_t p)
{return code(p)&&(esp_ptr_in_iram((void *)(uintptr_t)p)||(p>=SOC_IROM_MASK_LOW&&p<SOC_IROM_MASK_HIGH));}
static bool assemble(c3_sched_runtime_native_targets_t runtime,c3_sched_slice_entry_targets_t slice,
 c3_sched_plan_entry_native_targets_t plan,c3_sched_alarm_entry_targets_t alarm,
 c3_sched_init_entry_targets_t init,uint32_t conflict,uint32_t retry,uint32_t insert,
 uint32_t timer,uint32_t remove,uint32_t push,c3_sched_entry_catalog_t *out)
{
 c3_sched_entry_catalog_t c={.core_count=34,.programmer_count=4,.core={
  {0x6a0,conflict},{0x6a4,retry},{0x6a8,runtime.dispatch.hus},{0x6ac,init.arb},
  {0x6b0,insert},{0x6b4,timer},{0x6b8,remove},{0x6bc,runtime.dispatch.sw},
  {0x6d8,plan.chk},{0x6dc,plan.wrap},{0x6e0,init.plan},{0x6e4,plan.interval},
  {0x6e8,plan.offset_max},{0x6ec,plan.offset},{0x6f0,plan.position},{0x6f4,plan.remove},
  {0x6f8,plan.request},{0x6fc,plan.set},{0x700,alarm.clear},{0x704,init.alarm},
  {0x708,alarm.program},{0x70c,alarm.set},{0x710,runtime.dispatch.hs},
  {0x714,slice.bg_add},{0x718,slice.bg_remove},{0x71c,slice.compute},
  {0x720,slice.fg_add},{0x724,slice.fg_remove},{0x728,init.slice},
  {0x72c,slice.per_add},{0x730,slice.per_remove},{0x860,init.insert_hook},
  {0x864,plan.hook},{0x908,plan.conflict}},
  .programmer={{0x6c0,runtime.end},{0x6c8,push},{0x6d0,runtime.skip},{0x904,runtime.end}}};
 if(!c3_sched_entry_catalog_complete(&c))return false;
 for(unsigned i=0;i<34;i++)if(!executable(c.core[i].target))return false;
 for(unsigned i=0;i<4;i++)if(!executable(c.programmer[i].target))return false;
 *out=c;return true;
}
bool c3_sched_entry_catalog_native_collect(c3_sched_entry_catalog_t *out)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!out||((uintptr_t)out&3u)||
    (uintptr_t)out>UINTPTR_MAX-(sizeof *out-1)||!esp_ptr_in_dram(out)||!esp_ptr_in_dram((uint8_t *)out+sizeof *out-1))return false;
 c3_sched_runtime_native_targets_t runtime;c3_sched_slice_entry_targets_t slice;
 c3_sched_plan_entry_native_targets_t plan;c3_sched_alarm_entry_targets_t alarm;c3_sched_init_entry_targets_t init;
 uint32_t conflict,retry,insert,timer,remove,push;
 if(!c3_sched_runtime_native_targets(&runtime)||!c3_sched_slice_entry_native_targets(&slice)||
    !c3_sched_plan_entry_native_targets(&plan)||!c3_sched_alarm_entry_native_targets(&alarm)||
    !c3_sched_init_entry_native_targets(&init)||!c3_sched_conflict_native_target(&conflict)||
    !c3_sched_retry_native_target(&retry)||!c3_sched_insert_native_target(&insert)||
    !c3_sched_arb_timer_native_target(&timer)||!c3_sched_remove_native_target(&remove)||
    !c3_sched_program_guard_native_target(&push))return false;
 return assemble(runtime,slice,plan,alarm,init,conflict,retry,insert,timer,remove,push,out);
}

bool c3_sched_entry_catalog_native_collect_rom(c3_sched_entry_catalog_t *out,
 const c3_sched_entry_catalog_t *original)
{
 /* Discover replacement code in local scratch before publishing the result.
  * The preserved word is ROM data, so it is validated as a profile marker. */
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||!out||!original||out==original||((uintptr_t)out&3u)||((uintptr_t)original&3u)||
    (uintptr_t)out>UINTPTR_MAX-(sizeof *out-1)||
    (uintptr_t)original>UINTPTR_MAX-(sizeof *original-1)||
    !esp_ptr_in_dram(out)||!esp_ptr_in_dram((const uint8_t *)out+sizeof *out-1)||
    !esp_ptr_in_dram(original)||!esp_ptr_in_dram((const uint8_t *)original+sizeof *original-1)||
    ((uintptr_t)out<(uintptr_t)original?
      (uintptr_t)original-(uintptr_t)out<sizeof *out:
      (uintptr_t)out-(uintptr_t)original<sizeof *original)||
    !c3_sched_entry_catalog_complete(original)||
    original->core[4].target!=0x40001500u||original->core[31].target!=0x40001ce0u)return false;
 const volatile uint8_t *hook=(const volatile uint8_t *)(uintptr_t)original->core[31].target;
 uint8_t bytes[4];
 for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=hook[i];
 if(c3_sched_insert_hook_profile((uintptr_t)hook,(uintptr_t)hook,bytes)!=
    C3_SCHED_INSERT_HOOK_PINNED_ROM_ZERO)return false;
 c3_sched_entry_catalog_t discovered;
 if(!c3_sched_entry_catalog_native_collect(&discovered))return false;
 discovered.core[31].target=original->core[31].target;
 *out=discovered;
 return true;
}

static bool catalogs_equal(const c3_sched_entry_catalog_t *a,const c3_sched_entry_catalog_t *b)
{
 if(!c3_sched_entry_catalog_complete(a)||!c3_sched_entry_catalog_complete(b))return false;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(a->core[i].target!=b->core[i].target)return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  if(a->programmer[i].target!=b->programmer[i].target)return false;
 return true;
}

static bool dram_object(const void *p,size_t size)
{
 uintptr_t start=(uintptr_t)p;
 return start&&!(start&3u)&&start<=UINTPTR_MAX-(size-1)&&
  esp_ptr_in_dram(p)&&esp_ptr_in_dram((const void *)(start+size-1));
}
bool c3_sched_entry_bootstrap_preflight(const c3_sched_entry_bootstrap_t *b,
 const c3_sched_engine_t *engine,const c3_sched_entry_catalog_t *replacement)
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !dram_object(b,sizeof *b)||b->attempted||b->complete||
    b->step_started!=C3_BOOTSTRAP_NONE||b->step_completed!=C3_BOOTSTRAP_NONE||
    !dram_object(engine,sizeof *engine)||!dram_object(b->expected,sizeof *b->expected)||
    !dram_object(replacement,sizeof *replacement)||
    !dram_object(b->runtime,sizeof *b->runtime)||
    !dram_object(b->runtime->callbacks,sizeof *b->runtime->callbacks)||
    !dram_object(b->remove,sizeof *b->remove)||!dram_object(b->insert,sizeof *b->insert)||
    !dram_object(b->slice,sizeof *b->slice)||!dram_object(b->plan,sizeof *b->plan)||
    !dram_object(b->alarm,sizeof *b->alarm)||!dram_object(b->init,sizeof *b->init)||
    !dram_object(b->program,sizeof *b->program))return false;
 if(b->remove->bound||b->insert->bound||b->slice->bound||b->plan->bound||
    b->alarm->bound||b->init->bound||b->program->bound||
    b->runtime->initialized||b->runtime->armed)return false;
 if(b->remove->engine!=engine||b->slice->engine!=engine||
    b->program->engine!=engine||b->runtime->callbacks->engine!=engine||
    b->insert->owner!=b->remove||b->alarm->owner!=b->remove||
    b->plan->owner!=b->remove||b->init->owner!=b->remove||
    b->slice->clock!=b->remove->clock||b->runtime->callbacks->clock!=b->remove->clock||
    b->runtime->callbacks->capture!=b->program->capture||
    b->slice->arbiter!=b->remove->arbiter||b->slice->arbiter_driver!=b->remove->arbiter_driver||
    b->slice->aux!=b->remove->aux||b->slice->aux_driver!=b->remove->aux_driver||
    b->runtime->callbacks->publication!=b->remove->arbiter||
    b->runtime->callbacks->publisher!=b->remove->arbiter_driver||
    b->runtime->callbacks->aux!=b->remove->aux||
    b->runtime->callbacks->aux_publisher!=b->remove->aux_driver||
    b->runtime->hs!=b->alarm->hs||b->runtime->hus!=b->remove->timer||
    b->init->insert_hook_enabled==b->preserve_rom_hook)return false;
 /* Limit the baseline fetch to the pinned original hook. An unresolved or
  * noncanonical profile must refuse before publication, not during binding. */
 const uintptr_t hook=b->init->original_insert_hook;
 if(hook!=0x40001ce0u)return false;
 const volatile uint8_t *body=(const volatile uint8_t *)hook;
 uint8_t bytes[4];
 for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=body[i];
 const c3_sched_insert_hook_profile_t wanted=b->preserve_rom_hook?
  C3_SCHED_INSERT_HOOK_PINNED_ROM_ZERO:C3_SCHED_INSERT_HOOK_CANONICAL;
 if(c3_sched_insert_hook_profile(hook,hook,bytes)!=wanted)return false;
 c3_sched_entry_catalog_t discovered;
 if(!catalogs_equal(b->expected,replacement)||
    !c3_sched_entry_catalog_native_collect(&discovered))return false;
 if(b->preserve_rom_hook)discovered.core[31].target=hook;
 return catalogs_equal(&discovered,replacement);
}

bool c3_sched_entry_bootstrap_activate(void *context,c3_sched_engine_t *engine,uint32_t generation)
{
 c3_sched_entry_bootstrap_t *b=context;
 if((RV_READ_CSR(mstatus)&MSTATUS_MIE)||!dram_object(b,sizeof *b)||
    !c3_sched_entry_bootstrap_preflight(b,engine,b->expected)||
    !c3_sched_init_entry_empty(engine)||engine->bridge.events.generation!=generation)return false;
 b->attempted=true;
 c3_sched_runtime_native_targets_t runtime;
 c3_sched_slice_entry_targets_t slice;
 c3_sched_plan_entry_native_targets_t plan;
 c3_sched_alarm_entry_targets_t alarm;
 c3_sched_init_entry_targets_t init;
 uint32_t conflict,retry,insert,timer,remove,push;
 /* Record before and after each mutating call. A false return does not
  * establish that the callee left its binding untouched. */
#define BOOTSTRAP_STEP(step, operation) do { \
 b->step_started=(step); \
 if(!(operation))return false; \
 b->step_completed=(step); \
} while(0)
 BOOTSTRAP_STEP(C3_BOOTSTRAP_REMOVE,c3_sched_remove_native_bind(b->remove,&remove));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_INSERT,c3_sched_insert_native_bind(b->insert,&insert));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_SLICE,c3_sched_slice_entry_native_bind(b->slice,&slice));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_PLAN,c3_sched_plan_entry_native_bind(b->plan,&plan));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_ALARM,c3_sched_alarm_entry_native_bind(b->alarm,&alarm));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_INIT,c3_sched_init_entry_native_bind(b->init,&init));
 BOOTSTRAP_STEP(C3_BOOTSTRAP_PROGRAM,c3_sched_program_guard_native_bind(b->program,&push));
 if(!c3_sched_conflict_native_target(&conflict)||!c3_sched_retry_native_target(&retry)||
    !c3_sched_arb_timer_native_target(&timer)||!c3_sched_runtime_native_targets(&runtime))return false;
 c3_sched_entry_catalog_t bound;
 if(!assemble(runtime,slice,plan,alarm,init,conflict,retry,insert,timer,remove,push,&bound))return false;
 if(b->preserve_rom_hook)bound.core[31].target=b->init->original_insert_hook;
 if(!catalogs_equal(&bound,b->expected))return false;
 BOOTSTRAP_STEP(C3_BOOTSTRAP_RUNTIME_PREPARE,c3_sched_runtime_native_prepare(b->runtime));
 c3_sched_runtime_native_targets_t armed;
 BOOTSTRAP_STEP(C3_BOOTSTRAP_RUNTIME_ARM,c3_sched_runtime_native_arm(b->runtime,&armed));
#undef BOOTSTRAP_STEP
 if(armed.dispatch.hs!=runtime.dispatch.hs||armed.dispatch.hus!=runtime.dispatch.hus||
    armed.dispatch.sw!=runtime.dispatch.sw||armed.end!=runtime.end||armed.skip!=runtime.skip||
    (RV_READ_CSR(mstatus)&MSTATUS_MIE)||!c3_sched_init_entry_empty(engine)||
    engine->bridge.events.generation!=generation)return false;
 b->complete=true;
 return true;
}
bool c3_sched_entry_bootstrap_release(c3_sched_entry_bootstrap_t *b,c3_sched_engine_t *e,
 const c3_sched_timer_quiescence_t proof[2])
{
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !dram_object(b,sizeof *b)||!dram_object(e,sizeof *e)||
    !dram_object(proof,2*sizeof *proof)||!b->complete||
    b->step_completed!=C3_BOOTSTRAP_RUNTIME_ARM||b->release_started||
    !dram_object(b->runtime,sizeof *b->runtime)||b->runtime->runtime.engine!=e||
    !dram_object(b->remove,sizeof *b->remove)||b->remove->engine!=e||
    !dram_object(b->program,sizeof *b->program)||b->program->engine!=e||
    !dram_object(b->slice,sizeof *b->slice)||b->slice->engine!=e||
    !dram_object(b->init,sizeof *b->init)||b->init->owner!=b->remove||
    !dram_object(b->alarm,sizeof *b->alarm)||b->alarm->owner!=b->remove||
    !dram_object(b->plan,sizeof *b->plan)||b->plan->owner!=b->remove||
    !dram_object(b->insert,sizeof *b->insert)||b->insert->owner!=b->remove||
    !c3_sched_init_entry_empty(e))return false;
#define RELEASE_STEP(step, operation) do { \
 b->release_started=(step); \
 if(!(operation))return false; \
 b->release_completed=(step); \
} while(0)
 RELEASE_STEP(C3_BOOTSTRAP_RUNTIME_ARM,c3_sched_runtime_native_disarm(b->runtime,&proof[0],&proof[1]));
 RELEASE_STEP(C3_BOOTSTRAP_PROGRAM,c3_sched_program_guard_native_release(b->program));
 RELEASE_STEP(C3_BOOTSTRAP_INIT,c3_sched_init_entry_native_release(b->init));
 RELEASE_STEP(C3_BOOTSTRAP_ALARM,c3_sched_alarm_entry_native_release(b->alarm));
 RELEASE_STEP(C3_BOOTSTRAP_PLAN,c3_sched_plan_entry_native_release(b->plan));
 RELEASE_STEP(C3_BOOTSTRAP_SLICE,c3_sched_slice_entry_native_release(b->slice));
 RELEASE_STEP(C3_BOOTSTRAP_INSERT,c3_sched_insert_native_release(b->insert));
 RELEASE_STEP(C3_BOOTSTRAP_REMOVE,c3_sched_remove_native_release(b->remove));
#undef RELEASE_STEP
 b->complete=false;
 return true;
}

#else
bool c3_sched_entry_bootstrap_preflight(const c3_sched_entry_bootstrap_t *b,
 const c3_sched_engine_t *e,const c3_sched_entry_catalog_t *r)
{(void)b;(void)e;(void)r;return false;}
bool c3_sched_entry_bootstrap_activate(void *b,c3_sched_engine_t *e,uint32_t g)
{(void)b;(void)e;(void)g;return false;}
bool c3_sched_entry_catalog_native_collect(c3_sched_entry_catalog_t *out){(void)out;return false;}
bool c3_sched_entry_catalog_native_collect_rom(c3_sched_entry_catalog_t *out,
 const c3_sched_entry_catalog_t *original){(void)out;(void)original;return false;}
bool c3_sched_entry_bootstrap_release(c3_sched_entry_bootstrap_t *b,c3_sched_engine_t *e,
 const c3_sched_timer_quiescence_t proof[2])
{(void)b;(void)e;(void)proof;return false;}
#endif
