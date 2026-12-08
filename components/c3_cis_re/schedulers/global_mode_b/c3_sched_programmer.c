#include "c3_sched_rt.h"
#include "c3_sched_programmer.h"
#include <stddef.h>
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  geometry(c3_queue_retirement_t s)
{return s.consumer<16&&s.producer<16&&s.count<=16&&s.producer==((s.consumer+s.count)&15);}
static C3_SCHED_RT bool  keyeq(c3_sched_key_t a,c3_sched_key_t b)
{return a.id==b.id&&a.generation==b.generation;}
static C3_SCHED_RT bool  valid(c3_sched_program_lease_t x)
{return x.key.id&&x.key.generation&&x.callback&&x.backing;}
C3_SCHED_RT bool  c3_sched_programmer_publish(c3_sched_programmer_t *p,const c3_sched_events_t *r,
 c3_sched_program_lease_t x,c3_queue_retirement_t a,c3_queue_retirement_t b)
{
 if(!p||!r||overlap(p,sizeof *p,r,sizeof *r)||!valid(x)||!geometry(a)||!geometry(b)||a.valid!=0||b.valid!=1||
    a.count>=16||b.count!=a.count+1||b.consumer!=a.consumer||
    b.producer!=((a.producer+1)&15)||p->slots[a.producer].used||
    r->generation!=x.key.generation)return false;
 bool owned=false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *e=&r->events[i];
  if(e->used&&keyeq(e->key,x.key)&&!e->uncertain&&
     (e->owners&C3_SCHED_OWNER_PROGRAMMER))owned=true;
 }
 if(!owned)return false;
 for(unsigned i=0;i<16;i++)if(p->slots[i].used&&
    (keyeq(p->slots[i].key,x.key)||p->slots[i].backing==x.backing))return false;
 x.used=true;p->slots[a.producer]=x;return true;
}
C3_SCHED_RT bool  c3_sched_programmer_pop(c3_sched_programmer_t *p,c3_sched_program_lease_t x,
 c3_queue_retirement_t a,c3_queue_retirement_t b)
{
 if(!p||!valid(x)||!c3_queue_retirement_matches(a,b))return false;
 c3_sched_program_lease_t *held=&p->slots[a.consumer];
 if(!held->used||!keyeq(held->key,x.key)||held->callback!=x.callback||
    held->backing!=x.backing||held->token!=x.token||held->coarse_raw!=x.coarse_raw)return false;
 *held=(c3_sched_program_lease_t){0};return true;
}
C3_SCHED_RT bool  c3_sched_programmer_empty(const c3_sched_programmer_t *p)
{if(!p)return false;for(unsigned i=0;i<16;i++)if(p->slots[i].used)return false;return true;}

static C3_SCHED_RT bool  entry_matches(c3_sched_program_lease_t x,const c3_sched_program_observation_t *o)
{return o&&o->change==C3_PROGRAM_OBS_ONE&&o->slot<16&&x.callback==o->entry.callback_raw&&
 x.token==o->entry.token_raw&&x.coarse_raw==o->entry.coarse_raw;}
C3_SCHED_RT bool  c3_sched_programmer_publish_observed(c3_sched_programmer_t *p,const c3_sched_events_t *r,
 c3_sched_program_lease_t x,const c3_sched_program_observation_t *o)
{
 if(!p||!r||!valid(x)||!entry_matches(x,o)||o->entry.valid_raw!=1||
    overlap(p,sizeof *p,r,sizeof *r)||overlap(p,sizeof *p,o,sizeof *o)||
    o->before.consumer>=16||o->before.producer!=o->slot||o->before.count>=16||o->before.valid||
    o->after.consumer!=o->before.consumer||o->after.producer!=((o->slot+1)&15)||
    o->after.count!=o->before.count+1||o->after.valid!=1||p->slots[o->slot].used||r->generation!=x.key.generation)return false;
 bool owned=false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *e=&r->events[i];
  if(e->used&&keyeq(e->key,x.key)&&!e->uncertain&&(e->owners&C3_SCHED_OWNER_PROGRAMMER))owned=true;
 }
 if(!owned)return false;
 for(unsigned i=0;i<16;i++)if(p->slots[i].used&&(keyeq(p->slots[i].key,x.key)||p->slots[i].backing==x.backing))return false;
 x.used=true;p->slots[o->slot]=x;return true;
}
C3_SCHED_RT bool  c3_sched_programmer_pop_observed(c3_sched_programmer_t *p,c3_sched_program_lease_t x,
 const c3_sched_program_observation_t *o)
{
 if(!p||!valid(x)||!entry_matches(x,o)||overlap(p,sizeof *p,o,sizeof *o)||
    o->before.consumer!=o->slot||o->before.producer>=16||!o->before.count||o->before.count>16||o->before.valid!=1||
    o->after.consumer>=16||o->after.producer!=o->before.producer||o->after.count!=o->before.count-1||o->after.valid)return false;
 c3_sched_program_lease_t *held=&p->slots[o->slot];
 if(!held->used||!keyeq(held->key,x.key)||held->callback!=x.callback||held->token!=x.token||
    held->backing!=x.backing||held->coarse_raw!=x.coarse_raw)return false;
 unsigned at=(o->slot+1u)&15u;
 for(unsigned count=0;at!=o->after.consumer;count++,at=(at+1u)&15u)
  if(count>=15||p->slots[at].used)return false;
 if(o->after.consumer==o->slot)return false;
 *held=(c3_sched_program_lease_t){0};return true;
}

static C3_SCHED_RT bool skip_producer(const c3_sched_program_observation_t *o)
{
 return o->after.producer==o->before.producer||
  (o->before.count==2u&&o->after.count==1u&&o->after.producer==((o->after.consumer+1u)&15u));
}
C3_SCHED_RT bool  c3_sched_programmer_skip_observed(c3_sched_programmer_t *p,c3_sched_program_lease_t x,
 const c3_sched_program_observation_t *o)
{
 if(!p||!valid(x)||!entry_matches(x,o)||overlap(p,sizeof *p,o,sizeof *o)||
    o->entry.valid_raw!=1||o->before.consumer>=16||o->before.producer>=16||
    !o->before.count||o->before.count>16||o->before.valid!=1||o->after.valid||
    o->after.producer>=16||!skip_producer(o)||o->after.count!=o->before.count-1||
    o->after.consumer!=(o->slot==o->before.consumer?((o->slot+1)&15):o->before.consumer))return false;
 c3_sched_program_lease_t *held=&p->slots[o->slot];
 if(!held->used||!keyeq(held->key,x.key)||held->callback!=x.callback||held->token!=x.token||
    held->backing!=x.backing||held->coarse_raw!=x.coarse_raw)return false;
 *held=(c3_sched_program_lease_t){0};return true;
}
