#include "c3_sched_rt.h"
#include "c3_sched_writeback.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_memory_utils.h"
#endif
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT void  put(uint8_t *p,uint32_t x)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static C3_SCHED_RT bool  same(const c3_iso_sched_request_t *a,const c3_iso_sched_request_t *b)
{return a->start_hus==b->start_hus&&a->duration_hus==b->duration_hus&&a->priority==b->priority&&
 a->token==b->token&&a->bis==b->bis&&a->copy==b->copy&&a->payload_count==b->payload_count;}
C3_SCHED_RT bool  c3_sched_writeback_plan(const c3_sched_bridge_t *b,const c3_sched_native_admission_t *a,
 uint32_t epoch,c3_sched_writeback_plan_t *out)
{
 if(!b||!a||!out||!epoch||overlap(b,sizeof *b,a,sizeof *a)||
    overlap(out,sizeof *out,b,sizeof *b)||overlap(out,sizeof *out,a,sizeof *a)||
    overlap(out,sizeof *out,(const void *)a->producer_cookie,C3_SCHED_NATIVE_PREFIX_BYTES))return false;
 c3_sched_event_t e;
 if(!c3_sched_bridge_lookup(b,a->key,&e)||e.uncertain||e.owners!=C3_SCHED_OWNER_ARBITER||
    e.family!=a->family||e.producer_cookie!=a->producer_cookie||!same(&e.timing,&a->effective)||
    a->submitted.timing.start_hus>=C3_ISO_SCHED_WRAP||
    a->effective.start_hus%625!=a->submitted.timing.start_hus%625||
    a->effective.duration_hus!=a->submitted.timing.duration_hus||
    a->effective.priority!=a->submitted.timing.priority||
    a->submitted.timing.token||a->submitted.timing.bis||a->submitted.timing.copy||
    a->submitted.timing.payload_count)return false;
 bool pending=false;
 for(unsigned i=0;i<b->calendar.count;i++)if(b->calendar.pending[i].id==a->key.id)pending=true;
 if(!pending)return false;
 const c3_sched_native_event_t *s=&a->submitted;
 c3_sched_writeback_plan_t r={.key=a->key,.producer_cookie=a->producer_cookie,
   .revision=b->calendar.revision,.timer_epoch=epoch,
   .replacement_coarse=(uint32_t)(a->effective.start_hus/625)};
 put(r.expected,s->next_raw);put(r.expected+4,(uint32_t)(s->timing.start_hus/625));
 put(r.expected+8,(uint32_t)(s->timing.start_hus%625));put(r.expected+12,s->latest_coarse_raw);
 put(r.expected+16,s->timing.duration_hus);r.expected[20]=(uint8_t)s->options_raw;
 r.expected[21]=(uint8_t)(s->options_raw>>8);r.expected[22]=s->timing.priority;
 r.expected[23]=s->opaque23_raw;put(r.expected+24,s->start_callback_raw);
 put(r.expected+28,s->opaque28_raw);put(r.expected+32,s->cancel_callback_raw);
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_writeback_commit(const c3_sched_bridge_t *b,const c3_sched_native_admission_t *a,
 const c3_sched_timer_owner_t *owner,const c3_sched_writeback_plan_t *p,void *node,size_t n,
 uint32_t nc,uint32_t nf,uint8_t delay)
{
 if(!b||!a||!owner||!p||!node||n<C3_SCHED_NATIVE_PREFIX_BYTES||
    (uintptr_t)node!=p->producer_cookie||((uintptr_t)node&3u)||
    overlap(node,n,b,sizeof *b)||overlap(node,n,a,sizeof *a)||
    overlap(node,n,owner,sizeof *owner)||overlap(node,n,p,sizeof *p)||
    !c3_sched_timer_owner_matches(owner,p->timer_epoch,C3_TIMER_COMPONENT))return false;
#ifdef ESP_PLATFORM
 if((uintptr_t)node>UINTPTR_MAX-(C3_SCHED_NATIVE_PREFIX_BYTES-1)||
    !esp_ptr_in_dram(node)||!esp_ptr_in_dram((const uint8_t *)node+C3_SCHED_NATIVE_PREFIX_BYTES-1))return false;
#endif
 c3_sched_writeback_plan_t fresh;
 if(!c3_sched_writeback_plan(b,a,p->timer_epoch,&fresh)||
    fresh.key.id!=p->key.id||fresh.key.generation!=p->key.generation||
    fresh.producer_cookie!=p->producer_cookie||fresh.revision!=p->revision||
    fresh.replacement_coarse!=p->replacement_coarse||
    memcmp(fresh.expected,p->expected,sizeof p->expected))return false;
 c3_iso_shadow_prepare_t timing;
 if(!c3_iso_shadow_prepare_classify(&a->effective,nc,nf,delay,&timing)||
    timing!=C3_ISO_PREPARE_WAIT||memcmp(node,p->expected,sizeof p->expected))return false;
 /* All refusal paths precede the first byte store. Caller holds serialization
  * over comparison and write; this is not an atomic cross-ISR compare-and-swap. */
 if(a->effective.start_hus!=a->submitted.timing.start_hus)
  put((uint8_t *)node+4,p->replacement_coarse);
 return true;
}

C3_SCHED_RT bool  c3_sched_owned_remove(c3_sched_bridge_t *b,const c3_sched_timer_owner_t *owner,
 uint32_t epoch,uint32_t gen,uint32_t revision,uintptr_t cookie,uint32_t mode,
 c3_sched_remove_result_t *out,c3_sched_bridge_t *w)
{
 if(!b||!owner||!w||!out||b->calendar.revision!=revision||
    overlap(owner,sizeof *owner,b,sizeof *b)||overlap(owner,sizeof *owner,w,sizeof *w)||
    overlap(owner,sizeof *owner,out,sizeof *out)||
    !c3_sched_timer_owner_matches(owner,epoch,C3_TIMER_COMPONENT))return false;
 return c3_sched_bridge_remove(b,gen,cookie,mode,out,w);
}
