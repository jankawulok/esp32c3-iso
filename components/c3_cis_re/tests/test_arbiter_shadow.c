#include "c3_iso_arbiter_shadow.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_iso_sched_request_t request(uint64_t start,uint32_t duration,uint8_t priority)
{
    return (c3_iso_sched_request_t){.start_hus=start,.duration_hus=duration,.priority=priority};
}
static c3_iso_shadow_result_t run(const c3_iso_sched_request_t *a,uint8_t mode,uint32_t latest,
    const c3_iso_sched_request_t *active,const c3_iso_sched_request_t *p,unsigned n)
{
    c3_iso_shadow_result_t r;
    assert(c3_iso_arbiter_shadow_insert(a,mode,latest,active,p,n,0,0,0,&r));return r;
}
static void lifecycle(void)
{
 c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,7));
 c3_iso_shadow_node_t a={1,request(6000,1000,5)},b={2,request(8000,1000,5)};
 c3_iso_shadow_proposal_t p,stale;
 assert(c3_iso_shadow_calendar_propose(&c,&a,0,0,0,0,0,&p));
 stale=p;assert(c3_iso_shadow_calendar_commit(&c,&p));
 c3_iso_shadow_calendar_t saved=c;
 assert(!c3_iso_shadow_calendar_commit(&c,&stale) && !memcmp(&c,&saved,sizeof c));
 assert(c3_iso_shadow_calendar_propose(&c,&b,0,0,0,0,0,&p));
 assert(c3_iso_shadow_calendar_commit(&c,&p));
 a=(c3_iso_shadow_node_t){3,request(5000,5000,10)};
 assert(c3_iso_shadow_calendar_propose(&c,&a,0,0,0,0,0,&p));
 /* Mutating the proposed result cannot force geometry at commit. */
 p.result.displaced_mask=0;p.result.adjusted.start_hus=999;
 assert(c3_iso_shadow_calendar_commit(&c,&p));
 assert(c.count==1 && c.pending[0].id==3 && c.pending[0].request.start_hus==5000);
 assert(c.cancel_count==2);c3_iso_shadow_node_t victim;
 assert(c3_iso_shadow_calendar_cancel_peek(&c,&victim) && victim.id==1);
 b.id=1;assert(!c3_iso_shadow_calendar_propose(&c,&b,0,0,0,0,0,&p));
 saved=c;
 assert(!c3_iso_shadow_calendar_cancel_ack(&c,8,1));
 assert(!c3_iso_shadow_calendar_cancel_ack(&c,7,2));
 assert(!memcmp(&c,&saved,sizeof c));
 assert(c3_iso_shadow_calendar_cancel_ack(&c,7,1));
 assert(c3_iso_shadow_calendar_cancel_ack(&c,7,2));
 assert(!c3_iso_shadow_calendar_cancel_ack(&c,7,2));
 assert(!c3_iso_shadow_calendar_cancel_peek(&c,&victim));
 assert(!c3_iso_shadow_calendar_propose(&c,&b,0,0,0,0,0,&p)); /* no ABA reuse */
 /* Full queue refusal is transactional; revision exhaustion never wraps. */
 assert(c3_iso_shadow_calendar_init(&c,9));
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {
  a=(c3_iso_shadow_node_t){i+1,request(4000+2000*i,625,1)};
  assert(c3_iso_shadow_calendar_propose(&c,&a,0,0,0,0,0,&p));
  assert(c3_iso_shadow_calendar_commit(&c,&p));
 }
 a=(c3_iso_shadow_node_t){99,request(22000,625,1)};
 assert(c3_iso_shadow_calendar_propose(&c,&a,0,0,0,0,0,&p));saved=c;
 assert(!c3_iso_shadow_calendar_commit(&c,&p) && !memcmp(&c,&saved,sizeof c));
 a.request=request(3000,20000,2);
 assert(c3_iso_shadow_calendar_propose(&c,&a,0,0,0,0,0,&p));
 assert(c3_iso_shadow_calendar_commit(&c,&p) && c.cancel_count==8 && c.count==1);
 b=(c3_iso_shadow_node_t){100,request(3000,20000,3)};
 assert(c3_iso_shadow_calendar_propose(&c,&b,0,0,0,0,0,&p));saved=c;
 assert(!c3_iso_shadow_calendar_commit(&c,&p) && !memcmp(&c,&saved,sizeof c));
 c.revision=UINT32_MAX;
 assert(c3_iso_shadow_calendar_propose(&c,&b,0,0,0,0,0,&p));saved=c;
 assert(!c3_iso_shadow_calendar_commit(&c,&p) && !memcmp(&c,&saved,sizeof c));
}
static void cancel_retry(void)
{
 c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,1));
 c3_iso_shadow_node_t n={1,request(6000,625,1)},old;
 c3_iso_shadow_proposal_t p;
 assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
 assert(c3_iso_shadow_calendar_commit(&c,&p));
 n.id=2;assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
 assert(c3_iso_shadow_calendar_cancel(&c,1,1));
 assert(!c3_iso_shadow_calendar_commit(&c,&p)); /* cancellation invalidates */
 assert(!c3_iso_shadow_calendar_next_generation(&c,2));
 assert(c3_iso_shadow_calendar_cancel_peek(&c,&old) && old.id==1);
 assert(c3_iso_shadow_calendar_cancel_ack(&c,1,1));
 old.id=2; /* retry gets a new identity, same request */
 assert(c3_iso_shadow_calendar_propose(&c,&old,0,0,0,0,0,&p));
 assert(c3_iso_shadow_calendar_commit(&c,&p));
 assert(!c3_iso_shadow_calendar_cancel_ack(&c,1,1));
 assert(!c3_iso_shadow_calendar_next_generation(&c,2));
 assert(c3_iso_shadow_calendar_cancel(&c,1,2));
 assert(c3_iso_shadow_calendar_cancel_ack(&c,1,2));
 assert(c3_iso_shadow_calendar_next_generation(&c,2));
 assert(!c3_iso_shadow_calendar_cancel(&c,1,2));
 assert(!c3_iso_shadow_calendar_commit(&c,&p));
 assert(!c3_iso_shadow_calendar_next_generation(&c,2));
}
static void sequence(void)
{
 c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,11));
 unsigned admitted=0,acknowledged=0;uint32_t seed=0x341579u;
 for(unsigned step=1;step<=20000;step++) {
  seed=seed*1664525u+1013904223u;
  if(seed%3u==0 && c.count) {
   unsigned at=(seed>>8)%c.count;
   c3_iso_shadow_calendar_t saved=c;
   bool ok=c3_iso_shadow_calendar_cancel(&c,11,c.pending[at].id);
   if(!ok)assert(!memcmp(&c,&saved,sizeof c));
  } else if(seed%3u==1 && c.cancel_count) {
   c3_iso_shadow_node_t n;assert(c3_iso_shadow_calendar_cancel_peek(&c,&n));
   assert(c3_iso_shadow_calendar_cancel_ack(&c,11,n.id));++acknowledged;
   assert(!c3_iso_shadow_calendar_cancel_ack(&c,11,n.id));
  } else {
   c3_iso_shadow_node_t n={step,request(2000u+(seed>>8)%20000u,
       625u+(seed>>16)%4000u,(uint8_t)(seed%5u))};
   c3_iso_shadow_proposal_t p;assert(c3_iso_shadow_calendar_propose(&c,&n,1,0,0,0,0,&p));
   c3_iso_shadow_calendar_t saved=c;
   if(c3_iso_shadow_calendar_commit(&c,&p))++admitted;
   else assert(!memcmp(&c,&saved,sizeof c));
  }
  assert(admitted-acknowledged==c.count+c.cancel_count);
  for(unsigned i=0;i<c.count;i++)for(unsigned j=i+1;j<c.count;j++) {
   c3_iso_native_relation_t relation;
   assert(c3_iso_scheduler_native_conflict(&c.pending[i].request,&c.pending[j].request,&relation));
   assert(relation==C3_ISO_REL_BEFORE && c.pending[i].id!=c.pending[j].id);
  }
  for(unsigned i=0;i<c.cancel_count;i++) {
   for(unsigned j=0;j<c.count;j++)assert(c.canceled[i].id!=c.pending[j].id);
   for(unsigned j=i+1;j<c.cancel_count;j++)assert(c.canceled[i].id!=c.canceled[j].id);
  }
 }
}
static void comparison(void)
{
 /* Synthetic fixtures validate comparison logic, not native agreement. */
 c3_iso_shadow_observation_t o={.candidate=request(5000,5000,10),.complete=true,.victim_transfer_observed=true,
  .count=2,.pending={request(6000,1000,5),request(8000,1000,5)},
  .observed_allowed=true,.observed_start_hus=5000,.observed_displaced_mask=3};
 c3_iso_shadow_comparison_result_t r;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_MATCH);
 o.observed_start_hus++;o.observed_displaced_mask=1;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_MISMATCH);
 assert(r.differences==(C3_ISO_COMPARE_TIME|C3_ISO_COMPARE_VICTIMS));
 o.observed_displaced_mask=0;o.observed_allowed=false;
 assert(c3_iso_shadow_compare(&o,&r) && (r.differences&C3_ISO_COMPARE_DECISION));
 o.victim_transfer_observed=false;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_INCOMPLETE);
 o.victim_transfer_observed=true;o.complete=false;o.count=255;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_INCOMPLETE);
 o.complete=true;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_UNSUPPORTED);
 o.count=2;o.pending[1].start_hus=6500;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_UNSUPPORTED);
 o=(c3_iso_shadow_observation_t){.candidate=request(999,625,1),.complete=true,.victim_transfer_observed=true,
  .mode=1,.observed_allowed=true,.observed_start_hus=1624};
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_MATCH);
 o.mode=0;o.observed_allowed=false;o.observed_start_hus=999;
 assert(c3_iso_shadow_compare(&o,&r) && r.classification==C3_ISO_COMPARE_MATCH);
 assert(!c3_iso_shadow_compare(NULL,&r));
}
static void retry_fields(void)
{
 const unsigned priorities[]={0,1,240,250,255};
 for(unsigned options=0;options<=65535u;options++)for(unsigned i=0;i<5;i++) {
  c3_iso_shadow_retry_fields_t out={.options=123,.priority=77};
  bool eligible=(options/16384u)!=0 && (options/16u)%64u!=0;
  assert(c3_iso_shadow_retry_fields((uint16_t)options,(uint8_t)priorities[i],&out)==eligible);
  if(!eligible) { assert(out.options==123 && out.priority==77);continue; }
  assert((out.options&~0x3f0u)==(options&~0x3f0u));
  assert(((out.options>>4)&63u)+1==((options>>4)&63u));
  assert(out.priority==(priorities[i]+options%16u)%256u);
 }
 assert(!c3_iso_shadow_retry_fields(0xffff,255,NULL));
}
static void retry_scan(void)
{
 c3_iso_sched_request_t a=request(6000,625,250);
 c3_iso_sched_request_t b[]={request(6000,1000,1),request(8000,1000,255)};
 c3_iso_shadow_retry_result_t r;
 assert(c3_iso_shadow_retry_scan(&a,0x401f,0,b,2,&r));
 assert(r.decision==C3_ISO_RETRY_REINSERT && r.adjusted.start_hus==7250);
 assert(r.adjusted.priority==9 && r.fields.options==0x400f);
 assert(r.predecessor_plus_one==1 && r.comparisons==2);
 a.duration_hus=2000;
 assert(c3_iso_shadow_retry_scan(&a,0x8011,14,b,2,&r));
 assert(r.decision==C3_ISO_RETRY_DEFERRED && r.adjusted.start_hus==9125);
 assert(r.fields.options==0x8001 && r.adjusted.priority==251);
 assert(c3_iso_shadow_retry_scan(&a,0x4011,0,b,2,&r));
 assert(r.decision==C3_ISO_RETRY_REINSERT && r.adjusted.start_hus==9125);
 assert(r.predecessor_plus_one==2);
 assert(c3_iso_shadow_retry_scan(&a,0x400f,0,b,2,&r));
 assert(r.decision==C3_ISO_RETRY_INELIGIBLE && !r.comparisons && r.adjusted.start_hus==6000);
 /* ROM checks raw latest only after a collision shift, not before scan. */
 assert(c3_iso_shadow_retry_scan(&a,0x8011,0,NULL,0,&r));
 assert(r.decision==C3_ISO_RETRY_REINSERT && !r.comparisons);
 b[1].start_hus=6500;c3_iso_shadow_retry_result_t saved=r;
 assert(!c3_iso_shadow_retry_scan(&a,0x4011,0,b,2,&r));
 assert(!memcmp(&r,&saved,sizeof r));
 a=request(C3_ISO_SCHED_WRAP-500,625,1);
 b[0]=request(C3_ISO_SCHED_WRAP-625,1250,1);
 assert(c3_iso_shadow_retry_scan(&a,0x4011,0,b,1,&r));
 assert(r.decision==C3_ISO_RETRY_REINSERT && r.adjusted.start_hus==750);
 uint32_t seed=0x124510u;
 for(unsigned k=0;k<10000;k++) {
  seed=seed*1664525u+1013904223u;
  a=request(2000u+seed%12000u,625u+(seed>>10)%4000u,(uint8_t)seed);
  c3_iso_sched_request_t list[4];
  for(unsigned i=0;i<4;i++)list[i]=request(4000u+3000u*i,1000u,(uint8_t)(i*60));
  uint64_t original=a.start_hus;
  assert(c3_iso_shadow_retry_scan(&a,0x401f,0,list,4,&r));
  assert(r.decision==C3_ISO_RETRY_REINSERT && r.comparisons<=4);
  assert(a.start_hus==original && r.adjusted.start_hus%625==original%625);
  for(unsigned i=0;i<4;i++) {
   c3_iso_native_relation_t rel;
   assert(c3_iso_scheduler_native_conflict(&r.adjusted,&list[i],&rel));
   assert(rel==C3_ISO_REL_BEFORE || rel==C3_ISO_REL_AFTER);
  }
 }
}
static void deferred_pass(void)
{
 c3_iso_shadow_retry_node_t pending[]={{.node={1,request(6000,1000,10)}}};
 c3_iso_shadow_retry_node_t deferred[]={
  {.node={2,request(6000,625,1)},.options=0x4011},
  {.node={3,request(6000,625,2)},.options=0x4012},
  {.node={4,request(6000,625,3)},.options=0x4001},
  {.node={5,request(6000,625,4)},.options=0x8011,.latest_coarse=11}};
 c3_iso_shadow_retry_pass_t r;
 assert(c3_iso_shadow_retry_pass(pending,1,deferred,4,&r));
 assert(r.processed==4 && r.reinserted==2 && r.pending_count==3 && r.deferred_count==2);
 assert(r.pending[0].node.id==1 && r.pending[1].node.id==2 && r.pending[2].node.id==3);
 assert(r.pending[1].node.request.start_hus==7250 && r.pending[2].node.request.start_hus==7875);
 assert(r.pending[1].options==0x4001 && r.pending[2].options==0x4002);
 assert(r.deferred[0].node.id==4 && r.deferred[1].node.id==5 && r.software_interrupt_needed);
 assert(r.deferred[1].node.request.start_hus==7250 && r.deferred[1].options==0x8001);
 assert(deferred[0].node.request.start_hus==6000); /* inputs immutable */
 c3_iso_shadow_retry_pass_t saved=r;
 deferred[1].node.id=2;
 assert(!c3_iso_shadow_retry_pass(pending,1,deferred,4,&r) && !memcmp(&r,&saved,sizeof r));
 deferred[1].node.id=3;
 assert(!c3_iso_shadow_retry_pass(pending,1,deferred,8,&r)); /* capacity */
 assert(!memcmp(&r,&saved,sizeof r));
 assert(c3_iso_shadow_retry_pass(pending,1,deferred,2,&r));
 assert(!r.software_interrupt_needed && r.deferred_count==0 && r.reinserted==2);
 assert(c3_iso_shadow_retry_pass(pending,1,NULL,0,&r));
 assert(r.pending_count==1 && !r.processed && !r.software_interrupt_needed);
 /* Each original node gets one aging step, never a repeat in this pass. */
 deferred[0].options=0x4031;
 assert(c3_iso_shadow_retry_pass(pending,1,deferred,1,&r));
 assert(r.pending[1].options==0x4021 && r.pending[1].node.request.priority==2);
 for(unsigned fine=0;fine<625;fine++) {
  c3_iso_shadow_retry_node_t seven[7];
  pending[0].node.request=request(6250+fine,1000,10);
  for(unsigned i=0;i<7;i++)seven[i]=(c3_iso_shadow_retry_node_t){
   .node={i+2,request(6250+fine,625+i*20,250)},.options=0x401f};
  assert(c3_iso_shadow_retry_pass(pending,1,seven,7,&r));
  assert(r.pending_count==8 && !r.deferred_count && r.processed==7 && r.reinserted==7);
  for(unsigned i=1;i<8;i++) {
   assert(r.pending[i].node.id==i+1 && r.pending[i].node.request.start_hus%625==fine);
   assert(r.pending[i].node.request.priority==9 && r.pending[i].options==0x400f);
   c3_iso_native_relation_t relation;
   assert(c3_iso_scheduler_native_conflict(&r.pending[i-1].node.request,&r.pending[i].node.request,&relation));
   assert(relation==C3_ISO_REL_BEFORE);
  }
 }
}
static void dispatch(void)
{
 c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,41));
 c3_iso_shadow_proposal_t p;
 for(unsigned id=1;id<=3;id++) {
  c3_iso_shadow_node_t n={id,request(4000+2000*id,625,1)};
  assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
  assert(c3_iso_shadow_calendar_commit(&c,&p));
 }
 assert(c3_iso_shadow_calendar_cancel(&c,41,1));
 assert(c3_iso_shadow_calendar_cancel(&c,41,2));
 assert(c3_iso_shadow_dispatch_begin(&c) && c.dispatch_remaining==2);
 c3_iso_shadow_node_t node;
 assert(c3_iso_shadow_dispatch_take(&c,&node) && node.id==1);
 assert(c.cancel_count==1 && c.canceled[0].id==2 && c.callback_pending);
 c3_iso_shadow_calendar_t saved=c;
 assert(!c3_iso_shadow_dispatch_begin(&c));
 assert(!c3_iso_shadow_dispatch_take(&c,&node));
 assert(!c3_iso_shadow_dispatch_end(&c));
 assert(!c3_iso_shadow_calendar_cancel_ack(&c,41,2));
 assert(!c3_iso_shadow_dispatch_complete(&c,42,1));
 assert(!c3_iso_shadow_dispatch_complete(&c,41,2));
 assert(!memcmp(&c,&saved,sizeof c));
 /* Model work appended by callback: exclude from this initial-count pass. */
 assert(c3_iso_shadow_calendar_cancel(&c,41,3));
 assert(c3_iso_shadow_dispatch_complete(&c,41,1));
 assert(!c3_iso_shadow_dispatch_complete(&c,41,1));
 assert(c3_iso_shadow_dispatch_take(&c,&node) && node.id==2);
 assert(c3_iso_shadow_dispatch_complete(&c,41,2));
 assert(!c3_iso_shadow_dispatch_take(&c,&node));
 assert(c3_iso_shadow_dispatch_end(&c) && c.cancel_count==1 && c.canceled[0].id==3);
 assert(!c3_iso_shadow_calendar_next_generation(&c,42));
 assert(c3_iso_shadow_dispatch_begin(&c));
 assert(c3_iso_shadow_dispatch_take(&c,&node) && node.id==3);
 assert(!c.count && !c.cancel_count && c.callback_pending);
 assert(!c3_iso_shadow_calendar_next_generation(&c,42));
 assert(c3_iso_shadow_dispatch_complete(&c,41,3));
 assert(c3_iso_shadow_dispatch_end(&c));
 assert(c3_iso_shadow_calendar_next_generation(&c,42));
 assert(!c3_iso_shadow_dispatch_complete(&c,41,3));
 assert(c3_iso_shadow_dispatch_begin(&c));
 assert(!c3_iso_shadow_dispatch_take(&c,&node));
 assert(c3_iso_shadow_dispatch_end(&c));
 /* Full initial queue with one newly canceled event per modeled callback. */
 assert(c3_iso_shadow_calendar_init(&c,50));
 for(unsigned id=1;id<=8;id++) {
  c3_iso_shadow_node_t n={id,request(4000+2000*id,625,1)};
  assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
  assert(c3_iso_shadow_calendar_commit(&c,&p));
  assert(c3_iso_shadow_calendar_cancel(&c,50,id));
 }
 assert(c3_iso_shadow_dispatch_begin(&c));
 for(unsigned id=1;id<=8;id++) {
  assert(c3_iso_shadow_dispatch_take(&c,&node) && node.id==id);
  c3_iso_shadow_node_t n={id+8,request(4000+2000*id,625,1)};
  assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
  assert(c3_iso_shadow_calendar_commit(&c,&p));
  assert(c3_iso_shadow_calendar_cancel(&c,50,n.id));
  assert(c3_iso_shadow_dispatch_complete(&c,50,id));
 }
 assert(c3_iso_shadow_dispatch_end(&c) && c.cancel_count==8);
 for(unsigned i=0;i<8;i++)assert(c.canceled[i].id==i+9);
}
static void preparation(void)
{
 /* Independent local-horizon oracle: inclusive target +/-625HUS window. */
 for(unsigned wrapping=0;wrapping<2;wrapping++)for(unsigned delay=0;delay<=5;delay++)
 for(unsigned fine=0;fine<625;fine++)for(int offset=-1300;offset<=1300;offset+=25) {
  uint64_t target=(wrapping?C3_ISO_SCHED_WRAP-500:10000)+fine;
  target%=C3_ISO_SCHED_WRAP;
  uint64_t anchor=(target+(uint64_t)delay*625)%C3_ISO_SCHED_WRAP;
  uint64_t now=(target+C3_ISO_SCHED_WRAP+offset)%C3_ISO_SCHED_WRAP;
  c3_iso_sched_request_t node=request(anchor,625,1);c3_iso_shadow_prepare_t result;
  assert(c3_iso_shadow_prepare_classify(&node,(uint32_t)(now/625),(uint32_t)(now%625),delay,&result));
  c3_iso_shadow_prepare_t expected=offset>625?C3_ISO_PREPARE_LATE:
      (offset< -625?C3_ISO_PREPARE_WAIT:C3_ISO_PREPARE_DUE);
  assert(result==expected);
  assert(c3_iso_shadow_prepare_raw((uint32_t)(anchor/625),(uint32_t)(anchor%625),
      (uint32_t)(now/625),(uint32_t)(now%625),delay,&result));
  assert(result==expected);
 }
 c3_iso_sched_request_t node=request(10000,625,1);c3_iso_shadow_prepare_t r=C3_ISO_PREPARE_WAIT;
 assert(!c3_iso_shadow_prepare_classify(&node,0,625,0,&r) && r==C3_ISO_PREPARE_WAIT);
 assert(!c3_iso_shadow_prepare_classify(&node,0x10000000,0,0,&r));
 c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,1));
 c3_iso_shadow_timer_plan_t plan;
 assert(c3_iso_shadow_timer_plan(&c,0,0,3,&plan));
 assert(!plan.has_head && plan.target.coarse==UINT32_MAX && !plan.target.fine);
 c3_iso_shadow_node_t n={1,request(10000,625,1)};c3_iso_shadow_proposal_t p;
 assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,3,&p));
 assert(c3_iso_shadow_calendar_commit(&c,&p));
 assert(c3_iso_shadow_timer_plan(&c,0,0,3,&plan));
 assert(plan.has_head && plan.head_id==1 && plan.generation==1 && plan.revision==c.revision);
 assert(plan.target.coarse==13 && !plan.target.fine && plan.head_timing==C3_ISO_PREPARE_WAIT);
 assert(c3_iso_shadow_timer_plan(&c,13,0,3,&plan));
 assert(plan.head_timing==C3_ISO_PREPARE_DUE && plan.target.coarse==13 && plan.target.fine==400);
 assert(c3_iso_shadow_timer_plan(&c,15,0,3,&plan));
 assert(plan.head_timing==C3_ISO_PREPARE_LATE); /* no silent skip/removal */
 assert(c.count==1 && c.pending[0].id==1);
 c3_iso_shadow_timer_plan_t saved=plan;
 assert(!c3_iso_shadow_timer_plan(&c,0,625,3,&plan) && !memcmp(&plan,&saved,sizeof plan));
 assert(c3_iso_shadow_calendar_cancel(&c,1,1));
 assert(c3_iso_shadow_timer_plan(&c,15,0,3,&plan) && !plan.has_head);
}
static void active_lifetime(void)
{
 for(unsigned scenario=0;scenario<4;scenario++) {
  c3_iso_shadow_calendar_t c;assert(c3_iso_shadow_calendar_init(&c,61));
  c3_iso_shadow_node_t n={1,request(10000,625,1)},taken;
  c3_iso_shadow_proposal_t p;
  assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,3,&p));
  assert(c3_iso_shadow_calendar_commit(&c,&p));
  c3_iso_shadow_calendar_t saved=c;
  assert(!c3_iso_shadow_prepare_take(&c,0,0,3,&taken)); /* WAIT */
  assert(!c3_iso_shadow_prepare_take(&c,15,1,3,&taken)); /* LATE */
  assert(!memcmp(&c,&saved,sizeof c));
  assert(c3_iso_shadow_prepare_take(&c,13,0,3,&taken));
  assert(taken.id==1 && !c.count && c.event_live && c.arbiter_owned && c.start_callback_pending);
  saved=c;
  assert(!c3_iso_shadow_active_removed(&c,60,1)); /* stale generation, including during start */
  assert(!c3_iso_shadow_program_retired(&c,61,1));
  assert(!c3_iso_shadow_calendar_next_generation(&c,62));
  assert(!c3_iso_shadow_start_complete(&c,60,1,C3_ISO_PUBLICATION_NONE));
  assert(!c3_iso_shadow_start_complete(&c,61,2,C3_ISO_PUBLICATION_NONE));
  n.id=2;assert(c3_iso_shadow_calendar_propose(&c,&n,0,0,0,0,0,&p));
  assert(p.result.decision!=C3_ISO_SHADOW_ALLOW); /* valid proposal, conflicting active geometry */
  assert(!memcmp(&c,&saved,sizeof c));
  c3_iso_shadow_publication_t publication=scenario==0?C3_ISO_PUBLICATION_NONE:
      (scenario==3?C3_ISO_PUBLICATION_UNKNOWN:C3_ISO_PUBLICATION_CONFIRMED);
  assert(c3_iso_shadow_start_complete(&c,61,1,publication));
  assert(!c3_iso_shadow_start_complete(&c,61,1,publication));
  if(scenario==3) {
   assert(c.uncertain && c.event_live);saved=c;
   assert(!c3_iso_shadow_active_removed(&c,61,1));
   assert(!c3_iso_shadow_program_retired(&c,61,1));
   assert(!c3_iso_shadow_calendar_next_generation(&c,62));
   assert(!memcmp(&c,&saved,sizeof c));continue;
  }
  if(scenario==2) {
   assert(c3_iso_shadow_program_retired(&c,61,1));
   assert(c.event_live && c.arbiter_owned && !c.programmer_owned);
   assert(!c3_iso_shadow_program_retired(&c,61,1));
  }
  assert(c3_iso_shadow_active_removed(&c,61,1));
  if(scenario==1) {
   assert(c.event_live && !c.arbiter_owned && c.programmer_owned);
   assert(!c3_iso_shadow_calendar_next_generation(&c,62));
   assert(c3_iso_shadow_program_retired(&c,61,1));
  }
  assert(!c.event_live && !c.arbiter_owned && !c.programmer_owned);
  assert(!c3_iso_shadow_program_retired(&c,61,1));
  assert(!c3_iso_shadow_active_removed(&c,61,1));
  assert(c3_iso_shadow_calendar_next_generation(&c,62));
 }
}
static void noop_replay(void)
{
 c3_iso_shadow_calendar_t scratch;
 c3_iso_shadow_noop_receipt_t r={.object=0x1234,.active_before=0x1234,
  .queue_before=0x0303,.queue_after=0x0303,.kind=1,.retired=true,
  .requested_coarse=16,.callback_coarse=13,.duration_hus=625,.prog_delay=3};
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_MATCH);
 assert(!scratch.event_live && !scratch.count);
 r.active_after=0x5678;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_MISMATCH);
 r.active_after=0;r.queue_after=0x0404;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_MISMATCH);
 r.queue_after=r.queue_before;r.remove_rc=1;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_MISMATCH);
 r.remove_rc=0;r.callback_coarse=0;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
 r.callback_coarse=13;r.callback_fine=625;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_UNSUPPORTED);
 r.callback_fine=0;r.kind=2;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
 r.kind=1;r.retired=false;
 assert(c3_iso_shadow_noop_replay(&r,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
}
static void rx_replay(void)
{
 c3_iso_shadow_calendar_t scratch;
 for(unsigned slot=0;slot<16;slot++) {
  c3_iso_shadow_rx_receipt_t r={.request=request(10000,2000,5),
   .object=0x1234,.remove_before=0x1234,
   .expected_callback=0x100,.published_callback=0x100,.pop_callback=0x100,
   .expected_token=55,.published_token=55,.pop_token=55,
   .publish_before={slot,slot,0,0},.publish_after={slot,(slot+1)&15,1,1},
   .pop_before={slot,(slot+1)&15,1,1},.pop_after={(slot+1)&15,(slot+1)&15,0,0},
   .publication_slot=slot,.pop_slot=slot,.callback_coarse=13,.prog_delay=3,
   .complete=true,.eof_seen=true,.retired=true};
  assert(c3_iso_shadow_rx_replay(&r,&scratch)==C3_ISO_COMPARE_MATCH && !scratch.event_live);
  c3_iso_shadow_rx_receipt_t bad=r;bad.pop_token++;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.published_callback++;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.pop_after.valid=1;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.publish_after.producer=slot;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.remove_after=0x5678;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_UNSUPPORTED);
  bad=r;bad.remove_after=bad.object;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.pop_slot=(slot+1)&15;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_MISMATCH);
  bad=r;bad.pop_before.count=2;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_UNSUPPORTED);
  bad=r;bad.complete=false;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
  bad=r;bad.retired=false;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
  bad=r;bad.eof_seen=false;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
  bad=r;bad.callback_coarse=15;
  assert(c3_iso_shadow_rx_replay(&bad,&scratch)==C3_ISO_COMPARE_INCOMPLETE);
 }
}
int main(void)
{
    lifecycle();cancel_retry();sequence();comparison();retry_fields();retry_scan();deferred_pass();dispatch();preparation();active_lifetime();noop_replay();rx_replay();
    c3_iso_sched_request_t a=request(999,625,10);
    c3_iso_shadow_result_t r=run(&a,0,0,NULL,NULL,0);
    assert(r.decision==C3_ISO_SHADOW_LATE && r.adjusted.start_hus==999);
    r=run(&a,1,0,NULL,NULL,0);
    assert(r.decision==C3_ISO_SHADOW_ALLOW && r.adjusted.start_hus==1624);
    assert(r.adjusted.start_hus%625u==a.start_hus%625u);
    c3_iso_sched_request_t p[2]={request(6000,1000,5),request(8000,1000,5)};
    c3_iso_sched_request_t before[2];memcpy(before,p,sizeof p);
    a=request(5000,5000,10);
    r=run(&a,0,0,NULL,p,2);
    assert(r.decision==C3_ISO_SHADOW_ALLOW && r.displaced_mask==3 &&
        r.predecessor_plus_one==0 && r.comparisons==2);
    assert(!memcmp(before,p,sizeof p) && a.start_hus==5000);
    /* Later higher-priority conflict must not commit the earlier victim. */
    p[1].priority=20;
    r=run(&a,0,0,NULL,p,2);
    assert(r.decision==C3_ISO_SHADOW_CONFLICT && !r.displaced_mask);
    /* A movable candidate clears the complete tentative victim run. */
    r=run(&a,1,0,NULL,p,2);
    assert(r.decision==C3_ISO_SHADOW_ALLOW && !r.displaced_mask &&
        r.adjusted.start_hus==9375 && r.predecessor_plus_one==2);
    r=run(&a,2,20,NULL,p,2);
    assert(r.decision==C3_ISO_SHADOW_DEADLINE && !r.displaced_mask && r.adjusted.start_hus==9375);
    /* Raw native coarse bound uses floor(duration/625), not ceil. */
    a=request(5000,626,10);r=run(&a,2,9,NULL,NULL,0);
    assert(r.decision==C3_ISO_SHADOW_ALLOW);
    a.duration_hus=1250;r=run(&a,2,9,NULL,NULL,0);
    assert(r.decision==C3_ISO_SHADOW_DEADLINE);
    c3_iso_sched_request_t active=request(5000,3000,5);
    a=request(6000,625,10);p[0]=request(9000,1000,5);
    r=run(&a,0,0,&active,p,1);
    assert(r.decision==C3_ISO_SHADOW_ALLOW && !r.displaced_mask && r.comparisons==1);
    a.priority=5;r=run(&a,0,0,&active,p,1);
    assert(r.decision==C3_ISO_SHADOW_CONFLICT);
    a=request(C3_ISO_SCHED_WRAP-1250,1250,10);
    assert(c3_iso_arbiter_shadow_insert(&a,2,0,NULL,NULL,0,0x0ffffff0,0,0,&r));
    assert(r.decision==C3_ISO_SHADOW_ALLOW);
    assert(c3_iso_arbiter_shadow_insert(&a,2,0x0fffffff,NULL,NULL,0,0x0ffffff0,0,0,&r));
    assert(r.decision==C3_ISO_SHADOW_DEADLINE);
    a=request(C3_ISO_SCHED_WRAP-1500u,3000,10);
    p[0]=request(C3_ISO_SCHED_WRAP-1000u,625,5);p[1]=request(500,625,5);
    assert(c3_iso_arbiter_shadow_insert(&a,0,0,NULL,p,2,0x0ffffff6,0,0,&r));
    assert(r.decision==C3_ISO_SHADOW_ALLOW && r.displaced_mask==3u);
    /* Unsupported geometry is transactional, including overlapping pending lists. */
    a=request(5000,1000,10);p[0]=request(6000,1000,5);p[1]=request(6500,1000,5);
    c3_iso_shadow_result_t saved=r;
    assert(!c3_iso_arbiter_shadow_insert(&a,0,0,NULL,p,2,0,0,0,&r));
    assert(!memcmp(&r,&saved,sizeof r));
    assert(!c3_iso_arbiter_shadow_insert(&a,4,0,NULL,NULL,0,0,0,0,&r));
    assert(!memcmp(&r,&saved,sizeof r));
    p[0]=request(8000,625,5);p[1]=request(6000,625,5);
    assert(!c3_iso_arbiter_shadow_insert(&a,0,0,NULL,p,2,0,0,0,&r));
    assert(!memcmp(&r,&saved,sizeof r));
    r.adjusted=a;saved=r;
    assert(!c3_iso_arbiter_shadow_insert(&r.adjusted,0,0,NULL,NULL,0,0,0,0,&r));
    assert(!memcmp(&r,&saved,sizeof r));
    /* Pairwise order alone cannot authorize a list winding across half-wrap. */
    p[0]=request(0,625,5);p[1]=request(C3_ISO_SCHED_WRAP/2u+625u,625,5);
    assert(!c3_iso_arbiter_shadow_insert(&a,0,0,NULL,p,2,0,0,0,&r));
    assert(!memcmp(&r,&saved,sizeof r));
    /* Accepted no-active transactions leave no overlapping kept pending node. */
    uint32_t seed=0x531101u;
    for(unsigned iteration=0;iteration<10000u;++iteration) {
        c3_iso_sched_request_t list[6];
        for(unsigned i=0;i<6u;++i){seed=seed*1664525u+1013904223u;list[i]=request(4000u+1500u*i,625u+seed%376u,(uint8_t)(seed%4u));}
        seed=seed*1664525u+1013904223u;
        a=request(2000u+seed%14000u,625u+(seed>>8)%7000u,(uint8_t)((seed>>16)%4u));
        r=run(&a,(uint8_t)(iteration%3u),100,NULL,list,6);
        if(r.decision!=C3_ISO_SHADOW_ALLOW){assert(!r.displaced_mask);continue;}
        assert(!(r.displaced_mask&~63u));
        assert(r.comparisons<=6u);
        unsigned run=r.displaced_mask;
        if(run){while(!(run&1u))run>>=1;assert(!(run&(run+1u)));}
        if(r.predecessor_plus_one)assert(!(r.displaced_mask&(1u<<(r.predecessor_plus_one-1u))));
        for(unsigned i=0;i<6u;++i) {
            if(r.displaced_mask&(1u<<i)){assert(a.priority>list[i].priority);continue;}
            c3_iso_native_relation_t relation;
            assert(c3_iso_scheduler_native_conflict(&r.adjusted,&list[i],&relation));
            assert(relation==C3_ISO_REL_BEFORE || relation==C3_ISO_REL_AFTER);
        }
    }
    puts("arbiter shadow: PASS (10000 transaction invariants)");
    {
     static const uint64_t samples[]={0u,1u,624u,625u,626u,0xffffu,0x10000u,
      (uint64_t)0x0ffffffeu*625u+624u,C3_ISO_SCHED_WRAP-1u};
     for(unsigned i=0;i<sizeof samples/sizeof samples[0];i++) {
      c3_iso_sched_request_t q=request(samples[i],625u,1u);
      c3_iso_shadow_prepare_t got,ref;
      uint32_t c=(uint32_t)(samples[i]/625u),f=(uint32_t)(samples[i]%625u);
      assert(c3_iso_shadow_prepare_classify(&q,c,f,2u,&got));
      assert(c3_iso_shadow_prepare_raw(c,f,c,f,2u,&ref)&&got==ref);
      uint64_t wrap_cmp=samples[i]<C3_ISO_SCHED_WRAP/2u?samples[i]+1250u:samples[i]-1250u;
      c3_iso_sched_request_t q2=request(wrap_cmp,625u,1u);
      c3_iso_native_relation_t rel;
      assert(c3_iso_scheduler_native_conflict(&q,&q2,&rel));
      assert(rel==(wrap_cmp>samples[i]?C3_ISO_REL_BEFORE:C3_ISO_REL_AFTER));
     }
    }
}
