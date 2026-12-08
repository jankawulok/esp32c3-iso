#include "c3_sched_bootstrap_services.h"

#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_ROUTE_HANDOFF
#include "esp_memory_utils.h"
#include "esp_attr.h"
#include "c3_sched_alarm_native.h"
#include "c3_sched_timer_native.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "riscv/csr.h"

static bool dram_object(const void *object,size_t size)
{
 uintptr_t start=(uintptr_t)object;
 return start&&!(start&3u)&&start<=UINTPTR_MAX-(size-1)&&
  esp_ptr_in_dram(object)&&esp_ptr_in_dram((const void *)(start+size-1));
}

static bool services_match(const c3_sched_bootstrap_services_t *s)
{
 const c3_sched_entry_bootstrap_t *entries=s->entries;
 /* Entry preflight also authenticates the shared engine and all adapter
  * relationships. Here validate exact storage for the services we prepare. */
 if(!dram_object(entries,sizeof *entries)||
    !dram_object(entries->remove,sizeof *entries->remove)||
    !dram_object(entries->runtime,sizeof *entries->runtime)||
    !dram_object(entries->runtime->callbacks,sizeof *entries->runtime->callbacks)||
    !dram_object(entries->runtime->finish,sizeof *entries->runtime->finish)||
    !dram_object(entries->runtime->finish_io,sizeof *entries->runtime->finish_io)||
    !dram_object(entries->runtime->finish_io->callback,
                 sizeof *entries->runtime->finish_io->callback))return false;
 const c3_sched_remove_native_t *remove=entries->remove;
 return remove->allow_task_excluded==s->timers.allow_task_excluded&&
  remove->allow_task_excluded==s->publication_native.allow_task_excluded&&
  remove->allow_task_excluded==s->auxiliary_native.allow_task_excluded&&
  remove->clock==&s->clock&&remove->timer==&s->hus&&
  entries->runtime->hs==&s->hs&&entries->runtime->hus==&s->hus&&
  entries->runtime->callbacks->capture==&s->capture&&
  entries->runtime->finish_io->capture==&s->capture&&
  entries->runtime->finish_io->callback->engine==remove->engine&&
  entries->runtime->finish_io->callback->clock==&s->clock&&
  remove->arbiter==&s->publication&&remove->arbiter_driver==&s->publication_driver&&
  remove->aux==&s->auxiliary&&remove->aux_driver==&s->auxiliary_driver;
}

bool c3_sched_bootstrap_services_shape_valid(const c3_sched_bootstrap_services_t *s)
{
 return dram_object(s,sizeof *s)&&services_match(s);
}

bool IRAM_ATTR c3_sched_bootstrap_services_prepare(void *context,c3_sched_engine_t *engine,uint32_t generation)
{
 c3_sched_bootstrap_services_t *s=context;
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||(RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !c3_sched_bootstrap_services_shape_valid(s)||!dram_object(engine,sizeof *engine)||s->attempted||
    s->complete||!s->verify_capture||!s->verify_images||
    !c3_sched_init_entry_empty(engine)||engine->bridge.events.generation!=generation)return false;
 s->attempted=true;
 const uint32_t hs_epoch=engine->hs_owner.epoch,hus_epoch=engine->hus_owner.epoch;
 if(!s->verify_images(s->capture_context,s->arbiter_roots,&s->auxiliary_image)||
    (RV_READ_CSR(mstatus)&MSTATUS_MIE)||
    !c3_sched_aux_import_empty(engine,&s->auxiliary_image)||!c3_sched_init_entry_empty(engine)||
    !c3_sched_publication_init(&s->publication,engine,s->arbiter_roots)||
    !c3_sched_aux_init(&s->auxiliary,engine,&s->auxiliary_image)||
    !c3_sched_rt_clock_native_prepare(&s->clock,&engine->hs_owner,hs_epoch,
                                     &engine->hus_owner,hus_epoch,s->clock_routes)||
    !c3_sched_rt_timers_native_bind(&s->timers,&s->clock,&s->hs,&s->hus)||
    !c3_sched_program_capture_native_prepare(&s->capture,engine,&s->clock,
                                             s->capture_context,s->verify_capture))return false;
 s->publication_native.engine=engine;
 s->publication_native.clock=&s->clock;
 s->auxiliary_native.engine=engine;
 s->auxiliary_native.clock=&s->clock;
 if(!c3_sched_publication_native_bind(&s->publication_native,&s->publication_driver)||
    !c3_sched_aux_native_bind(&s->auxiliary_native,&s->auxiliary_driver)||
    !s->verify_images(s->capture_context,s->publication.expected,&s->auxiliary.expected)||
    (RV_READ_CSR(mstatus)&MSTATUS_MIE)||!services_match(s)||
    !c3_sched_init_entry_empty(engine)||engine->bridge.events.generation!=generation||
    engine->hs_owner.epoch!=hs_epoch||engine->hus_owner.epoch!=hus_epoch)return false;
 s->complete=true;
 return true;
}
static bool overlaps(const void *a,size_t a_size,const void *b,size_t b_size)
{
 uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
 return x<=y?y-x<a_size:x-y<b_size;
}

static bool timer_source_ready(const c3_sched_engine_t *engine,uint32_t hs_epoch,uint32_t hus_epoch,
 c3_timer_owner_t owner)
{
 return !(RV_READ_CSR(mstatus)&MSTATUS_MIE)&&c3_sched_init_entry_idle(engine)&&
  c3_sched_timer_owner_matches(&engine->hs_owner,hs_epoch,owner)&&
  c3_sched_timer_owner_matches(&engine->hus_owner,hus_epoch,owner);
}

static bool lifecycle_receipt(const c3_sched_timer_quiescence_t *proof,uint32_t epoch)
{
 return proof->epoch==epoch&&proof->complete&&proof->serialized&&proof->producer_frozen&&
  proof->irq_quiescent&&proof->callbacks_quiescent&&proof->programmer_empty&&proof->calendar_empty;
}

bool c3_sched_bootstrap_timer_capture(void *context,bool after,c3_sched_route_timer_evidence_t *out)
{
 const c3_sched_bootstrap_timer_source_t *source=context;
 if(xPortInIsrContext()||!xTaskGetCurrentTaskHandle()||
    !dram_object(source,sizeof *source)||!dram_object(out,sizeof *out)||
    !dram_object(source->engine,sizeof *source->engine)||!source->verify||
    overlaps(out,sizeof *out,source,sizeof *source)||
    overlaps(out,sizeof *out,source->engine,sizeof *source->engine))return false;
 const c3_sched_engine_t *engine=source->engine;
 void *verify_context=source->context;
 bool (*verify)(void *,bool,c3_sched_timer_quiescence_t [2])=source->verify;
 const uint32_t hs_epoch=engine->hs_owner.epoch,hus_epoch=engine->hus_owner.epoch;
 const uint32_t generation=engine->bridge.events.generation;
 const c3_timer_owner_t owner=engine->hs_owner.owner;
 /* The route image is already restored when the final retirement read
  * runs. Both software owners still belong to the component until that
  * read succeeds. Route identity and timer ownership are separate. */
 if(owner!=C3_TIMER_NATIVE&&owner!=C3_TIMER_COMPONENT)return false;
 c3_sched_route_timer_evidence_t captured={0};
 c3_sched_timer_quiescence_t before[2]={0};
 if(!timer_source_ready(engine,hs_epoch,hus_epoch,owner)||
    !verify(verify_context,after,before)||
    !lifecycle_receipt(&before[0],hs_epoch)||!lifecycle_receipt(&before[1],hus_epoch)||
    !timer_source_ready(engine,hs_epoch,hus_epoch,owner)||
    !c3_sched_alarm_native_readback(NULL,&captured.hs)||
    !c3_sched_timer_native_readback(NULL,&captured.hus)||
    !verify(verify_context,after,captured.quiescence)||
    !lifecycle_receipt(&captured.quiescence[0],hs_epoch)||
    !lifecycle_receipt(&captured.quiescence[1],hus_epoch)||
    !timer_source_ready(engine,hs_epoch,hus_epoch,owner)||
    source->engine!=engine||source->verify!=verify||source->context!=verify_context||
    engine->bridge.events.generation!=generation)return false;
 const c3_iso_timer_target_t disabled={.coarse=UINT32_MAX,.fine=0};
 if(!c3_sched_alarm_readback_matches(&captured.hs,UINT32_MAX)||
    !c3_sched_timer_readback_matches(&captured.hus,disabled))return false;
 for(unsigned timer=0;timer<2;timer++) {
  captured.quiescence[timer].timer_disabled=true;
  captured.quiescence[timer].sleep_mirror_disabled=true;
 }
 *out=captured;
 return true;
}
#else
bool c3_sched_bootstrap_services_shape_valid(const c3_sched_bootstrap_services_t *s)
{(void)s;return false;}

bool c3_sched_bootstrap_services_prepare(void *context,c3_sched_engine_t *engine,uint32_t generation)
{
 (void)context;
 (void)engine;
 (void)generation;
 return false;
}
bool c3_sched_bootstrap_timer_capture(void *context,bool after,c3_sched_route_timer_evidence_t *out)
{
 (void)context;
 (void)after;
 (void)out;
 return false;
}
#endif
