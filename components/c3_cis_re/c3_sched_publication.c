#include "c3_sched_publication.h"
#include "c3_sched_rt.h"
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
static C3_SCHED_RT const c3_sched_event_t *find_bridge_event(const c3_sched_bridge_t *b,c3_sched_key_t k)
{
 if(k.generation!=b->events.generation||!k.id)return NULL;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *ev=&b->events.events[i];
  if(ev->used&&ev->key.id==k.id)return ev;
 }
 return NULL;
}
static C3_SCHED_RT uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT void split_hus(uint64_t hus,uint32_t *coarse,uint32_t *fine)
{
 uint32_t hi=(uint32_t)(hus>>16);
 uint32_t q_hi=hi/625u,r_hi=hi%625u;
 uint32_t rem=(r_hi<<16)|(uint32_t)(hus&0xffffu);
 uint32_t q_lo=rem/625u;
 *coarse=(q_hi<<16)+q_lo;
 *fine=rem-q_lo*625u;
}
static C3_SCHED_RT void put(uint8_t *p,uint32_t v)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static C3_SCHED_RT bool key(c3_sched_key_t a,c3_sched_key_t b)
{return a.id==b.id&&a.generation==b.generation;}
static C3_SCHED_RT const c3_sched_engine_record_t *record(const c3_sched_engine_t *e,c3_sched_key_t k)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->records[i].used&&key(e->records[i].admission.key,k))return &e->records[i];return NULL;}
static C3_SCHED_RT int index_id(const c3_sched_publication_plan_t *p,uint32_t id)
{for(unsigned i=0;i<p->count;i++)if(p->nodes[i].key.id==id)return (int)i;return -1;}
static C3_SCHED_RT bool linked(c3_sched_publication_plan_t *p,const c3_iso_shadow_node_t *nodes,unsigned count,unsigned root)
{
 for(unsigned i=0;i<count;i++) {
  int at=index_id(p,nodes[i].id);if(at<0)return false;
  uint32_t next=0;
  if(i+1<count){int n=index_id(p,nodes[i+1].id);if(n<0)return false;next=(uint32_t)p->nodes[n].cookie;}
  put(p->nodes[at].after,next);
  if(!i)put(p->after+root,(uint32_t)p->nodes[at].cookie);
  if(i+1==count)put(p->after+root+4,(uint32_t)p->nodes[at].cookie);
 }
 return true;
}
C3_SCHED_RT bool c3_sched_publication_build(const c3_sched_engine_t *e,const uint8_t roots[20],
 const c3_sched_publication_source_t *sources,unsigned count,c3_sched_publication_plan_t *p)
{
 if(!e||!roots||!p||count>C3_ISO_SCHED_CAPACITY||(count&&!sources)||
    overlap(e,sizeof *e,p,sizeof *p)||overlap(roots,20,p,sizeof *p)||
    (count&&(overlap(sources,count*sizeof *sources,p,sizeof *p)||overlap(sources,count*sizeof *sources,e,sizeof *e)))||
    !c3_sched_engine_valid(e)||e->fault||
    !c3_sched_timer_owner_matches(&e->hs_owner,e->hs_owner.epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,e->hus_owner.epoch,C3_TIMER_COMPONENT))return false;
 const c3_iso_shadow_calendar_t *c=&e->bridge.calendar;
 unsigned expected=c->count+c->cancel_count+(c->event_live&&c->arbiter_owned?1u:0u);
 if(count!=expected)return false;
 *p=(c3_sched_publication_plan_t){.generation=e->bridge.events.generation,.revision=c->revision,
  .hs_epoch=e->hs_owner.epoch,.hus_epoch=e->hus_owner.epoch,.count=(uint8_t)count};
 for(unsigned i=0;i<20;i++)p->before[i]=roots[i];
 for(unsigned i=0;i<count;i++) {
  const c3_sched_publication_source_t *s=&sources[i];
  const c3_sched_event_t *event=find_bridge_event(&e->bridge,s->key);
  const c3_sched_engine_record_t *r=record(e,s->key);c3_sched_native_event_t raw;
  if(!r||!s->cookie||s->cookie>UINT32_MAX||(s->cookie&3u)||s->cookie!=r->admission.producer_cookie||
     !event||!(event->owners&C3_SCHED_OWNER_ARBITER)||event->uncertain||
     !c3_sched_native_event_decode(s->raw,sizeof s->raw,&raw)||
     raw.start_callback_raw!=r->admission.submitted.start_callback_raw||raw.cancel_callback_raw!=r->admission.submitted.cancel_callback_raw||
     raw.opaque23_raw!=r->admission.submitted.opaque23_raw||raw.opaque28_raw!=r->admission.submitted.opaque28_raw||
     raw.latest_coarse_raw!=r->admission.submitted.latest_coarse_raw)return false;
  for(unsigned j=0;j<i;j++)if(key(s->key,sources[j].key)||s->cookie==sources[j].cookie||
     overlap((void *)s->cookie,36,(void *)sources[j].cookie,36))return false;
  c3_sched_publication_node_t *n=&p->nodes[i];n->key=s->key;n->cookie=s->cookie;
  for(unsigned b=0;b<36;b++)n->before[b]=n->after[b]=s->raw[b];
  uint32_t sc,sf;split_hus(r->current.start_hus,&sc,&sf);
  put(n->after+4,sc);put(n->after+8,sf);
  put(n->after+16,r->current.duration_hus);n->after[20]=(uint8_t)r->retry_options;
  n->after[21]=(uint8_t)(r->retry_options>>8);n->after[22]=r->current.priority;
 }
 if(!linked(p,c->pending,c->count,0)||!linked(p,c->canceled,c->cancel_count,12))return false;
 if(c->event_live&&c->arbiter_owned) {
  int at=index_id(p,c->active.id);if(at<0)return false;
  put(p->after+8,(uint32_t)p->nodes[at].cookie);
 }
 return true;
}
C3_SCHED_RT bool c3_sched_publication_valid(const c3_sched_engine_t *e,const c3_sched_publication_plan_t *p)
{
 if(!e||!p||p->count>C3_ISO_SCHED_CAPACITY||!c3_sched_engine_valid(e)||e->fault||
    p->generation!=e->bridge.events.generation||p->revision!=e->bridge.calendar.revision||
    !c3_sched_timer_owner_matches(&e->hs_owner,p->hs_epoch,C3_TIMER_COMPONENT)||
    !c3_sched_timer_owner_matches(&e->hus_owner,p->hus_epoch,C3_TIMER_COMPONENT))return false;
 /* Validate by model membership and links without building a large ISR local. */
 const c3_iso_shadow_calendar_t *c=&e->bridge.calendar;
 if(p->count!=(unsigned)c->count+c->cancel_count+(c->event_live&&c->arbiter_owned?1u:0u))return false;
 uint8_t roots[20]={0};
 for(unsigned list=0;list<2;list++) {
  unsigned count=list?c->cancel_count:c->count,offset=list?12:0;
  const c3_iso_shadow_node_t *nodes=list?c->canceled:c->pending;
  for(unsigned i=0;i<count;i++) {
   int at=index_id(p,nodes[i].id);if(at<0)return false;
   int next=i+1<count?index_id(p,nodes[i+1].id):-1;if(i+1<count&&next<0)return false;
   uint8_t expected[4];put(expected,next<0?0:(uint32_t)p->nodes[next].cookie);
   if(!equal(p->nodes[at].after,expected,4))return false;
   if(!i)put(roots+offset,(uint32_t)p->nodes[at].cookie);
   if(i+1==count)put(roots+offset+4,(uint32_t)p->nodes[at].cookie);
  }
 }
 if(c->event_live&&c->arbiter_owned){int at=index_id(p,c->active.id);if(at<0)return false;put(roots+8,(uint32_t)p->nodes[at].cookie);}
 if(!equal(roots,p->after,20))return false;
 if(c->event_live&&c->arbiter_owned) {
  int at=index_id(p,c->active.id);
  if(at<0||!equal(p->nodes[at].before,p->nodes[at].after,4))return false;
 }
 for(unsigned i=0;i<p->count;i++) {
  const c3_sched_publication_node_t *n=&p->nodes[i];const c3_sched_engine_record_t *r=record(e,n->key);
  const c3_sched_event_t *event=find_bridge_event(&e->bridge,n->key);
  if(!r||n->key.generation!=p->generation||n->cookie!=r->admission.producer_cookie||!n->cookie||n->cookie>UINT32_MAX||(n->cookie&3u)||
     !event||!(event->owners&C3_SCHED_OWNER_ARBITER))return false;
  for(unsigned j=0;j<i;j++)if(n->cookie==p->nodes[j].cookie||key(n->key,p->nodes[j].key)||overlap((void *)n->cookie,36,(void *)p->nodes[j].cookie,36))return false;
  c3_sched_native_event_t raw;
  if(!c3_sched_native_event_decode(n->after,36,&raw)||raw.timing.start_hus!=r->current.start_hus||raw.timing.duration_hus!=r->current.duration_hus||
     raw.timing.priority!=r->current.priority||raw.options_raw!=r->retry_options||
     raw.start_callback_raw!=r->admission.submitted.start_callback_raw||raw.cancel_callback_raw!=r->admission.submitted.cancel_callback_raw||
     raw.latest_coarse_raw!=r->admission.submitted.latest_coarse_raw||raw.opaque23_raw!=r->admission.submitted.opaque23_raw||raw.opaque28_raw!=r->admission.submitted.opaque28_raw)return false;
  for(unsigned b=0;b<36;b++)if(!(b<12||(b>=16&&b<=22))&&n->before[b]!=n->after[b])return false;
 }
 return true;
}
C3_SCHED_RT bool c3_sched_publication_init(c3_sched_publication_t *s,const c3_sched_engine_t *e,const uint8_t roots[20])
{
 if(!s||!e||!roots||s->initialized||s->busy||s->uncertain||overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,roots,20)||
    !c3_sched_engine_valid(e)||e->fault||e->bridge.calendar.count||e->bridge.calendar.cancel_count||e->bridge.calendar.event_live||e->bridge.calendar.callback_pending)return false;
 for(unsigned i=0;i<20;i++)if(roots[i])return false;
 s->generation=e->bridge.events.generation;s->initialized=true;return true;
}
static C3_SCHED_RT c3_sched_engine_record_t *record_mut(c3_sched_engine_t *e,c3_sched_key_t k)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(e->records[i].used&&key(e->records[i].admission.key,k))return &e->records[i];return NULL;}
static C3_SCHED_RT bool absorb_acl_duration(c3_sched_engine_t *e,const c3_sched_publication_source_t *sources,unsigned count)
{
 for(unsigned i=0;i<count;i++) {
  const c3_sched_engine_record_t *r=record_mut(e,sources[i].key);
  if(!r)return false;
  uint32_t dur=get(sources[i].raw+16);
  if(dur!=r->current.duration_hus&&!c3_sched_engine_sync_acl_duration(e,sources[i].key,dur))return false;
 }
 return true;
}
static C3_SCHED_RT bool plan_unchanged(const c3_sched_publication_plan_t *p)
{
 if(!equal(p->before,p->after,20))return false;
 for(unsigned i=0;i<p->count;i++)if(!equal(p->nodes[i].before,p->nodes[i].after,36))return false;
 return true;
}
static C3_SCHED_RT bool fault(c3_sched_publication_t *s,c3_sched_engine_t *e)
{s->uncertain=true;s->busy=false;e->fault=true;e->hs_owner.uncertain=true;e->hus_owner.uncertain=true;return false;}
C3_SCHED_RT bool c3_sched_publication_sync(c3_sched_publication_t *s,c3_sched_engine_t *e,const c3_sched_publication_driver_t *d)
{
 if(!s||!e||!d||!d->read||!d->write||!s->initialized||s->busy||s->uncertain||s->commits==UINT32_MAX||
    s->generation!=e->bridge.events.generation||overlap(s,sizeof *s,e,sizeof *e)||overlap(s,sizeof *s,d,sizeof *d)||overlap(e,sizeof *e,d,sizeof *d))return false;
 c3_sched_publication_driver_t driver=*d;s->busy=true;unsigned count=0;
 if(!driver.read(driver.context,s->roots,s->sources,C3_ISO_SCHED_CAPACITY,&count)||!equal(s->roots,s->expected,20)||
    !absorb_acl_duration(e,s->sources,count)||
    !c3_sched_publication_build(e,s->roots,s->sources,count,&s->plan)||!c3_sched_publication_valid(e,&s->plan))return fault(s,e);
 if(plan_unchanged(&s->plan)){s->commits++;s->busy=false;return true;}
 if(!driver.write(driver.context,&s->plan)||!driver.read(driver.context,s->roots,s->sources,C3_ISO_SCHED_CAPACITY,&count)||
    count!=s->plan.count||!equal(s->roots,s->plan.after,20)||!c3_sched_publication_valid(e,&s->plan))return fault(s,e);
 for(unsigned i=0;i<count;i++) {
  bool found=false;
  for(unsigned j=0;j<count;j++)if(key(s->sources[i].key,s->plan.nodes[j].key)&&s->sources[i].cookie==s->plan.nodes[j].cookie&&equal(s->sources[i].raw,s->plan.nodes[j].after,36))found=true;
  if(!found)return fault(s,e);
  for(unsigned j=0;j<i;j++)if(key(s->sources[i].key,s->sources[j].key))return fault(s,e);
 }
 for(unsigned i=0;i<20;i++)s->expected[i]=s->roots[i];
 s->commits++;s->busy=false;return true;
}
