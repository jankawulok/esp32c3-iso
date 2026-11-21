#include "c3_sched_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void admission(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_key_t a,c,out={99,99};
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000,.priority=5};
 assert(c3_sched_bridge_init(&b,7));
 assert(c3_sched_bridge_admit(&b,C3_SCHED_ADV,1,&q,0,0,0,0,0,&a,&w));
 before=b;
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_SCAN,1,&q,0,0,0,0,0,&out,&w));
 assert(!memcmp(&b,&before,sizeof b)&&out.id==99);
 q.priority=1;
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_ACL,2,&q,0,0,0,0,0,&out,&w));
 assert(!memcmp(&b,&before,sizeof b)&&out.id==99);
 q.start_hus=20000;q.priority=5;
 assert(c3_sched_bridge_admit(&b,C3_SCHED_PERIODIC_SYNC,2,&q,0,0,0,0,0,&c,&w));
 assert(c3_sched_bridge_cancel(&b,a,&w));
 before=b;
 assert(!c3_sched_bridge_cancel_ack(&b,c,&w));
 assert(!memcmp(&b,&before,sizeof b));
 assert(c3_sched_bridge_cancel_ack(&b,a,&w));
 assert(!c3_sched_bridge_cancel_ack(&b,a,&w));
 before=b;
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_BIS,3,&q,0,0,0,0,0,&out,&b));
 assert(!memcmp(&b,&before,sizeof b));
 b.events.events[1].uncertain=true;before=b;
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_SCAN,3,&q,0,0,0,0,0,&out,&w));
 assert(!memcmp(&b,&before,sizeof b));
 puts("scheduler bridge: PASS (atomic admission/refusal, cancellation identity, retained uncertainty)");
}

static void lifecycle(void)
{
 for(unsigned order=0;order<2;order++) {
  c3_sched_bridge_t b,w,before;c3_sched_key_t k,out;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_bridge_init(&b,1));
  assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,1,&q,0,0,0,0,2,&k,&w));
  assert(!c3_sched_bridge_prepare(&b,0,0,2,&out,&w));
  assert(c3_sched_bridge_prepare(&b,14,0,2,&out,&w));assert(out.id==k.id);
  before=b;assert(!c3_sched_bridge_receipt(&b,k,C3_SCHED_PROGRAM_RETIRED,&w));
  assert(!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_receipt(&b,k,C3_SCHED_START_CONFIRMED,&w));
  assert(!c3_sched_bridge_receipt(&b,k,C3_SCHED_START_CONFIRMED,&w));
  assert(c3_sched_bridge_receipt(&b,k,order?C3_SCHED_ARBITER_REMOVED:C3_SCHED_PROGRAM_RETIRED,&w));
  assert(b.calendar.event_live);
  assert(c3_sched_bridge_receipt(&b,k,order?C3_SCHED_PROGRAM_RETIRED:C3_SCHED_ARBITER_REMOVED,&w));
  assert(!b.calendar.event_live);
  assert(!c3_sched_bridge_receipt(&b,k,C3_SCHED_PROGRAM_RETIRED,&w));
 }
 for(unsigned unknown=0;unknown<2;unknown++) {
  c3_sched_bridge_t b,w,before;c3_sched_key_t k,out;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_bridge_init(&b,2));
  assert(c3_sched_bridge_admit(&b,C3_SCHED_SCAN,1,&q,0,0,0,0,2,&k,&w));
  assert(c3_sched_bridge_prepare(&b,14,0,2,&out,&w));
  assert(c3_sched_bridge_receipt(&b,k,unknown?C3_SCHED_START_UNKNOWN:C3_SCHED_START_NONE,&w));
  before=b;
  if(unknown) {
   assert(!c3_sched_bridge_receipt(&b,k,C3_SCHED_ARBITER_REMOVED,&w));
   assert(!memcmp(&b,&before,sizeof b));assert(b.calendar.uncertain);
  } else {assert(c3_sched_bridge_receipt(&b,k,C3_SCHED_ARBITER_REMOVED,&w));assert(!b.calendar.event_live);}
 }
 puts("scheduler bridge lifecycle: PASS (both retirement orders, duplicate/early receipts, unknown publication)");
}
static void cancellation_dispatch(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_key_t a,c,taken={99,99},unused={0};
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000,.priority=5};
 assert(c3_sched_bridge_init(&b,3));
 assert(c3_sched_bridge_admit(&b,C3_SCHED_ADV,1,&q,0,0,0,0,0,&a,&w));
 q.start_hus=20000;
 assert(c3_sched_bridge_admit(&b,C3_SCHED_SCAN,2,&q,0,0,0,0,0,&c,&w));
 assert(c3_sched_bridge_cancel(&b,a,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,unused,NULL,&w));
 assert(!c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,unused,NULL,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,unused,&taken,&w));
 assert(taken.id==a.id&&taken.generation==3);
 before=b;
 assert(!c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,unused,&taken,&w));
 assert(!c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,c,NULL,&w));
 assert(!c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,unused,NULL,&w));
 assert(!memcmp(&before,&b,sizeof b));
 /* Callback-generated work cannot extend the original dispatch budget. */
 assert(c3_sched_bridge_cancel(&b,c,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,a,NULL,&w));
 assert(!c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,unused,&taken,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,unused,NULL,&w));
 assert(b.calendar.cancel_count==1);
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,unused,NULL,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,unused,&taken,&w));
 assert(taken.id==c.id);
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,c,NULL,&w));
 assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,unused,NULL,&w));
 assert(!b.calendar.cancel_count&&!b.calendar.callback_pending);
 puts("scheduler cancellation dispatch: PASS (callback ownership, bounded pass, stale receipt rejection)");
}
static void management(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_key_t k;
 c3_sched_event_t e; c3_iso_shadow_timer_plan_t timer;
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
 assert(c3_sched_bridge_init(&b,1));
 assert(c3_sched_bridge_timer(&b,0,0,2,&timer));assert(!timer.has_head);
 assert(c3_sched_bridge_admit(&b,C3_SCHED_PERIODIC_ADV,12,&q,0,0,0,0,2,&k,&w));
 assert(c3_sched_bridge_lookup(&b,k,&e));assert(e.producer_cookie==12&&e.family==C3_SCHED_PERIODIC_ADV);
 before=b;assert(!c3_sched_bridge_next_generation(&b,2,&w));assert(!memcmp(&b,&before,sizeof b));
 assert(c3_sched_bridge_timer(&b,0,0,2,&timer));assert(timer.has_head);
 assert(!c3_sched_bridge_timer(&b,14,0,2,&timer));
 assert(c3_sched_bridge_cancel(&b,k,&w));assert(c3_sched_bridge_timer(&b,0,0,2,&timer));
 assert(!timer.has_head&&b.calendar.cancel_count==1); /* SW notification is still owed */
 assert(c3_sched_bridge_cancel_ack(&b,k,&w));
 assert(c3_sched_bridge_next_generation(&b,2,&w));
 assert(!c3_sched_bridge_lookup(&b,k,&e));assert(!c3_sched_bridge_next_generation(&b,2,&w));
 puts("scheduler management: PASS (generation, lookup, cancellation and timer intent)");
}
static void captured_rx_contract(void)
{
 c3_sched_bridge_t b,w;
 for(unsigned slot=0;slot<16;slot++) {
  c3_iso_shadow_rx_receipt_t o={.request={.start_hus=10000,.duration_hus=2000,.priority=5},
   .object=0x1234,.remove_before=0x1234,
   .expected_callback=0x100,.published_callback=0x100,.pop_callback=0x100,
   .expected_token=55,.published_token=55,.pop_token=55,
   .publish_before={slot,slot,0,0},.publish_after={slot,(slot+1)&15,1,1},
   .pop_before={slot,(slot+1)&15,1,1},.pop_after={(slot+1)&15,(slot+1)&15,0,0},
   .publication_slot=slot,.pop_slot=slot,.callback_coarse=13,.prog_delay=3,
   .complete=true,.eof_seen=true,.retired=true};
  assert(c3_sched_bridge_rx_replay(&o,&b,&w)==C3_ISO_COMPARE_MATCH);
  assert(!b.calendar.event_live);
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)assert(!b.events.events[i].used);
  o.pop_token++;assert(c3_sched_bridge_rx_replay(&o,&b,&w)==C3_ISO_COMPARE_MISMATCH);
  o.complete=false;assert(c3_sched_bridge_rx_replay(&o,&b,&w)==C3_ISO_COMPARE_INCOMPLETE);
 }
 puts("native RX bridge contract: PASS (16 slots; missing and contradictory evidence rejected)");
}
static void overlapping_programs(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_key_t a,c,out;
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
 assert(c3_sched_bridge_init(&b,4));
 assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,1,&q,0,0,0,0,2,&a,&w));
 assert(c3_sched_bridge_prepare(&b,14,0,2,&out,&w));
 assert(c3_sched_bridge_receipt(&b,a,C3_SCHED_START_CONFIRMED,&w));
 assert(!c3_sched_bridge_detach_programmer(&b,a,&w));
 assert(c3_sched_bridge_receipt(&b,a,C3_SCHED_ARBITER_REMOVED,&w));
 assert(c3_sched_bridge_detach_programmer(&b,a,&w));
 assert(b.retained_count==1&&!b.calendar.event_live);
 assert(!c3_sched_bridge_next_generation(&b,5,&w));
 before=b;
 c3_sched_key_t scan={99,99};
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_SCAN,3,&q,0,0,0,0,2,&scan,&w));
 assert(!memcmp(&b,&before,sizeof b)&&scan.id==99);
 q.start_hus=20000;
 assert(c3_sched_bridge_admit(&b,C3_SCHED_BIS,2,&q,0,0,0,0,2,&c,&w));
 assert(c3_sched_bridge_prepare(&b,30,0,2,&out,&w));
 assert(c3_sched_bridge_receipt(&b,c,C3_SCHED_START_CONFIRMED,&w));
 assert(c3_sched_bridge_receipt(&b,a,C3_SCHED_PROGRAM_RETIRED,&w));
 assert(b.retained_count==0&&b.calendar.event_live&&b.calendar.active.id==c.id);
 q.start_hus=10000;
 /* Replay the same admission time to isolate retirement from lateness. */
 assert(c3_sched_bridge_admit(&b,C3_SCHED_SCAN,3,&q,0,0,0,0,2,&scan,&w));
 assert(c3_sched_bridge_cancel(&b,scan,&w));
 assert(c3_sched_bridge_cancel_ack(&b,scan,&w));
 before=b;assert(!c3_sched_bridge_receipt(&b,a,C3_SCHED_PROGRAM_RETIRED,&w));assert(!memcmp(&b,&before,sizeof b));
 assert(c3_sched_bridge_receipt(&b,c,C3_SCHED_PROGRAM_RETIRED,&w));
 assert(c3_sched_bridge_receipt(&b,c,C3_SCHED_ARBITER_REMOVED,&w));
 assert(c3_sched_bridge_next_generation(&b,5,&w));
 puts("overlapping programmer lifetime: PASS (arbiter removal does not retire programmer lease)");
}

static void native_remove(void)
{
 /* Head/interior/tail removal has no cancellation notification. */
 for(unsigned victim=0;victim<3;victim++) {
  c3_sched_bridge_t b,w,before;c3_sched_key_t k[3];c3_sched_remove_result_t r;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_bridge_init(&b,5));
  for(unsigned i=0;i<3;i++) {q.start_hus=10000+i*3000;
   assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,10+i,&q,0,0,0,0,0,&k[i],&w));}
  before=b;
  assert(c3_sched_bridge_remove(&b,5,10+victim,255,&r,&w));
  assert(r.raw_status==0&&r.place==C3_SCHED_REMOVE_NONE&&!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_remove(&b,5,10+victim,0,&r,&w));
  assert(r.raw_status==0&&r.place==C3_SCHED_REMOVE_PENDING&&r.timer_rearm==(victim==0));
  assert(b.calendar.count==2&&b.calendar.cancel_count==0);
  c3_sched_event_t e;assert(!c3_sched_bridge_lookup(&b,k[victim],&e));
  before=b;
  assert(c3_sched_bridge_remove(&b,5,10+victim,0,&r,&w));
  assert(r.raw_status==2&&r.place==C3_SCHED_REMOVE_NONE&&!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_remove(&b,5,0,0,&r,&w)&&r.raw_status==0);
  assert(!c3_sched_bridge_remove(&b,4,0,0,&r,&w));
  assert(!c3_sched_bridge_remove(&b,5,10,0,(c3_sched_remove_result_t *)&b,&w));
  assert(!memcmp(&b,&before,sizeof b));
 }
 /* Removal from deferred FIFO suppresses notification, except while the native
  * bounded callback pass is in progress: this implementation refuses that case. */
 {
  c3_sched_bridge_t b,w,before;c3_sched_key_t a,c,taken,zero={0};
  c3_sched_remove_result_t r,old;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_bridge_init(&b,1));
  assert(c3_sched_bridge_admit(&b,C3_SCHED_SCAN,1,&q,0,0,0,0,0,&a,&w));
  q.start_hus=20000;
  assert(c3_sched_bridge_admit(&b,C3_SCHED_ADV,2,&q,0,0,0,0,0,&c,&w));
  assert(c3_sched_bridge_cancel(&b,a,&w));assert(c3_sched_bridge_cancel(&b,c,&w));
  assert(c3_sched_bridge_remove(&b,1,2,0,&r,&w));
  assert(r.place==C3_SCHED_REMOVE_DEFERRED&&!r.timer_rearm&&b.calendar.cancel_count==1);
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,zero,NULL,&w));
  before=b;old=r;
  assert(!c3_sched_bridge_remove(&b,1,1,0,&r,&w));
  assert(!memcmp(&r,&old,sizeof r)&&!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,zero,&taken,&w));
  before=b;
  assert(c3_sched_bridge_remove(&b,1,1,0,&r,&w)&&r.raw_status==2);
  assert(!memcmp(&b,&before,sizeof b)); /* popped callback still owns record */
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,a,NULL,&w));
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,zero,NULL,&w));
 }
 /* Exact active removal inside start callback must NOT recycle the record.
  * Publication result is supplied separately only after callback return. */
 for(unsigned pub=0;pub<3;pub++) {
  c3_sched_bridge_t b,w,before;c3_sched_key_t a,taken; c3_sched_event_t e;
  c3_sched_remove_result_t r;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};
  assert(c3_sched_bridge_init(&b,1));
  assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,1,&q,0,0,0,0,2,&a,&w));
  assert(c3_sched_bridge_prepare(&b,14,0,2,&taken,&w));
  assert(c3_sched_bridge_remove(&b,1,1,1,&r,&w));
  assert(r.place==C3_SCHED_REMOVE_ACTIVE&&!r.timer_rearm&&r.raw_status==0);
  assert(c3_sched_bridge_lookup(&b,a,&e)&&e.owners==C3_SCHED_OWNER_CALLBACK);
  before=b;assert(c3_sched_bridge_remove(&b,1,1,0,&r,&w)&&r.raw_status==2);
  assert(!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_receipt(&b,a,(c3_sched_receipt_t)(C3_SCHED_START_NONE+pub),&w));
  if(pub==0) {assert(!b.calendar.event_live&&!c3_sched_bridge_lookup(&b,a,&e));}
  if(pub==1) {
   assert(c3_sched_bridge_lookup(&b,a,&e)&&e.owners==C3_SCHED_OWNER_PROGRAMMER);
   assert(c3_sched_bridge_detach_programmer(&b,a,&w));
   before=b;assert(c3_sched_bridge_remove(&b,1,1,0,&r,&w)&&r.raw_status==2);
   assert(!memcmp(&b,&before,sizeof b));
   assert(c3_sched_bridge_receipt(&b,a,C3_SCHED_PROGRAM_RETIRED,&w));
  }
  if(pub==2) {
   assert(b.calendar.event_live&&b.calendar.uncertain);
   assert(c3_sched_bridge_lookup(&b,a,&e)&&e.uncertain&&e.owners==0);
   before=b;assert(!c3_sched_bridge_next_generation(&b,2,&w));
   assert(!c3_sched_bridge_receipt(&b,a,C3_SCHED_PROGRAM_RETIRED,&w));
   assert(!memcmp(&b,&before,sizeof b));
  }
 }
 puts("native removal: PASS (no-op success, lists without callbacks, reentrant start, retained publication)");
}

static void cancellation_reinsert(void)
{
 for(unsigned remove_successor=0;remove_successor<2;remove_successor++) {
  c3_sched_bridge_t b,w,before;c3_sched_key_t old,next,taken,zero={0};
  c3_sched_event_t e; c3_sched_remove_result_t r;
  c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000,.priority=2};
  assert(c3_sched_bridge_init(&b,8));
  assert(c3_sched_bridge_admit(&b,C3_SCHED_PRIVACY,0x1234,&q,0,0,0,0,0,&old,&w));
  assert(!c3_sched_bridge_admit_successor(&b,old,&q,0,0,0,0,0,&next,&w));
  assert(c3_sched_bridge_cancel(&b,old,&w));
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_BEGIN,zero,NULL,&w));
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_TAKE,zero,&taken,&w));
  q.start_hus=20000;q.priority=7;
  before=b;
  assert(!c3_sched_bridge_admit(&b,C3_SCHED_PRIVACY,0x1234,&q,0,0,0,0,0,&next,&w));
  assert(!memcmp(&b,&before,sizeof b));
  assert(c3_sched_bridge_admit_successor(&b,old,&q,0,0,0,0,0,&next,&w));
  assert(next.id!=old.id&&next.generation==old.generation);
  assert(c3_sched_bridge_lookup(&b,old,&e)&&e.timing.start_hus==10000&&e.timing.priority==2);
  assert(e.owners==C3_SCHED_OWNER_CALLBACK);
  assert(c3_sched_bridge_lookup(&b,next,&e)&&e.timing.start_hus==20000&&e.timing.priority==7);
  assert(e.family==C3_SCHED_PRIVACY&&e.producer_cookie==0x1234&&e.owners==C3_SCHED_OWNER_ARBITER);
  before=b;
  assert(!c3_sched_bridge_admit_successor(&b,old,&q,0,0,0,0,0,&taken,&w));
  assert(!memcmp(&b,&before,sizeof b));
  if(remove_successor) {
   assert(c3_sched_bridge_remove(&b,8,0x1234,0,&r,&w));
   assert(r.place==C3_SCHED_REMOVE_PENDING&&r.key.id==next.id&&r.timer_rearm);
   assert(c3_sched_bridge_lookup(&b,old,&e)&&e.owners==C3_SCHED_OWNER_CALLBACK);
  }
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_COMPLETE,old,NULL,&w));
  assert(!c3_sched_bridge_lookup(&b,old,&e));
  assert(c3_sched_bridge_cancel_dispatch(&b,C3_SCHED_CANCEL_END,zero,NULL,&w));
  before=b;
  assert(!c3_sched_bridge_admit_successor(&b,old,&q,0,0,0,0,0,&taken,&w));
  assert(!memcmp(&b,&before,sizeof b));
  if(!remove_successor) {
   assert(c3_sched_bridge_lookup(&b,next,&e));
   assert(c3_sched_bridge_prepare(&b,30,0,2,&taken,&w));assert(taken.id==next.id);
   assert(c3_sched_bridge_receipt(&b,next,C3_SCHED_START_NONE,&w));
   assert(c3_sched_bridge_receipt(&b,next,C3_SCHED_ARBITER_REMOVED,&w));
  }
  assert(c3_sched_bridge_next_generation(&b,9,&w));
 }
 puts("cancellation self-reinsert: PASS (distinct immutable identities, same cookie, exact completion/removal)");
}

static void admission_while_active(void)
{
 c3_sched_bridge_t b,w,before;c3_sched_key_t old,next,taken;
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=2000,.priority=5};
 assert(c3_sched_bridge_init(&b,1));
 assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,1,&q,0,0,0,0,2,&old,&w));
 assert(c3_sched_bridge_prepare(&b,14,0,2,&taken,&w));
 before=b;
 /* Equal-priority overlap refuses; native higher-priority active exception
  * may admit nominal overlap, but must not displace the active node. */
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_BIS,2,&q,0,0,0,0,2,&next,&w));
 assert(!memcmp(&b,&before,sizeof b));
 q.priority=255;
 assert(c3_sched_bridge_admit(&b,C3_SCHED_BIS,2,&q,0,0,0,0,2,&next,&w));
 assert(b.calendar.active.id==old.id&&b.calendar.arbiter_owned&&!b.calendar.cancel_count);
 c3_sched_remove_result_t removed;
 assert(c3_sched_bridge_remove(&b,1,2,0,&removed,&w));
 assert(removed.place==C3_SCHED_REMOVE_PENDING);
 q.start_hus=20000;
 assert(c3_sched_bridge_admit(&b,C3_SCHED_BIS,2,&q,0,0,0,0,2,&next,&w));
 assert(b.calendar.event_live&&b.calendar.active.id==old.id&&b.calendar.count==1);
 assert(!c3_sched_bridge_prepare(&b,30,0,2,&taken,&w));
 assert(c3_sched_bridge_receipt(&b,old,C3_SCHED_START_CONFIRMED,&w));
 assert(c3_sched_bridge_receipt(&b,old,C3_SCHED_ARBITER_REMOVED,&w));
 assert(c3_sched_bridge_detach_programmer(&b,old,&w));
 assert(c3_sched_bridge_prepare(&b,30,0,2,&taken,&w)&&taken.id==next.id);
 assert(c3_sched_bridge_receipt(&b,old,C3_SCHED_PROGRAM_RETIRED,&w));
 assert(c3_sched_bridge_receipt(&b,next,C3_SCHED_START_UNKNOWN,&w));
 before=b;q.start_hus=30000;
 assert(!c3_sched_bridge_admit(&b,C3_SCHED_SCAN,3,&q,0,0,0,0,2,&taken,&w));
 assert(!memcmp(&b,&before,sizeof b));
 puts("active admission: PASS (active protection, pending admission, independent programmer lifetime, uncertainty blocks)");
}
static void scan_reservation_protection(void)
{
 c3_sched_bridge_t bridge, workspace, before;
 c3_sched_key_t acl, scan={99,99};
 c3_iso_sched_request_t request={.start_hus=10000,.duration_hus=1000,.priority=1};
 assert(c3_sched_bridge_init(&bridge,1));
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_ACL,1,&request,0,0,0,0,0,&acl,&workspace));
 before=bridge;
 request.priority=255;
 assert(!c3_sched_bridge_admit(&bridge,C3_SCHED_SCAN,2,&request,0,0,0,0,0,&scan,&workspace));
 assert(!memcmp(&bridge,&before,sizeof bridge) && scan.id==99);
 request.start_hus=11000;
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_SCAN,2,&request,0,0,0,0,0,&scan,&workspace));
 assert(bridge.calendar.count==2 && bridge.calendar.pending[0].id==acl.id);
 assert(c3_sched_bridge_init(&bridge,1));
 request.start_hus=10000;
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_SCAN,2,&request,0,0,0,0,0,&scan,&workspace));
 before=bridge;
 request.priority=1;
 assert(!c3_sched_bridge_admit(&bridge,C3_SCHED_ACL,1,&request,0,0,100,0,0,&acl,&workspace));
 assert(!memcmp(&bridge,&before,sizeof bridge));
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_ACL,1,&request,0,0,0,0,0,&acl,&workspace));
 assert(bridge.calendar.count==1 && bridge.calendar.pending[0].id==acl.id);
 assert(bridge.calendar.cancel_count==1 && bridge.calendar.canceled[0].id==scan.id);
 assert(c3_sched_bridge_init(&bridge,1));
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_SCAN,2,&request,0,0,0,0,0,&scan,&workspace));
 c3_sched_key_t prepared;
 assert(c3_sched_bridge_prepare(&bridge,16,0,0,&prepared,&workspace));
 assert(prepared.id==scan.id);
 request.priority=255;
 before=bridge;
 assert(!c3_sched_bridge_admit(&bridge,C3_SCHED_BIS,1,&request,0,0,0,0,0,&acl,&workspace));
 assert(!memcmp(&bridge,&before,sizeof bridge));
 assert(c3_sched_bridge_receipt(&bridge,scan,C3_SCHED_START_CONFIRMED,&workspace));
 assert(c3_sched_bridge_receipt(&bridge,scan,C3_SCHED_ARBITER_REMOVED,&workspace));
 assert(c3_sched_bridge_detach_programmer(&bridge,scan,&workspace));
 before=bridge;
 assert(!c3_sched_bridge_admit(&bridge,C3_SCHED_BIS,1,&request,0,0,0,0,0,&acl,&workspace));
 assert(!memcmp(&bridge,&before,sizeof bridge));
 assert(c3_sched_bridge_receipt(&bridge,scan,C3_SCHED_PROGRAM_RETIRED,&workspace));
 assert(c3_sched_bridge_admit(&bridge,C3_SCHED_BIS,1,&request,0,0,0,0,0,&acl,&workspace));
 puts("scan reservation protection: PASS");
}
int main(void){admission();scan_reservation_protection();lifecycle();cancellation_dispatch();management();captured_rx_contract();overlapping_programs();native_remove();cancellation_reinsert();admission_while_active();return 0;}
