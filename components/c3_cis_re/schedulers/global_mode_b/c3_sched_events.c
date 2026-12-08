#include "c3_sched_rt.h"
#include "c3_sched_events.h"
#include <string.h>
static C3_SCHED_RT bool  overlaps(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT c3_sched_event_t * get(c3_sched_events_t *r,c3_sched_key_t k)
{
 if(!r || !k.id || !k.generation || k.generation!=r->generation)return NULL;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)
  if(r->events[i].used && r->events[i].key.id==k.id)return &r->events[i];
 return NULL;
}
C3_SCHED_RT bool  c3_sched_events_init(c3_sched_events_t *r,uint32_t g)
{if(!r||!g)return false;memset(r,0,sizeof *r);r->generation=g;return true;}
static C3_SCHED_RT bool  add(c3_sched_events_t *r,c3_sched_family_t family,uintptr_t cookie,
 const c3_iso_sched_request_t *q,c3_sched_key_t *out,uint32_t predecessor)
{
 if(!r||!r->generation||!q||!out||!cookie||family<C3_SCHED_ADV||family>C3_SCHED_PRIVACY||
    r->last_id==UINT32_MAX||q->start_hus>=C3_ISO_SCHED_WRAP||
    q->duration_hus<625||q->duration_hus>400000||
    overlaps(r,sizeof *r,q,sizeof *q)||overlaps(r,sizeof *r,out,sizeof *out)||
    overlaps(q,sizeof *q,out,sizeof *out))return false;
 unsigned slot=C3_ISO_SCHED_CAPACITY;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  if(r->events[i].used && r->events[i].producer_cookie==cookie &&
     r->events[i].key.id!=predecessor)return false;
  if(!r->events[i].used && slot==C3_ISO_SCHED_CAPACITY)slot=i;
 }
 if(slot==C3_ISO_SCHED_CAPACITY)return false;
 c3_sched_key_t k={r->generation,r->last_id+1};
 r->events[slot]=(c3_sched_event_t){.key=k,.producer_cookie=cookie,.timing=*q,
                                  .family=family,.used=true};
 r->last_id=k.id;*out=k;return true;
}
C3_SCHED_RT bool  c3_sched_events_add(c3_sched_events_t *r,c3_sched_family_t family,uintptr_t cookie,
 const c3_iso_sched_request_t *q,c3_sched_key_t *out)
{return add(r,family,cookie,q,out,0);}
C3_SCHED_RT bool  c3_sched_events_add_successor(c3_sched_events_t *r,c3_sched_key_t predecessor,
 const c3_iso_sched_request_t *q,c3_sched_key_t *out)
{
 c3_sched_event_t *e=get(r,predecessor);
 if(!e||e->uncertain||e->owners!=C3_SCHED_OWNER_CALLBACK)return false;
 return add(r,e->family,e->producer_cookie,q,out,e->key.id);
}
C3_SCHED_RT bool  c3_sched_events_acquire(c3_sched_events_t *r,c3_sched_key_t k,uint8_t owners)
{
 c3_sched_event_t *e=get(r,k);
 if(!e||e->uncertain||!owners||(owners&~C3_SCHED_OWNER_ALL)||(e->owners&owners))return false;
 e->owners|=owners;return true;
}
C3_SCHED_RT bool  c3_sched_events_release(c3_sched_events_t *r,c3_sched_key_t k,uint8_t owners)
{
 c3_sched_event_t *e=get(r,k);
 if(!e||!owners||(owners&~C3_SCHED_OWNER_ALL)||(e->owners&owners)!=owners)return false;
 e->owners&=(uint8_t)~owners;return true;
}
C3_SCHED_RT bool  c3_sched_events_uncertain(c3_sched_events_t *r,c3_sched_key_t k)
{c3_sched_event_t *e=get(r,k);if(!e)return false;e->uncertain=true;return true;}
C3_SCHED_RT bool  c3_sched_events_retire(c3_sched_events_t *r,c3_sched_key_t k)
{c3_sched_event_t *e=get(r,k);if(!e||e->owners||e->uncertain)return false;memset(e,0,sizeof *e);return true;}
C3_SCHED_RT bool  c3_sched_events_next_generation(c3_sched_events_t *r,uint32_t g)
{
 if(!r||!r->generation||g<=r->generation)return false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(r->events[i].used)return false;
 r->generation=g;r->last_id=0;return true;
}

C3_SCHED_RT bool c3_sched_events_add_program_successor(c3_sched_events_t *r,c3_sched_key_t predecessor,
 const c3_iso_sched_request_t *q,c3_sched_key_t *out)
{
 c3_sched_event_t *e=get(r,predecessor);
 if(!e||e->uncertain||e->owners!=C3_SCHED_OWNER_PROGRAMMER)return false;
 return add(r,e->family,e->producer_cookie,q,out,e->key.id);
}
