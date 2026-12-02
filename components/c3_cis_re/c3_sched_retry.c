#include "c3_sched_rt.h"
#include "c3_sched_retry.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return an&&bn&&(x<=y?y-x<an:x-y<bn);}
static C3_SCHED_RT void  split_hus(uint64_t hus,uint32_t *coarse,uint32_t *fine)
{
 uint32_t hi=(uint32_t)(hus>>16);
 uint32_t q_hi=hi/625u,r_hi=hi%625u;
 uint32_t rem=(r_hi<<16)|(uint32_t)(hus&0xffffu);
 uint32_t q_lo=rem/625u;
 *coarse=(q_hi<<16)+q_lo;
 *fine=rem-q_lo*625u;
}
static C3_SCHED_RT bool  keyeq(c3_sched_key_t a,c3_sched_key_t b)
{return a.generation==b.generation&&a.id==b.id;}
static C3_SCHED_RT c3_sched_event_t * event(c3_sched_bridge_t *b,uint32_t id)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(b->events.events[i].used&&b->events.events[i].key.id==id)return &b->events.events[i];return NULL;}
static C3_SCHED_RT bool  fill(c3_sched_bridge_t *b,const c3_iso_shadow_node_t *node,
 const c3_sched_retry_metadata_t *m,unsigned n,c3_iso_shadow_retry_node_t *out)
{
 c3_sched_event_t *e=event(b,node->id);
 if(!e||e->owners!=C3_SCHED_OWNER_ARBITER||e->uncertain)return false;
 for(unsigned i=0;i<n;i++)if(keyeq(e->key,m[i].key)) {
  if(m[i].latest_coarse>0x0fffffffu)return false;
  *out=(c3_iso_shadow_retry_node_t){*node,m[i].options,m[i].latest_coarse};return true;
 }
 return false;
}
C3_SCHED_RT c3_sched_retry_status_t  c3_sched_retry_apply(c3_sched_bridge_t *b,c3_sched_key_t inserted,
 const c3_sched_retry_metadata_t *m,unsigned n,c3_sched_retry_evidence_t proof,
 c3_sched_retry_result_t *out,c3_sched_retry_workspace_t *w)
{
 if(proof!=C3_SCHED_RETRY_PASS_ROM_REV3)return C3_SCHED_RETRY_UNSUPPORTED;
 if(!b||!m||!out||!w||!n||n>C3_ISO_SCHED_CAPACITY)return C3_SCHED_RETRY_INVALID;
 const void *regions[]={b,m,out,w};size_t sizes[]={sizeof *b,n*sizeof *m,sizeof *out,sizeof *w};
 for(unsigned i=0;i<4;i++)for(unsigned j=0;j<i;j++)if(overlap(regions[i],sizes[i],regions[j],sizes[j]))return C3_SCHED_RETRY_INVALID;
 if(!c3_sched_bridge_valid(b)||inserted.generation!=b->events.generation||
    (b->calendar.dispatch_open!=b->calendar.callback_pending)||
    (b->calendar.dispatch_open&&b->calendar.dispatch_remaining>b->calendar.cancel_count)||
    b->calendar.revision==UINT32_MAX)return C3_SCHED_RETRY_INVALID;
 unsigned keep=b->calendar.dispatch_open?b->calendar.dispatch_remaining:0u;
 unsigned base=0;while(base<b->calendar.count&&b->calendar.pending[base].id!=inserted.id)base++;
 if(base==b->calendar.count||n!=(unsigned)b->calendar.count-base+(b->calendar.cancel_count-keep))return C3_SCHED_RETRY_INVALID;
 for(unsigned i=0;i<n;i++)for(unsigned j=0;j<i;j++)if(keyeq(m[i].key,m[j].key))return C3_SCHED_RETRY_INVALID;
 w->bridge=*b;unsigned pc=b->calendar.count-base,dc=b->calendar.cancel_count-keep;
 for(unsigned i=0;i<pc;i++)if(!fill(&w->bridge,&b->calendar.pending[base+i],m,n,&w->pending[i]))return C3_SCHED_RETRY_INVALID;
 for(unsigned i=0;i<dc;i++)if(!fill(&w->bridge,&b->calendar.canceled[keep+i],m,n,&w->deferred[i]))return C3_SCHED_RETRY_INVALID;
 if(!c3_iso_shadow_retry_build(w->pending,pc,w->deferred,dc,&w->pass,w->blockers))return C3_SCHED_RETRY_INVALID;
 c3_iso_shadow_calendar_t *c=&w->bridge.calendar;
 c->count=(uint8_t)(base+w->pass.pending_count);c->cancel_count=(uint8_t)(keep+w->pass.deferred_count);
 for(unsigned i=0;i<w->pass.pending_count;i++)c->pending[base+i]=w->pass.pending[i].node;
 for(unsigned i=0;i<w->pass.deferred_count;i++)c->canceled[keep+i]=w->pass.deferred[i].node;
 for(unsigned i=c->cancel_count;i<b->calendar.cancel_count;i++)c->canceled[i]=(c3_iso_shadow_node_t){0};
 /* Reject any insertion before the preserved prefix that would invalidate its
  * ordering. The underlying pass only knows the inserted-node suffix. */
 for(unsigned i=1;i<c->count;i++) {
  c3_iso_native_relation_t relation;
  uint64_t a=c->pending[i].request.start_hus,b0=c->pending[0].request.start_hus;
  uint64_t distance=a>=b0?a-b0:C3_ISO_SCHED_WRAP-(b0-a);
  if(distance+c->pending[i].request.duration_hus>=C3_ISO_SCHED_WRAP/2u||
   !c3_iso_scheduler_native_conflict(&c->pending[i-1].request,&c->pending[i].request,&relation)||relation!=C3_ISO_REL_BEFORE)return C3_SCHED_RETRY_INVALID;
 }
 c3_sched_retry_result_t *r=&w->result;
 *r=(c3_sched_retry_result_t){.count=(uint8_t)dc,.reinserted=w->pass.reinserted,
  .software_interrupt_needed=w->pass.software_interrupt_needed};
 for(unsigned i=0;i<dc;i++) {
  const c3_iso_shadow_retry_node_t *found=NULL;bool reinserted=false;
  for(unsigned j=0;j<w->pass.pending_count;j++)if(w->pass.pending[j].node.id==w->deferred[i].node.id){found=&w->pass.pending[j];reinserted=true;}
  for(unsigned j=0;j<w->pass.deferred_count;j++)if(w->pass.deferred[j].node.id==w->deferred[i].node.id)found=&w->pass.deferred[j];
  if(!found)return C3_SCHED_RETRY_INVALID;
  c3_sched_event_t *e=event(&w->bridge,found->node.id);if(!e)return C3_SCHED_RETRY_INVALID;
  e->timing=found->node.request;
  uint32_t sc,sf;split_hus(e->timing.start_hus,&sc,&sf);(void)sf;
  r->updates[i]=(c3_sched_retry_update_t){e->key,found->options,sc,e->timing.priority,reinserted};
 }
 ++c->revision;
 if(!c3_sched_bridge_valid(&w->bridge))return C3_SCHED_RETRY_INVALID;
 *b=w->bridge;*out=*r;return C3_SCHED_RETRY_OK;
}
