#include "c3_sched_rt.h"
#include "c3_sched_bridge.h"
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT bool  same(const c3_iso_sched_request_t *a,const c3_iso_sched_request_t *b)
{return a->start_hus==b->start_hus&&a->duration_hus==b->duration_hus&&
 a->payload_count==b->payload_count&&a->token==b->token&&a->bis==b->bis&&
 a->copy==b->copy&&a->priority==b->priority;}
static C3_SCHED_RT c3_sched_event_t * event(c3_sched_bridge_t *b,uint32_t id)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)
 if(b->events.events[i].used&&b->events.events[i].key.id==id)return &b->events.events[i];
 return NULL;}
static C3_SCHED_RT bool  consistent(const c3_sched_bridge_t *b)
{
 const c3_iso_shadow_calendar_t *c=&b->calendar;
 if(!b->events.generation||b->events.generation!=c->generation||
    (c->callback_pending&&!c->dispatch_open)||
    b->retained_count>C3_ISO_SCHED_CAPACITY||c->count>C3_ISO_SCHED_CAPACITY||c->cancel_count>C3_ISO_SCHED_CAPACITY||
    c->count+c->cancel_count+b->retained_count+(c->event_live?1u:0u)+(c->callback_pending?1u:0u)>C3_ISO_SCHED_CAPACITY)return false;
 unsigned used=0;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *e=&b->events.events[i];if(!e->used)continue;used++;
  if(e->key.generation!=c->generation)return false;
  bool active=c->event_live && c->active.id==e->key.id;
  bool callback=c->callback_pending && c->callback.id==e->key.id;
  unsigned retained=0;
  for(unsigned j=0;j<b->retained_count;j++)if(b->retained_programs[j].id==e->key.id&&same(&b->retained_programs[j].request,&e->timing))retained++;
  unsigned expected=retained?C3_SCHED_OWNER_PROGRAMMER:callback?C3_SCHED_OWNER_CALLBACK:active?((c->arbiter_owned?C3_SCHED_OWNER_ARBITER:0)|
      (c->programmer_owned?C3_SCHED_OWNER_PROGRAMMER:0)|
      (c->start_callback_pending?C3_SCHED_OWNER_CALLBACK:0)):C3_SCHED_OWNER_ARBITER;
  if(e->owners!=expected || e->uncertain!=(active&&c->uncertain))return false;
  unsigned matches=retained+(active&&same(&c->active.request,&e->timing)?1u:0u);
  if(callback&&same(&c->callback.request,&e->timing))matches++;
  for(unsigned j=0;j<c->count;j++)if(c->pending[j].id==e->key.id&&same(&c->pending[j].request,&e->timing))matches++;
  for(unsigned j=0;j<c->cancel_count;j++)if(c->canceled[j].id==e->key.id&&same(&c->canceled[j].request,&e->timing))matches++;
  if(matches!=1)return false;
 }
 return used==(unsigned)c->count+c->cancel_count+b->retained_count+(c->event_live?1u:0u)+(c->callback_pending?1u:0u);
}
C3_SCHED_RT bool  c3_sched_bridge_init(c3_sched_bridge_t *b,uint32_t g)
{if(!b||!g)return false;*b=(c3_sched_bridge_t){0};return c3_sched_events_init(&b->events,g)&&c3_iso_shadow_calendar_init(&b->calendar,g);}
static C3_SCHED_RT bool scan_interval_clear(const c3_iso_sched_request_t *scan,
                                             const c3_iso_sched_request_t *reserved)
{
 c3_iso_native_relation_t relation;
 return c3_iso_scheduler_native_conflict(scan,reserved,&relation) &&
        (relation==C3_ISO_REL_BEFORE || relation==C3_ISO_REL_AFTER);
}
static C3_SCHED_RT bool  admit(c3_sched_bridge_t *b,c3_sched_family_t family,uintptr_t cookie,
 const c3_iso_sched_request_t *q,uint8_t mode,uint32_t latest,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_sched_key_t *out,c3_sched_bridge_t *w,c3_sched_key_t predecessor,c3_iso_sched_request_t *adjusted,bool programmed)
{
 if(!b||!q||!out||!w||overlap(b,sizeof *b,w,sizeof *w)||
 overlap(b,sizeof *b,q,sizeof *q)||overlap(w,sizeof *w,q,sizeof *q)||
 overlap(out,sizeof *out,b,sizeof *b)||overlap(out,sizeof *out,w,sizeof *w)||
 overlap(out,sizeof *out,q,sizeof *q)||!consistent(b))return false;
 *w=*b;c3_sched_key_t k;
 if(predecessor.id) {
  if(!(programmed?c3_sched_events_add_program_successor(&w->events,predecessor,q,&k):
       c3_sched_events_add_successor(&w->events,predecessor,q,&k)))return false;
 } else if(!c3_sched_events_add(&w->events,family,cookie,q,&k))return false;
 /* A hard-deadline request can reclaim space from a pending discovery
  * scan. Stage cancellation in scratch so refusal leaves the live calendar
  * untouched. The canceled scan retains its existing callback lifecycle. */
 const bool deadline_event=family==C3_SCHED_ACL || family==C3_SCHED_BIS ||
                           family==C3_SCHED_BIG_CONTROL || family==C3_SCHED_CIS;
 if(deadline_event) {
    for(unsigned i=0;i<w->calendar.count;) {
        const c3_iso_shadow_node_t *pending=&w->calendar.pending[i];
        const c3_sched_event_t *entry=event(w,pending->id);
        if(!entry)return false;
        c3_iso_native_relation_t relation;
        if(entry->family==C3_SCHED_SCAN &&
           c3_iso_scheduler_native_conflict(q,&pending->request,&relation) &&
           relation!=C3_ISO_REL_BEFORE && relation!=C3_ISO_REL_AFTER) {
            if(!c3_iso_shadow_calendar_cancel(&w->calendar,k.generation,pending->id))
                return false;
        } else {
            ++i;
        }
    }
 }
 c3_iso_shadow_node_t n={k.id,*q};c3_iso_shadow_proposal_t p;
 if(!c3_iso_shadow_calendar_propose(&w->calendar,&n,mode,latest,nc,nf,delay,&p))
    return false;
 /* Discovery uses spare airtime. Even when the native priority model would
  * admit a scan, keep all pending events and protect the active reservation. */
 if(family==C3_SCHED_SCAN) {
    if(p.result.displaced_mask)return false;
    /* The native comparison can stop early at the active event. Check the
     * final scan interval against every pending reservation independently. */
    for(unsigned i=0;i<w->calendar.count;i++) {
        if(!scan_interval_clear(&p.result.adjusted,&w->calendar.pending[i].request))
            return false;
    }
    if(w->calendar.event_live &&
       !scan_interval_clear(&p.result.adjusted,&w->calendar.active.request))
        return false;
    for(unsigned i=0;i<w->retained_count;i++) {
        if(!scan_interval_clear(&p.result.adjusted,&w->retained_programs[i].request))
            return false;
    }
 }
 if(deadline_event) {
    if(w->calendar.event_live) {
        const c3_sched_event_t *active=event(w,w->calendar.active.id);
        if(!active || (active->family==C3_SCHED_SCAN &&
           !scan_interval_clear(&p.result.adjusted,&active->timing)))
            return false;
    }
    for(unsigned i=0;i<w->retained_count;i++) {
        const c3_sched_event_t *retained=event(w,w->retained_programs[i].id);
        if(!retained || (retained->family==C3_SCHED_SCAN &&
           !scan_interval_clear(&p.result.adjusted,&retained->timing)))
            return false;
    }
 }
 if(!c3_iso_shadow_calendar_commit(&w->calendar,&p))return false;
 c3_sched_event_t *e=event(w,k.id);if(!e)return false;
 /* Calendar commit recomputes adjusted geometry; copy the committed value. */
 bool found=false;
 for(unsigned i=0;i<w->calendar.count;i++)if(w->calendar.pending[i].id==k.id){e->timing=w->calendar.pending[i].request;found=true;break;}
 if(!found||!c3_sched_events_acquire(&w->events,k,C3_SCHED_OWNER_ARBITER)||!consistent(w))return false;
 if(adjusted)*adjusted=e->timing;
 *b=*w;*out=k;return true;
}
C3_SCHED_RT bool  c3_sched_bridge_admit(c3_sched_bridge_t *b,c3_sched_family_t family,uintptr_t cookie,
 const c3_iso_sched_request_t *q,uint8_t mode,uint32_t latest,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_sched_key_t *out,c3_sched_bridge_t *w)
{return admit(b,family,cookie,q,mode,latest,nc,nf,delay,out,w,(c3_sched_key_t){0},NULL,false);}
C3_SCHED_RT bool  c3_sched_bridge_admit_successor(c3_sched_bridge_t *b,c3_sched_key_t predecessor,
 const c3_iso_sched_request_t *q,uint8_t mode,uint32_t latest,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_sched_key_t *out,c3_sched_bridge_t *w)
{
 if(!b||!consistent(b)||!b->calendar.dispatch_open||!b->calendar.callback_pending||
    predecessor.generation!=b->events.generation||b->calendar.callback.id!=predecessor.id)return false;
 c3_sched_event_t *e=event(b,predecessor.id);
 if(!e)return false;
 return admit(b,e->family,e->producer_cookie,q,mode,latest,nc,nf,delay,out,w,predecessor,NULL,false);
}
C3_SCHED_RT bool  c3_sched_bridge_cancel_ack(c3_sched_bridge_t *b,c3_sched_key_t k,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b))return false;
 *w=*b;
 if(!c3_iso_shadow_calendar_cancel_ack(&w->calendar,k.generation,k.id)||
    !c3_sched_events_release(&w->events,k,C3_SCHED_OWNER_ARBITER)||
    !c3_sched_events_retire(&w->events,k)||!consistent(w))return false;
 *b=*w;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_prepare(c3_sched_bridge_t *b,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_sched_key_t *out,c3_sched_bridge_t *w)
{
 if(!b||!out||!w||overlap(b,sizeof *b,w,sizeof *w)||
    overlap(out,sizeof *out,b,sizeof *b)||overlap(out,sizeof *out,w,sizeof *w)||
    !consistent(b)||b->calendar.dispatch_open||b->calendar.callback_pending||b->calendar.event_live||b->calendar.cancel_count)return false;
 *w=*b;c3_iso_shadow_node_t n;
 if(!c3_iso_shadow_prepare_take(&w->calendar,nc,nf,delay,&n))return false;
 c3_sched_key_t k={w->calendar.generation,n.id};
 if(!c3_sched_events_acquire(&w->events,k,C3_SCHED_OWNER_CALLBACK)||!consistent(w))return false;
 *b=*w;*out=k;return true;
}
/* The native start ISR assigns env+8 to the newly popped node without
 * waiting for the former programmer descriptor to retire. Only the arbiter
 * reference is superseded. Keep any independent programmer lease intact. */
C3_SCHED_RT bool  c3_sched_bridge_prepare_next(c3_sched_bridge_t *b,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_sched_key_t *out,c3_sched_bridge_t *w)
{
 if(!b||!out||!w||overlap(b,sizeof *b,w,sizeof *w)||
    overlap(out,sizeof *out,b,sizeof *b)||overlap(out,sizeof *out,w,sizeof *w)||
    !consistent(b)||b->calendar.dispatch_open||b->calendar.callback_pending||
    !b->calendar.count)return false;
 c3_iso_shadow_prepare_t when;
 if(!c3_iso_shadow_prepare_classify(&b->calendar.pending[0].request,nc,nf,delay,&when)||
    when!=C3_ISO_PREPARE_DUE)return false;
 *w=*b;c3_iso_shadow_calendar_t *c=&w->calendar;
 if(c->event_live) {
  if(c->start_callback_pending||c->uncertain)return false;
  c3_sched_key_t old={c->generation,c->active.id};
  if(c->arbiter_owned&&(!c3_iso_shadow_active_removed(c,old.generation,old.id)||
     !c3_sched_events_release(&w->events,old,C3_SCHED_OWNER_ARBITER)))return false;
  if(c->event_live) {
   if(!c->programmer_owned||w->retained_count==C3_ISO_SCHED_CAPACITY||c->revision==UINT32_MAX)return false;
   w->retained_programs[w->retained_count++]=c->active;
   c->active=(c3_iso_shadow_node_t){0};c->event_live=false;c->programmer_owned=false;++c->revision;
  }
  c3_sched_event_t *e=event(w,old.id);
  if(!e||(!e->owners&&!c3_sched_events_retire(&w->events,old)))return false;
 }
 c3_iso_shadow_node_t n;
 if(!c3_iso_shadow_prepare_take(c,nc,nf,delay,&n))return false;
 c3_sched_key_t k={c->generation,n.id};
 if(!c3_sched_events_acquire(&w->events,k,C3_SCHED_OWNER_CALLBACK)||!consistent(w))return false;
 *b=*w;*out=k;return true;
}
C3_SCHED_RT bool  c3_sched_bridge_receipt(c3_sched_bridge_t *b,c3_sched_key_t k,
 c3_sched_receipt_t type,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b))return false;
 *w=*b;
 if(type>=C3_SCHED_START_NONE && type<=C3_SCHED_START_UNKNOWN) {
  c3_iso_shadow_publication_t pub=type==C3_SCHED_START_NONE?C3_ISO_PUBLICATION_NONE:
      type==C3_SCHED_START_CONFIRMED?C3_ISO_PUBLICATION_CONFIRMED:C3_ISO_PUBLICATION_UNKNOWN;
  if(!c3_iso_shadow_start_complete(&w->calendar,k.generation,k.id,pub)||
     !c3_sched_events_release(&w->events,k,C3_SCHED_OWNER_CALLBACK))return false;
  if(type==C3_SCHED_START_CONFIRMED &&
     !c3_sched_events_acquire(&w->events,k,C3_SCHED_OWNER_PROGRAMMER))return false;
  if(type==C3_SCHED_START_UNKNOWN && !c3_sched_events_uncertain(&w->events,k))return false;
 } else if(type==C3_SCHED_ARBITER_REMOVED) {
  if(!c3_iso_shadow_active_removed(&w->calendar,k.generation,k.id)||
     !c3_sched_events_release(&w->events,k,C3_SCHED_OWNER_ARBITER))return false;
 } else if(type==C3_SCHED_PROGRAM_RETIRED) {
  unsigned at=0;while(at<w->retained_count&&w->retained_programs[at].id!=k.id)at++;
  if(at<w->retained_count) {
   if(k.generation!=w->events.generation)return false;
   for(unsigned i=at+1;i<w->retained_count;i++)w->retained_programs[i-1]=w->retained_programs[i];
   --w->retained_count;w->retained_programs[w->retained_count]=(c3_iso_shadow_node_t){0};
  } else if(!c3_iso_shadow_program_retired(&w->calendar,k.generation,k.id))return false;
  if(!c3_sched_events_release(&w->events,k,C3_SCHED_OWNER_PROGRAMMER))return false;
 } else return false;
 c3_sched_event_t *e=event(w,k.id);
 if(!e)return false;
 if(!e->owners&&!e->uncertain&&!c3_sched_events_retire(&w->events,k))return false;
 if(!consistent(w))return false;
 *b=*w;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_cancel_dispatch(c3_sched_bridge_t *b,c3_sched_cancel_action_t action,
 c3_sched_key_t key,c3_sched_key_t *out,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b)||b->calendar.start_callback_pending||b->calendar.uncertain||
    (action==C3_SCHED_CANCEL_TAKE&&(!out||overlap(out,sizeof *out,b,sizeof *b)||
                                    overlap(out,sizeof *out,w,sizeof *w))))return false;
 *w=*b;c3_sched_key_t taken={0};
 switch(action) {
 case C3_SCHED_CANCEL_BEGIN:
  if(!c3_iso_shadow_dispatch_begin(&w->calendar))return false;
  break;
 case C3_SCHED_CANCEL_TAKE: {
  c3_iso_shadow_node_t n;
  if(!c3_iso_shadow_dispatch_take(&w->calendar,&n))return false;
  taken=(c3_sched_key_t){w->calendar.generation,n.id};
  if(!c3_sched_events_release(&w->events,taken,C3_SCHED_OWNER_ARBITER)||
     !c3_sched_events_acquire(&w->events,taken,C3_SCHED_OWNER_CALLBACK))return false;
  break;
 }
 case C3_SCHED_CANCEL_COMPLETE:
  if(!c3_iso_shadow_dispatch_complete(&w->calendar,key.generation,key.id)||
     !c3_sched_events_release(&w->events,key,C3_SCHED_OWNER_CALLBACK)||
     !c3_sched_events_retire(&w->events,key))return false;
  break;
 case C3_SCHED_CANCEL_END:
  if(!c3_iso_shadow_dispatch_end(&w->calendar))return false;
  break;
 default:return false;
 }
 if(!consistent(w))return false;
 *b=*w;if(action==C3_SCHED_CANCEL_TAKE)*out=taken;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_cancel(c3_sched_bridge_t *b,c3_sched_key_t k,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b))return false;
 *w=*b;
 if(!c3_iso_shadow_calendar_cancel(&w->calendar,k.generation,k.id)||!consistent(w))return false;
 *b=*w;return true;
}
C3_SCHED_RT bool  c3_sched_bridge_next_generation(c3_sched_bridge_t *b,uint32_t g,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b))return false;
 *w=*b;
 if(!c3_iso_shadow_calendar_next_generation(&w->calendar,g)||
    !c3_sched_events_next_generation(&w->events,g)||!consistent(w))return false;
 *b=*w;return true;
}
C3_SCHED_RT bool  c3_sched_bridge_timer(const c3_sched_bridge_t *b,uint32_t nc,uint32_t nf,
 uint8_t delay,c3_iso_shadow_timer_plan_t *out)
{
 if(!b||!out||overlap(b,sizeof *b,out,sizeof *out)||!consistent(b))return false;
 c3_iso_shadow_timer_plan_t p;
 if(!c3_iso_shadow_timer_plan(&b->calendar,nc,nf,delay,&p)||
    !c3_iso_shadow_timer_validate(&b->calendar,&p,nc,nf,delay))return false;
 *out=p;return true;
}
C3_SCHED_RT bool  c3_sched_bridge_lookup(const c3_sched_bridge_t *b,c3_sched_key_t k,c3_sched_event_t *out)
{
 if(!b||!out||overlap(b,sizeof *b,out,sizeof *out)||!consistent(b)||
    k.generation!=b->events.generation||!k.id)return false;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  const c3_sched_event_t *e=&b->events.events[i];
  if(e->used&&e->key.id==k.id){*out=*e;return true;}
 }
 return false;
}

C3_SCHED_RT c3_iso_shadow_comparison_t  c3_sched_bridge_rx_replay(const c3_iso_shadow_rx_receipt_t *o,
 c3_sched_bridge_t *b,c3_sched_bridge_t *w)
{
 if(!o||!b||!w||overlap(b,sizeof *b,w,sizeof *w)||
    overlap(o,sizeof *o,b,sizeof *b)||overlap(o,sizeof *o,w,sizeof *w))return C3_ISO_COMPARE_UNSUPPORTED;
 /* Preserve independently captured publication/removal/pop gates. The older
  * replay is a format validator here, not a new independent RF reference. */
 c3_iso_shadow_comparison_t gate=c3_iso_shadow_rx_replay(o,&w->calendar);
 if(gate!=C3_ISO_COMPARE_MATCH)return gate;
 if(!c3_sched_bridge_init(b,1))return C3_ISO_COMPARE_MISMATCH;
 c3_sched_key_t k,taken;
 if(!c3_sched_events_add(&b->events,C3_SCHED_TEST,o->object,&o->request,&k)||
    !c3_sched_events_acquire(&b->events,k,C3_SCHED_OWNER_ARBITER))return C3_ISO_COMPARE_MISMATCH;
 /* Seed observed prepared-node geometry without inventing insert-time state. */
 b->calendar.pending[0]=(c3_iso_shadow_node_t){k.id,o->request};
 b->calendar.count=1;b->calendar.last_id=k.id;
 if(!c3_sched_bridge_prepare(b,o->callback_coarse,o->callback_fine,o->prog_delay,&taken,w)||
    taken.generation!=k.generation||taken.id!=k.id||
    !c3_sched_bridge_receipt(b,k,C3_SCHED_START_CONFIRMED,w)||
    !c3_sched_bridge_receipt(b,k,C3_SCHED_ARBITER_REMOVED,w)||
    !b->calendar.event_live||
    !c3_sched_bridge_receipt(b,k,C3_SCHED_PROGRAM_RETIRED,w)||b->calendar.event_live)
    return C3_ISO_COMPARE_MISMATCH;
 return C3_ISO_COMPARE_MATCH;
}

C3_SCHED_RT bool  c3_sched_bridge_detach_programmer(c3_sched_bridge_t *b,c3_sched_key_t k,c3_sched_bridge_t *w)
{
 if(!b||!w||overlap(b,sizeof *b,w,sizeof *w)||!consistent(b))return false;
 const c3_iso_shadow_calendar_t *c=&b->calendar;
 if(!c->event_live||c->active.id!=k.id||c->generation!=k.generation||
    c->arbiter_owned||c->start_callback_pending||c->uncertain||!c->programmer_owned||
    c->revision==UINT32_MAX||b->retained_count==C3_ISO_SCHED_CAPACITY)return false;
 *w=*b;w->retained_programs[w->retained_count++]=w->calendar.active;
 w->calendar.active=(c3_iso_shadow_node_t){0};
 w->calendar.event_live=false;w->calendar.programmer_owned=false;++w->calendar.revision;
 if(!consistent(w))return false;
 *b=*w;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_remove(c3_sched_bridge_t *b,uint32_t gen,uintptr_t cookie,
 uint32_t mode,c3_sched_remove_result_t *out,c3_sched_bridge_t *w)
{
 if(!b||!w||!out||gen!=b->events.generation||!consistent(b)||
    overlap(b,sizeof *b,w,sizeof *w)||overlap(out,sizeof *out,b,sizeof *b)||
    overlap(out,sizeof *out,w,sizeof *w))return false;
 c3_sched_remove_result_t r={0};
 c3_sched_event_t *e=NULL;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)
  if(b->events.events[i].used&&b->events.events[i].producer_cookie==cookie) {
   e=&b->events.events[i];
   if(e->owners&C3_SCHED_OWNER_ARBITER)break;
  }
 if(e)r.key=e->key;
 if(!cookie){*out=r;return true;}
 if(e&&b->calendar.event_live&&b->calendar.active.id==e->key.id&&b->calendar.arbiter_owned) {
  if(!c3_sched_bridge_receipt(b,e->key,C3_SCHED_ARBITER_REMOVED,w))return false;
  r.place=C3_SCHED_REMOVE_ACTIVE;*out=r;return true;
 }
 /* Native nonzero mode does not search lists or prove absence. */
 if(mode){*out=r;return true;}
 r.raw_status=2;
 if(!e){*out=r;return true;}
 unsigned at=0;while(at<b->calendar.count&&b->calendar.pending[at].id!=e->key.id)at++;
 bool pending=at<b->calendar.count;
 if(!pending) {
  at=0;while(at<b->calendar.cancel_count&&b->calendar.canceled[at].id!=e->key.id)at++;
  if(at==b->calendar.cancel_count){*out=r;return true;}
  if(b->calendar.dispatch_open)return false;
 }
 if(b->calendar.revision==UINT32_MAX||e->uncertain)return false;
 *w=*b;
 c3_iso_shadow_node_t *nodes=pending?w->calendar.pending:w->calendar.canceled;
 unsigned count=pending?w->calendar.count:w->calendar.cancel_count;
 for(unsigned i=at+1;i<count;i++)nodes[i-1]=nodes[i];
 nodes[count-1]=(c3_iso_shadow_node_t){0};
 if(pending)--w->calendar.count;else --w->calendar.cancel_count;
 ++w->calendar.revision;
 if(!c3_sched_events_release(&w->events,r.key,C3_SCHED_OWNER_ARBITER)||
    !c3_sched_events_retire(&w->events,r.key)||!consistent(w))return false;
 r.place=pending?C3_SCHED_REMOVE_PENDING:C3_SCHED_REMOVE_DEFERRED;
 r.timer_rearm=pending&&at==0;r.raw_status=0;
 *b=*w;*out=r;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_admit_native(c3_sched_bridge_t *b,c3_sched_family_t family,
 uintptr_t cookie,const void *raw,size_t size,c3_sched_key_t predecessor,
 uint32_t nc,uint32_t nf,uint8_t delay,c3_sched_native_admission_t *out,c3_sched_bridge_t *w)
{
 if(!b||!w||!out||!raw||size<C3_SCHED_NATIVE_PREFIX_BYTES||
    overlap(b,sizeof *b,w,sizeof *w)||overlap(raw,size,b,sizeof *b)||
    overlap(raw,size,w,sizeof *w)||overlap(raw,size,out,sizeof *out)||
    overlap(out,sizeof *out,b,sizeof *b)||overlap(out,sizeof *out,w,sizeof *w))return false;
 c3_sched_native_admission_t r={.producer_cookie=cookie,.family=family};
 if(!c3_sched_native_event_decode(raw,size,&r.submitted))return false;
 if(predecessor.id) {
  c3_sched_event_t e;
  if(!c3_sched_bridge_lookup(b,predecessor,&e)||e.family!=family||e.producer_cookie!=cookie||
     !b->calendar.dispatch_open||!b->calendar.callback_pending||
     b->calendar.callback.id!=predecessor.id)return false;
 } else if(predecessor.generation)return false;
 uint8_t mode=(uint8_t)(r.submitted.options_raw>>14);
 if(!admit(b,family,cookie,&r.submitted.timing,mode,r.submitted.latest_coarse_raw,
           nc,nf,delay,&r.key,w,predecessor,&r.effective,false))return false;
 *out=r;return true;
}

C3_SCHED_RT bool  c3_sched_bridge_callback_select(const c3_sched_bridge_t *b,
 const c3_sched_native_admission_t *a,c3_sched_callback_kind_t kind,
 c3_sched_callback_selection_t *out)
{
 if(!b||!a||!out||overlap(b,sizeof *b,a,sizeof *a)||
    overlap(b,sizeof *b,out,sizeof *out)||overlap(a,sizeof *a,out,sizeof *out))return false;
 c3_sched_event_t e;
 if(!c3_sched_bridge_lookup(b,a->key,&e)||e.uncertain||
    e.producer_cookie!=a->producer_cookie||e.family!=a->family||
    !(e.owners&C3_SCHED_OWNER_CALLBACK)||!same(&e.timing,&a->effective))return false;
 uint32_t target;
 if(kind==C3_SCHED_CALLBACK_START) {
  if(!b->calendar.event_live||!b->calendar.start_callback_pending||
     b->calendar.active.id!=a->key.id)return false;
  target=a->submitted.start_callback_raw;
 } else if(kind==C3_SCHED_CALLBACK_CANCEL) {
  if(!b->calendar.dispatch_open||!b->calendar.callback_pending||
     b->calendar.callback.id!=a->key.id)return false;
  target=a->submitted.cancel_callback_raw;
 } else return false;
 *out=(c3_sched_callback_selection_t){.key=a->key,.producer_cookie=e.producer_cookie,.target_raw=target};
 return true;
}

C3_SCHED_RT bool  c3_sched_bridge_valid(const c3_sched_bridge_t *b){return b&&consistent(b);}

C3_SCHED_RT bool c3_sched_bridge_admit_frame_native(c3_sched_bridge_t *b,c3_sched_family_t family,
 uintptr_t cookie,const void *raw,size_t size,c3_sched_key_t predecessor,
 uint32_t nc,uint32_t nf,uint8_t delay,c3_sched_native_admission_t *out,c3_sched_bridge_t *w)
{
 if(!b||!w||!out||!raw||overlap(b,sizeof *b,out,sizeof *out)||overlap(w,sizeof *w,out,sizeof *out)||
    overlap(raw,size,out,sizeof *out)||overlap(raw,size,b,sizeof *b)||overlap(raw,size,w,sizeof *w)||
    b->calendar.start_callback_pending||b->calendar.dispatch_open)return false;
 c3_sched_event_t old;
 if(!c3_sched_bridge_lookup(b,predecessor,&old)||old.family!=family||old.producer_cookie!=cookie||
    old.owners!=C3_SCHED_OWNER_PROGRAMMER)return false;
 c3_sched_native_admission_t r={.producer_cookie=cookie,.family=family};
 if(!c3_sched_native_event_decode(raw,size,&r.submitted)||
    !admit(b,family,cookie,&r.submitted.timing,(uint8_t)(r.submitted.options_raw>>14),
     r.submitted.latest_coarse_raw,nc,nf,delay,&r.key,w,predecessor,&r.effective,true))return false;
 *out=r;return true;
}
