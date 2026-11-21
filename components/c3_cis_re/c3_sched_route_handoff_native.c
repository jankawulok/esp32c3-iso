#include "c3_sched_route_handoff_native.h"
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ROUTE_HANDOFF
#include "c3_sched_init_entry.h"
#include "esp_bt.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"
extern uintptr_t *r_ip_funcs_p,*r_modules_funcs_p;
/* Declaration matches the pinned ESP-IDF controller bt.c. */
extern bool btdm_power_state_active(void);
_Static_assert(sizeof(uintptr_t)==4,"Pinned C3 publication word");
_Static_assert(offsetof(c3_sched_route_bundle_t,image)==0,"Owned bundle image address");
static bool native_qualify(void *,c3_sched_route_stage_t,uint32_t);
static bool native_read(void *,uint32_t *,c3_sched_route_image_t *);
static bool native_publish(void *,uint32_t,uint32_t);
static bool native_activate(void *,uint32_t);
static bool range(const void *p,size_t n)
{uintptr_t a=(uintptr_t)p;return a&&!(a&3u)&&n&&a<=UINTPTR_MAX-(n-1)&&esp_ptr_in_dram(p)&&esp_ptr_in_dram((const void *)(a+n-1));}
static bool overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static bool executable(uintptr_t a)
{return a&&!(a&1u)&&(esp_ptr_in_iram((void *)a)||(a>=SOC_IROM_MASK_LOW&&a<SOC_IROM_MASK_HIGH));}
static uintptr_t current(void){return (uintptr_t)*(uintptr_t *volatile *)&r_ip_funcs_p;}
static bool task(void){return !xPortInIsrContext()&&xTaskGetCurrentTaskHandle();}
static bool memory(const c3_sched_route_handoff_native_t *s)
{
 return range(s,sizeof *s)&&!s->uncertain&&range(s->engine,sizeof *s->engine)&&
  !overlap(s,sizeof *s,s->engine,sizeof *s->engine)&&executable((uintptr_t)s->qualify)&&
  executable((uintptr_t)s->prepare_bindings)&&executable((uintptr_t)s->timer_evidence)&&
  range(s->bootstrap,sizeof *s->bootstrap)&&!overlap(s,sizeof *s,s->bootstrap,sizeof *s->bootstrap)&&
  !overlap(s->engine,sizeof *s->engine,s->bootstrap,sizeof *s->bootstrap)&&
  range(&r_ip_funcs_p,sizeof r_ip_funcs_p)&&range(&r_modules_funcs_p,sizeof r_modules_funcs_p);
}
static bool regions(const c3_sched_route_handoff_native_t *s,const c3_sched_route_handoff_config_t *c)
{
 if(!memory(s)||!range(c->baseline,sizeof *c->baseline)||!range(c->expected,sizeof *c->expected)||
    !range(c->replacement,sizeof *c->replacement)||!range(c->bundle,sizeof *c->bundle)||
    !range((void *)(uintptr_t)c->original_table,C3_SCHED_ROUTE_IMAGE_BYTES)||
    c->replacement_table!=(uintptr_t)c->bundle->image.words)return false;
 const void *p[]={s,s->engine,c->baseline,c->expected,c->replacement,c->bundle,
  (const void *)(uintptr_t)c->original_table,&r_ip_funcs_p,&r_modules_funcs_p,s->bootstrap};
 const size_t n[]={sizeof *s,sizeof *s->engine,sizeof *c->baseline,sizeof *c->expected,
  sizeof *c->replacement,sizeof *c->bundle,C3_SCHED_ROUTE_IMAGE_BYTES,sizeof r_ip_funcs_p,sizeof r_modules_funcs_p,sizeof *s->bootstrap};
 for(unsigned i=0;i<10;i++)for(unsigned j=0;j<i;j++)if(overlap(p[i],n[i],p[j],n[j]))return false;
 /* The unchanged modules table is not storage for any staging/engine object. */
 const void *m=(const void *)*(uintptr_t *volatile *)&r_modules_funcs_p;
 if(!range(m,0x2e0))return false;
 for(unsigned i=0;i<10;i++)if(overlap(p[i],n[i],m,0x2e0))return false;
 return true;
}
static bool native_timers(const c3_sched_engine_t *engine)
{
 return c3_sched_timer_owner_matches(&engine->hs_owner,engine->hs_owner.epoch,C3_TIMER_NATIVE)&&
  c3_sched_timer_owner_matches(&engine->hus_owner,engine->hus_owner.epoch,C3_TIMER_NATIVE);
}
static bool providers_unchanged(const c3_sched_route_handoff_native_t *s)
{
 const c3_sched_route_native_providers_t *p=&s->prepared_providers;
 return s->context==p->context&&s->bindings_context==p->bindings_context&&
  s->bootstrap==p->bootstrap&&s->engine==p->engine&&s->qualify==p->qualify&&
  s->qualify_rom_hook==p->qualify_rom_hook&&s->timer_evidence==p->timer_evidence&&
  s->prepare_bindings==p->prepare_bindings;
}
static bool ready(const c3_sched_route_handoff_native_t *s)
{
 if(!(memory(s)&&s->prepared&&providers_unchanged(s)&&!(RV_READ_CSR(mstatus)&MSTATUS_MIE)&&task()&&
  esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_ENABLED&&btdm_power_state_active()&&
  s->transaction.config.preserve_rom_hook==s->bootstrap->preserve_rom_hook&&
  (!s->transaction.config.preserve_rom_hook||executable((uintptr_t)s->qualify_rom_hook))&&
  s->transaction.config.driver.context==s&&s->transaction.config.driver.qualify==native_qualify&&
  s->transaction.config.driver.read==native_read&&s->transaction.config.driver.publish==native_publish&&
  s->transaction.config.driver.activate==native_activate&&
  s->modules==(uintptr_t)*(uintptr_t *volatile *)&r_modules_funcs_p&&
  regions(s,&s->transaction.config)&&c3_sched_init_entry_idle(s->engine)&&
  (s->timers_transferred?c3_sched_init_entry_empty(s->engine):native_timers(s->engine))&&
  s->engine->bridge.events.generation==s->transaction.config.generation&&
  s->engine->hs_owner.epoch==s->hs_epoch&&s->engine->hus_owner.epoch==s->hus_epoch))return false;
 const c3_sched_entry_catalog_t *r=s->transaction.config.replacement;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(s->discovered.core[i].target!=r->core[i].target||s->discovered.core[i].offset!=r->core[i].offset)return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  if(s->discovered.programmer[i].target!=r->programmer[i].target||s->discovered.programmer[i].offset!=r->programmer[i].offset)return false;
 return true;
}
static bool timer_proof(c3_sched_route_handoff_native_t *s,bool after,
 c3_sched_route_timer_evidence_t *evidence)
{
 const c3_iso_timer_target_t disabled={.coarse=UINT32_MAX,.fine=0};
 if(!s->timer_evidence(s->context,after,evidence)||!ready(s)||
    !c3_sched_alarm_readback_matches(&evidence->hs,UINT32_MAX)||
    !c3_sched_timer_readback_matches(&evidence->hus,disabled))return false;
 for(unsigned i=0;i<2;i++) {
  evidence->quiescence[i].timer_disabled=true;
  evidence->quiescence[i].sleep_mirror_disabled=true;
 }
 return true;
}

static bool stock_image_matches(const c3_sched_route_handoff_config_t *c)
{
 const volatile uint32_t *stock=(const volatile uint32_t *)(uintptr_t)c->original_table;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)
  if(stock[i]!=c->baseline->words[i])return false;
 return true;
}

static bool abortable(const c3_sched_route_handoff_native_t *s)
{
 return s->store_attempted&&!s->activated&&!s->timers_transferred&&
  !s->bindings_prepare_started&&!s->bindings_prepare_completed&&!s->bootstrap->attempted&&
  native_timers(s->engine);
}

static bool native_deactivate(void *p,uint32_t generation)
{
 c3_sched_route_handoff_native_t *s=p;
 if(!ready(s)||!s->retiring||!s->activated||!s->timers_transferred||!s->timers_staged||
    generation!=s->transaction.config.generation||
    s->engine->hs_owner.ticket!=s->timer_tickets[0].ticket-1u||
    s->engine->hus_owner.ticket!=s->timer_tickets[1].ticket-1u)return false;
 return c3_sched_entry_bootstrap_release(s->bootstrap,s->engine,s->retirement_proof)&&ready(s);
}

static bool native_qualify(void *p,c3_sched_route_stage_t stage,uint32_t generation)
{
 c3_sched_route_handoff_native_t *s=p;
 if(!ready(s)||(stage==C3_ROUTE_AFTER_STORE&&!s->activated)||
    s->transaction.config.generation!=generation||
    !s->qualify(s->context,stage,s->engine,generation)||!ready(s)||
    (s->transaction.config.preserve_rom_hook&&
     (!s->qualify_rom_hook(s->context,stage,generation)||!ready(s))))return false;
 if(stage==C3_ROUTE_BEFORE_ABORT||stage==C3_ROUTE_AFTER_ABORT) {
  c3_sched_route_timer_evidence_t evidence={0};
  c3_sched_timer_owner_t hs=s->engine->hs_owner,hus=s->engine->hus_owner;
  c3_sched_timer_ticket_t tickets[2];
  return abortable(s)&&stock_image_matches(&s->transaction.config)&&
   (stage==C3_ROUTE_AFTER_ABORT?s->restore_attempted:!s->restore_attempted)&&
   timer_proof(s,stage==C3_ROUTE_BEFORE_ABORT,&evidence)&&
   c3_sched_timer_pair_begin(&hs,&hus,C3_TIMER_COMPONENT,evidence.quiescence,tickets);
 }
 if(stage==C3_ROUTE_BEFORE_RETIRE) {
  c3_sched_program_guard_t *program=s->bootstrap->program;
  c3_sched_route_timer_evidence_t evidence={0};
  s->timers_staged=false;
  if(!s->retiring||!s->activated||!s->timers_transferred||
     !stock_image_matches(&s->transaction.config)||!range(program,sizeof *program)||
     !range(program->capture,sizeof *program->capture)||program->capture->binding.engine!=s->engine||
     !c3_sched_program_capture_native_observe_empty(program->capture)||!ready(s)||
     !timer_proof(s,true,&evidence))return false;
  s->staged_timers[0]=s->engine->hs_owner;
  s->staged_timers[1]=s->engine->hus_owner;
  if(!c3_sched_timer_pair_begin(&s->staged_timers[0],&s->staged_timers[1],
     C3_TIMER_NATIVE,evidence.quiescence,s->timer_tickets))return false;
  s->retirement_proof[0]=evidence.quiescence[0];
  s->retirement_proof[1]=evidence.quiescence[1];
  s->timers_staged=true;
  return true;
 }
 if(stage==C3_ROUTE_AFTER_RESTORE) {
  c3_sched_route_timer_evidence_t evidence={0};
  /* The transaction has already verified the entire restored image. */
  if(!s->retiring||!s->restore_attempted||!s->timers_staged||
     current()!=s->transaction.config.original_table||
     !timer_proof(s,false,&evidence)||
     s->engine->hs_owner.ticket!=s->timer_tickets[0].ticket-1u||
     s->engine->hus_owner.ticket!=s->timer_tickets[1].ticket-1u||
     !c3_sched_timer_pair_complete(&s->staged_timers[0],&s->staged_timers[1],
      s->timer_tickets,evidence.quiescence,true))return false;
  s->engine->hs_owner=s->staged_timers[0];
  s->engine->hus_owner=s->staged_timers[1];
  s->hs_epoch=s->engine->hs_owner.epoch;
  s->hus_epoch=s->engine->hus_owner.epoch;
  s->timers_transferred=false;
  s->activated=false;
  return ready(s);
 }
 if(stage==C3_ROUTE_BEFORE_READ)s->timers_staged=false;
 if(stage==C3_ROUTE_BEFORE_STORE) {
  c3_sched_route_timer_evidence_t evidence={0};
  if(!c3_sched_entry_bootstrap_preflight(s->bootstrap,s->engine,s->transaction.config.replacement)||
     s->transaction.config.baseline->words[0x860u/4u]!=s->bootstrap->init->original_insert_hook||
     s->transaction.config.baseline->words[0x6b0u/4u]!=s->bootstrap->insert->original_insert||
     !timer_proof(s,false,&evidence))return false;
  s->staged_timers[0]=s->engine->hs_owner;
  s->staged_timers[1]=s->engine->hus_owner;
  s->timers_staged=c3_sched_timer_pair_begin(&s->staged_timers[0],&s->staged_timers[1],
   C3_TIMER_COMPONENT,evidence.quiescence,s->timer_tickets);
  if(!s->timers_staged)return false;
 }
 return true;
}
static bool native_read(void *p,uint32_t *table,c3_sched_route_image_t *image)
{
 c3_sched_route_handoff_native_t *s=p;
 if(!ready(s)||table!=&s->transaction.observed_table||image!=&s->transaction.observed)return false;
 uintptr_t at=current();const c3_sched_route_handoff_config_t *c=&s->transaction.config;
 if(at!=c->original_table&&at!=c->replacement_table)return false;
 const volatile uint32_t *words=(const volatile uint32_t *)at;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_WORDS;i++)image->words[i]=words[i];
 if(current()!=at||!ready(s))return false;
 *table=(uint32_t)at;return true;
}
static bool native_publish(void *p,uint32_t expected,uint32_t replacement)
{
 c3_sched_route_handoff_native_t *s=p;
 const c3_sched_route_handoff_config_t *c=&s->transaction.config;
 if(!ready(s)||!s->timers_staged||current()!=expected)return false;
 if(s->retiring) {
  if(!s->activated||!s->timers_transferred||s->restore_attempted||
     expected!=c->replacement_table||replacement!=c->original_table||
     s->bootstrap->complete||s->bootstrap->release_completed!=C3_BOOTSTRAP_REMOVE||
     !stock_image_matches(c))return false;
  s->restore_attempted=true;
 } else if(expected==c->replacement_table&&replacement==c->original_table) {
  if(!abortable(s)||s->restore_attempted||!stock_image_matches(c))return false;
  s->restore_attempted=true;
 } else {
  if(s->store_attempted||expected!=c->original_table||replacement!=c->replacement_table)return false;
  s->store_attempted=true;
 }
 __asm__ volatile("fence rw,rw":::"memory");
 *(uintptr_t *volatile *)&r_ip_funcs_p=(uintptr_t *)(uintptr_t)replacement;
 __asm__ volatile("fence rw,rw":::"memory");
 return current()==replacement&&ready(s);
}
static bool native_activate(void *p,uint32_t generation)
{
 c3_sched_route_handoff_native_t *s=p;
 if(!ready(s)||s->activated||!s->store_attempted||generation!=s->transaction.config.generation||
    current()!=s->transaction.config.replacement_table)return false;
 c3_sched_route_timer_evidence_t evidence={0};
 if(!s->timers_staged||!timer_proof(s,true,&evidence)||
    s->engine->hs_owner.ticket!=s->timer_tickets[0].ticket-1u||
    s->engine->hus_owner.ticket!=s->timer_tickets[1].ticket-1u||
    !c3_sched_timer_pair_complete(&s->staged_timers[0],&s->staged_timers[1],
     s->timer_tickets,evidence.quiescence,true))return false;
 s->engine->hs_owner=s->staged_timers[0];
 s->engine->hus_owner=s->staged_timers[1];
 s->hs_epoch=s->engine->hs_owner.epoch;
 s->hus_epoch=s->engine->hus_owner.epoch;
 s->timers_transferred=true;
 if(!ready(s))return false;
 s->bindings_prepare_started=true;
 if(!s->prepare_bindings(s->bindings_context,s->engine,generation))return false;
 s->bindings_prepare_completed=true;
 if(!ready(s)||
    current()!=s->transaction.config.replacement_table||
    !c3_sched_entry_bootstrap_activate(s->bootstrap,s->engine,generation)||!ready(s))return false;
 s->activated=true;
 return ready(s);
}
bool c3_sched_route_handoff_native_prepare(c3_sched_route_handoff_native_t *s,
 const c3_sched_route_image_t *baseline,uint32_t original,const c3_sched_entry_catalog_t *expected,
 const c3_sched_entry_catalog_t *replacement,const c3_sched_route_bundle_t *bundle)
{
 if(!task()||!memory(s)||s->prepared||s->store_attempted||s->transaction.state!=C3_ROUTE_NEW||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED||!c3_sched_init_entry_idle(s->engine)||
    !native_timers(s->engine)||s->timers_transferred||s->activated||
    s->bindings_prepare_started||s->bindings_prepare_completed)return false;
 c3_sched_route_handoff_config_t c={.baseline=baseline,.expected=expected,.replacement=replacement,
  .bundle=bundle,.original_table=original,.replacement_table=(uint32_t)(uintptr_t)bundle,
  .generation=s->engine->bridge.events.generation,.preserve_rom_hook=s->bootstrap->preserve_rom_hook,
  .driver={s,native_qualify,native_read,native_publish,native_activate}};
 /* image is first member, but validate the actual named member address too. */
 if(!regions(s,&c))return false;
 if(c.preserve_rom_hook) {
  if(!executable((uintptr_t)s->qualify_rom_hook)||
     !c3_sched_entry_catalog_native_collect_rom(&s->discovered,expected))return false;
 } else if(!c3_sched_entry_catalog_native_collect(&s->discovered))return false;
 for(unsigned i=0;i<C3_SCHED_ROUTE_IMAGE_REQUIRED;i++)
  if(s->discovered.core[i].target!=replacement->core[i].target||s->discovered.core[i].offset!=replacement->core[i].offset)return false;
 for(unsigned i=0;i<C3_SCHED_ENTRY_PROGRAMMER_COUNT;i++)
  if(s->discovered.programmer[i].target!=replacement->programmer[i].target||s->discovered.programmer[i].offset!=replacement->programmer[i].offset)return false;
 if(!c3_sched_route_handoff_prepare(&s->transaction,&c))return false;
 s->hs_epoch=s->engine->hs_owner.epoch;s->hus_epoch=s->engine->hus_owner.epoch;
 s->modules=(uintptr_t)*(uintptr_t *volatile *)&r_modules_funcs_p;
 s->prepared_providers=(c3_sched_route_native_providers_t){
  .context=s->context,.bindings_context=s->bindings_context,.bootstrap=s->bootstrap,
  .engine=s->engine,.qualify=s->qualify,.qualify_rom_hook=s->qualify_rom_hook,
  .timer_evidence=s->timer_evidence,.prepare_bindings=s->prepare_bindings};
 s->prepared=true;return true;
}
bool c3_sched_route_handoff_native_install(c3_sched_route_handoff_native_t *s)
{
 if(!task()||!memory(s)||!s->prepared||s->store_attempted||s->transaction.state!=C3_ROUTE_READY)return false;
 c3_sched_engine_t *engine=s->engine;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 c3_sched_route_result_t result=ready(s)?c3_sched_route_handoff_run(&s->transaction):C3_ROUTE_REFUSED;
 if(result==C3_ROUTE_UNCONFIRMED&&abortable(s)&&
    c3_sched_route_handoff_abort_install(&s->transaction)==C3_ROUTE_CONFIRMED)
  result=C3_ROUTE_REFUSED;
 if(result==C3_ROUTE_UNCONFIRMED) {
  s->uncertain=true;engine->fault=true;engine->hs_owner.uncertain=true;engine->hus_owner.uncertain=true;
  __builtin_trap(); /* never resume or roll back an unconfirmed publication */
 }
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 return result==C3_ROUTE_CONFIRMED;
}
bool c3_sched_route_handoff_native_retire(c3_sched_route_handoff_native_t *s)
{
 if(!task()||!memory(s)||!s->prepared||!s->activated||s->retiring||
    s->restore_attempted||s->transaction.state!=C3_ROUTE_INSTALLED)return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);__asm__ volatile("":::"memory");
 s->retiring=true;
 c3_sched_route_result_t result=ready(s)?
  c3_sched_route_handoff_retire(&s->transaction,native_deactivate):C3_ROUTE_REFUSED;
 if(result==C3_ROUTE_UNCONFIRMED) {
  s->uncertain=true;s->engine->fault=true;
  s->engine->hs_owner.uncertain=true;s->engine->hus_owner.uncertain=true;
  __builtin_trap();
 }
 s->retiring=false;
 __asm__ volatile("":::"memory");RV_SET_CSR(mstatus,saved&MSTATUS_MIE);__asm__ volatile("":::"memory");
 return result==C3_ROUTE_CONFIRMED;
}

bool c3_sched_route_handoff_native_can_disable(c3_sched_route_handoff_native_t *s)
{
 if(!task()||!memory(s)||!(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_ENABLED)return false;
 unsigned saved=RV_CLEAR_CSR(mstatus,MSTATUS_MIE);
 __asm__ volatile("":::"memory");
 bool ok=ready(s)&&!s->transaction.busy&&!s->retiring&&!s->activated&&!s->timers_transferred&&
  s->transaction.state==C3_ROUTE_RETIRED&&s->restore_attempted&&
  current()==s->transaction.config.original_table&&stock_image_matches(&s->transaction.config)&&
  current()==s->transaction.config.original_table;
 __asm__ volatile("":::"memory");
 RV_SET_CSR(mstatus,saved&MSTATUS_MIE);
 __asm__ volatile("":::"memory");
 return ok;
}

#else
bool c3_sched_route_handoff_native_prepare(c3_sched_route_handoff_native_t *s,
 const c3_sched_route_image_t *baseline,uint32_t original,const c3_sched_entry_catalog_t *expected,
 const c3_sched_entry_catalog_t *replacement,const c3_sched_route_bundle_t *bundle)
{(void)s;(void)baseline;(void)original;(void)expected;(void)replacement;(void)bundle;return false;}
bool c3_sched_route_handoff_native_install(c3_sched_route_handoff_native_t *s){(void)s;return false;}
bool c3_sched_route_handoff_native_retire(c3_sched_route_handoff_native_t *s){(void)s;return false;}
bool c3_sched_route_handoff_native_can_disable(c3_sched_route_handoff_native_t *s){(void)s;return false;}
#endif
