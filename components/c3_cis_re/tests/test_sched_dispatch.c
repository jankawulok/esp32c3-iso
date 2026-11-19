#include "c3_sched_dispatch.h"
#include "c3_sched_entry.h"
#include "c3_sched_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_engine_t engine;c3_sched_dispatch_t dispatch;c3_sched_dispatch_ticket_t ticket;
 c3_sched_entry_box_t mailbox;
 c3_sched_engine_driver_t io;c3_sched_program_snapshot_t before,after;
 c3_sched_engine_callback_t order[16];unsigned calls,mode,sets;uint8_t repost;uint32_t coarse,hs_target;
 c3_iso_timer_target_t hus_target;bool post_on_set,fail_set;
} fixture_t;
static void put(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
static bool now(void *ctx,uint32_t *c,uint32_t *f)
{fixture_t *x=ctx;*c=x->coarse;*f=0;return true;}
static void add(fixture_t *x,uintptr_t cookie,uint32_t coarse,c3_sched_key_t *key)
{
 uint8_t raw[36]={0};put(raw+4,coarse);put(raw+16,1000);raw[22]=5;
 put(raw+24,0x40001234);put(raw+32,0x40005678);
 assert(c3_sched_engine_admit(&x->engine,C3_SCHED_ACL,cookie,raw,sizeof raw,0,0,2,key));
}
static bool invoke(void *ctx,c3_sched_engine_callback_t kind,c3_sched_key_t key,
 uint32_t target,uintptr_t argument,c3_sched_engine_callback_receipt_t *receipt)
{
 fixture_t *x=ctx;(void)key;assert(target&&argument&&x->calls<16);x->order[x->calls++]=kind;
 c3_sched_dispatch_result_t out,saved;memset(&out,0x5a,sizeof out);saved=out;
 assert(!c3_sched_dispatch_run(&x->dispatch,&x->engine,&x->io,2,3,&out));
 assert(!memcmp(&out,&saved,sizeof out));
 if(x->repost)assert(c3_sched_dispatch_post(&x->dispatch,&x->engine,x->ticket,x->repost));
 if(x->mode==2)return false;
 if(x->mode==3)x->engine.hs_owner.epoch++;
 if(kind==C3_ENGINE_START) {
  c3_sched_remove_result_t removed;
  assert(c3_sched_engine_remove(&x->engine,argument,1,&removed));
  if(x->mode==4) {
   put(x->after.raw,16);put(x->after.raw+4,0x40380000);put(x->after.raw+8,77);
   x->after.raw[12]=1;x->after.raw[257]=1;x->after.raw[258]=1;
  }
 } else if(kind==C3_ENGINE_CANCEL&&x->mode==1) {
  c3_sched_key_t added;add(x,99,64,&added);assert(c3_sched_engine_cancel(&x->engine,added));
 }
 *receipt=(c3_sched_engine_callback_receipt_t){.scope_exclusive=true,.before=&x->before,.after=&x->after,
  .backing=kind==C3_ENGINE_START&&x->mode==4?0x5000:0};
 return true;
}
static void activate(c3_sched_timer_owner_t *owner)
{
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,
 .timer_disabled=true,.sleep_mirror_disabled=true,.irq_quiescent=true,.callbacks_quiescent=true,
 .programmer_empty=true,.calendar_empty=true};c3_sched_timer_ticket_t t;
 assert(c3_sched_timer_transfer_begin(owner,C3_TIMER_COMPONENT,&q,&t));
 assert(c3_sched_timer_transfer_complete(owner,t,&q,true)); /* synthetic, no hardware proof */
}
static void init(fixture_t *x)
{
 memset(x,0,sizeof *x);x->coarse=14;x->io=(c3_sched_engine_driver_t){x,now,invoke};
 assert(c3_sched_engine_init(&x->engine,1,5,10000));
 assert(!c3_sched_dispatch_init(&x->dispatch,&x->engine,&x->ticket));
 activate(&x->engine.hs_owner);activate(&x->engine.hus_owner);
 assert(c3_sched_dispatch_init(&x->dispatch,&x->engine,&x->ticket));
 assert(c3_sched_entry_box_arm(&x->mailbox,x->ticket));
}
static void seed(fixture_t *x)
{
 c3_sched_key_t a,b;add(x,1,16,&a);add(x,2,32,&b);assert(c3_sched_engine_cancel(&x->engine,b));
 uint32_t id;bool rearm;assert(c3_sched_alarm_set(&x->engine.alarms,100,14,0x40001234,0,0,&id,&rearm));
 assert(c3_sched_dispatch_post(&x->dispatch,&x->engine,x->ticket,C3_DISPATCH_ALL));
}
static void order_budget(void)
{
 for(unsigned budget=1;budget<=3;budget++) {
  fixture_t x;init(&x);seed(&x);c3_sched_dispatch_result_t r;
  assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,budget,&r));
  unsigned calls=budget>1?2:1;
  assert(x.calls==calls&&x.order[0]==C3_ENGINE_ALARM);
  if(budget>1)assert(x.order[1]==C3_ENGINE_START);
  assert(!r.fault&&r.kick_check_required==(budget>1));
  assert((r.attempted&7)==((1u<<calls)-1));
  assert(r.pending==(C3_DISPATCH_ALL&~r.attempted));
  if(budget>1) {
   assert(x.dispatch.kick_pending&&r.kick_serial==1);
   /* Synthetic completion only: no native kick/skip was executed. */
   assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,r.kick_serial));
   assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
   assert(x.calls==3&&x.order[2]==C3_ENGINE_CANCEL);
  }
 }
}
static void retained(void)
{
 fixture_t x;init(&x);c3_sched_key_t a;add(&x,1,16,&a);x.repost=C3_DISPATCH_HUS;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 c3_sched_dispatch_result_t r;
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(x.calls==1&&r.pending==C3_DISPATCH_HUS&&r.kick_check_required);
 assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,r.kick_serial));
 x.repost=0;assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(x.calls==1&&!r.pending&&r.hus==C3_ENGINE_IDLE&&(r.rearm&C3_DISPATCH_HUS));
 /* Callback-created deferred work must survive the current bounded SW pass. */
 init(&x);add(&x,2,32,&a);assert(c3_sched_engine_cancel(&x.engine,a));x.mode=1;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_SW));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(x.calls==1&&r.pending==C3_DISPATCH_SW&&x.engine.bridge.calendar.cancel_count==1);
 x.mode=0;assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(x.calls==2&&!r.pending&&!x.engine.bridge.calendar.cancel_count);
 /* Late events create retained SW work; no notification executes implicitly. */
 init(&x);add(&x,1,16,&a);x.coarse=20;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(!x.calls&&r.hus==C3_ENGINE_LATE&&r.pending==C3_DISPATCH_SW);
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r)&&x.calls==1&&!r.pending);
}
static void busy_fault(void)
{
 fixture_t x;init(&x);seed(&x);c3_sched_dispatch_result_t r,saved;memset(&r,0x5a,sizeof r);saved=r;
 for(unsigned i=0;i<2;i++) {
  if(i)x.engine.hs_command.busy=true;else x.engine.dispatch_busy=true;
  c3_sched_dispatch_t prior=x.dispatch;
  assert(!c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
  assert(!x.calls&&!memcmp(&prior,&x.dispatch,sizeof prior)&&!memcmp(&r,&saved,sizeof r));
  x.engine.dispatch_busy=false;x.engine.hs_command.busy=false;
 }
 for(unsigned mode=2;mode<=3;mode++) {
  init(&x);seed(&x);x.mode=mode;
  assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
  assert(r.fault&&x.calls==1&&x.dispatch.uncertain&&x.engine.fault&&r.pending==C3_DISPATCH_ALL);
  assert(!c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
  assert(!c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r)&&x.calls==1);
 }
 init(&x);c3_sched_dispatch_ticket_t stale=x.ticket;stale.hs_epoch++;
 assert(!c3_sched_dispatch_post(&x.dispatch,&x.engine,stale,1));
 assert(!c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,8));
 assert(!c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,0));
 assert(!x.dispatch.pending&&!x.dispatch.uncertain);
}
static bool hus_set(void *ctx,c3_iso_timer_target_t target)
{
 fixture_t *x=ctx;x->sets++;x->hus_target=target;
 c3_sched_dispatch_result_t r;
 assert(!c3_sched_dispatch_run(&x->dispatch,&x->engine,&x->io,2,3,&r));
 if(x->post_on_set)assert(c3_sched_dispatch_post(&x->dispatch,&x->engine,x->ticket,C3_DISPATCH_HUS));
 return !x->fail_set;
}
static bool hus_read(void *ctx,c3_sched_timer_readback_t *r)
{
 fixture_t *x=ctx;
 *r=(c3_sched_timer_readback_t){.sleep_coarse=x->hus_target.coarse,
 .control=x->hus_target.coarse==UINT32_MAX?0:0x800,.coarse=x->hus_target.coarse,
 .fine_raw=624-x->hus_target.fine,.complete=true,.stable=true};return true;
}
static bool hs_set(void *ctx,uint32_t target)
{fixture_t *x=ctx;x->sets++;x->hs_target=target;return !x->fail_set;}
static bool hs_read(void *ctx,c3_sched_alarm_readback_t *r)
{
 fixture_t *x=ctx;
 *r=(c3_sched_alarm_readback_t){.sleep_coarse=x->hs_target,.control=x->hs_target==UINT32_MAX?0:0x400,
 .coarse=x->hs_target,.complete=true,.stable=true};return true;
}
static void timer_intents(void)
{
 fixture_t x;init(&x);c3_sched_key_t a;add(&x,1,64,&a);
 c3_sched_timer_service_t hus={&x,now,hus_set,hus_read};
 c3_sched_alarm_service_t hs={&x,now,hs_set,hs_read};
 c3_sched_dispatch_result_t r;c3_sched_dispatch_timers_t timers;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(r.hus==C3_ENGINE_WAIT&&r.rearm==C3_DISPATCH_HUS&&x.dispatch.rearm==C3_DISPATCH_HUS);
 assert(c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,NULL,2,&timers));
 assert(timers.blocked==C3_DISPATCH_HUS&&x.dispatch.rearm==C3_DISPATCH_HUS&&!x.sets);
 x.engine.hus_command.busy=true;
 assert(!c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,&hus,2,&timers));
 assert(x.dispatch.rearm==C3_DISPATCH_HUS);x.engine.hus_command.busy=false;
 x.post_on_set=true;
 assert(c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,&hus,2,&timers));
 assert(timers.confirmed==C3_DISPATCH_HUS&&x.dispatch.pending==C3_DISPATCH_HUS);
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(r.hus==C3_ENGINE_WAIT&&r.rearm==C3_DISPATCH_HUS);
 x.post_on_set=false;
 assert(c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,&hus,2,&timers));
 assert(!x.dispatch.pending&&!x.dispatch.rearm&&x.hus_target.coarse==62);
 /* Both independent timer services can confirm in one bounded apply pass. */
 uint32_t id;bool rearm;
 assert(c3_sched_alarm_set(&x.engine.alarms,100,64,0x40001234,0,0,&id,&rearm));
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HS|C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r)&&r.rearm==3);
 assert(c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,&hs,&hus,2,&timers));
 assert(timers.confirmed==3&&!timers.fault&&!x.dispatch.rearm&&x.hs_target==64);
 /* A possibly partial failed setter is terminal, with its intent retained. */
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));x.fail_set=true;
 assert(c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,&hus,2,&timers));
 assert(timers.fault&&x.dispatch.uncertain&&x.engine.fault&&(x.dispatch.rearm&C3_DISPATCH_HUS));
 unsigned sets=x.sets;
 assert(!c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,NULL,&hus,2,&timers)&&x.sets==sets);
}
static void kick_barrier(void)
{
 fixture_t x;init(&x);c3_sched_key_t key;add(&x,1,16,&key);
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 c3_sched_dispatch_result_t r,saved;
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 uint32_t serial=r.kick_serial;assert(serial&&x.dispatch.kick_pending&&x.calls==1);saved=r;
 assert(c3_sched_dispatch_start_pending_matches(&x.dispatch,&x.engine,x.ticket,serial));
 assert(!c3_sched_dispatch_start_pending_matches(&x.dispatch,&x.engine,x.ticket,serial+1));
 assert(c3_sched_entry_box_post(&x.mailbox,C3_DISPATCH_HS|C3_DISPATCH_SW));
 assert(c3_sched_entry_deliver(&x.mailbox,&x.dispatch,&x.engine,x.ticket));
 assert(!x.mailbox.pending&&x.dispatch.pending==(C3_DISPATCH_HS|C3_DISPATCH_SW));
 c3_sched_dispatch_t prior=x.dispatch;
 assert(!c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(!memcmp(&prior,&x.dispatch,sizeof prior)&&!memcmp(&r,&saved,sizeof r)&&x.calls==1);
 c3_sched_timer_service_t hus={&x,now,hus_set,hus_read};
 c3_sched_alarm_service_t hs={&x,now,hs_set,hs_read};
 c3_sched_dispatch_timers_t timers,timers_saved;memset(&timers,0x5a,sizeof timers);timers_saved=timers;
 assert(!c3_sched_dispatch_apply_timers(&x.dispatch,&x.engine,&hs,&hus,2,&timers));
 assert(!x.sets&&!memcmp(&timers,&timers_saved,sizeof timers));
 assert(!c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,serial+1));
 c3_sched_dispatch_ticket_t stale=x.ticket;stale.generation++;
 assert(!c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,stale,serial));
 x.engine.dispatch_busy=true;assert(!c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,serial));x.engine.dispatch_busy=false;
 assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,serial));
 assert(!c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,serial));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r)&&!x.dispatch.pending);
 add(&x,2,16,&key);assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(r.kick_serial==serial+1&&x.dispatch.kick_pending);
 assert(!c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,serial));
 assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,r.kick_serial));
 /* Completing the post-start check must preserve an outstanding radio lease. */
 init(&x);add(&x,1,16,&key);x.mode=4;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(!c3_sched_programmer_empty(&x.engine.programmer)&&x.dispatch.kick_pending);
 c3_sched_programmer_t held=x.engine.programmer;
 assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,r.kick_serial));
 assert(!memcmp(&held,&x.engine.programmer,sizeof held)&&!c3_sched_programmer_empty(&x.engine.programmer));
 /* Native post-start inspection is owed even when the node has no callback. */
 init(&x);uint8_t raw[36]={0};put(raw+4,16);put(raw+16,1000);raw[22]=5;
 assert(c3_sched_engine_admit(&x.engine,C3_SCHED_TEST,1,raw,sizeof raw,0,0,2,&key));
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(!x.calls&&r.hus==C3_ENGINE_STARTED&&r.kick_check_required&&x.dispatch.kick_pending);
 assert(c3_sched_dispatch_start_complete(&x.dispatch,&x.engine,x.ticket,r.kick_serial));
 /* Refuse exhaustion before invoking another start callback. */
 init(&x);add(&x,1,16,&key);x.dispatch.kick_serial=UINT32_MAX;
 assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,C3_DISPATCH_HUS));
 assert(c3_sched_dispatch_run(&x.dispatch,&x.engine,&x.io,2,3,&r));
 assert(r.fault&&!r.attempted&&!x.calls&&x.dispatch.pending==C3_DISPATCH_HUS&&x.engine.fault);
}
static void delivery(void)
{
 for(unsigned before=0;before<8;before++)for(unsigned pending=0;pending<8;pending++) {
  fixture_t x;init(&x);
  if(before)assert(c3_sched_entry_box_post(&x.mailbox,before));
  if(pending)assert(c3_sched_dispatch_post(&x.dispatch,&x.engine,x.ticket,pending));
  x.engine.dispatch_busy=true; /* Delivery is permitted; execution is not. */
  assert(c3_sched_entry_deliver(&x.mailbox,&x.dispatch,&x.engine,x.ticket));
  assert(!x.mailbox.pending&&x.dispatch.pending==(before|pending)&&!x.calls);
  assert(c3_sched_entry_deliver(&x.mailbox,&x.dispatch,&x.engine,x.ticket));
  assert(c3_sched_entry_box_post(&x.mailbox,C3_DISPATCH_SW));
  assert(x.mailbox.pending==C3_DISPATCH_SW&&x.dispatch.pending==(before|pending));
 }
 fixture_t x;init(&x);assert(c3_sched_entry_box_post(&x.mailbox,3));
 c3_sched_dispatch_ticket_t stale=x.ticket;stale.hs_epoch++;
 c3_sched_entry_box_t saved=x.mailbox;
 assert(!c3_sched_entry_deliver(&x.mailbox,&x.dispatch,&x.engine,stale)&&!memcmp(&saved,&x.mailbox,sizeof saved));
 assert(!c3_sched_entry_deliver(&x.mailbox,(void *)&x.mailbox,&x.engine,x.ticket));
 assert(!c3_sched_entry_deliver(&x.mailbox,&x.dispatch,(void *)&x.mailbox,x.ticket));
 assert(!memcmp(&saved,&x.mailbox,sizeof saved));
 x.engine.hs_owner.epoch++;
 assert(!c3_sched_entry_deliver(&x.mailbox,&x.dispatch,&x.engine,x.ticket));
 assert(x.mailbox.pending==3&&x.mailbox.fault&&!x.dispatch.pending);
 assert(!c3_sched_entry_box_take(&x.mailbox,x.ticket,&stale.generation));
}
static void irq(void)
{
 const uint32_t raw[]={0,0x400,0x800,0x1000,0x1c00,0xffffffff,0x80209};
 const uint8_t bits[]={0,1,2,4,7,7,0};
 for(unsigned i=0;i<sizeof raw/sizeof raw[0];i++) {
  uint8_t sources;uint32_t left;
  assert(c3_sched_dispatch_decode_irq(raw[i],&sources,&left));
  assert(sources==bits[i]&&((left&0x1c00)==0)&&((left|(raw[i]&0x1c00))==raw[i]));
 }
 uint32_t shared=0x55;
 assert(!c3_sched_dispatch_decode_irq(0,(uint8_t *)&shared,&shared)&&shared==0x55);
}
typedef struct {fixture_t x;c3_sched_runtime_t runtime;unsigned guard_calls,publishes,kicks;uint8_t sources;unsigned mode;} runtime_fixture_t;
static bool runtime_guard(void *context)
{runtime_fixture_t *f=context;f->guard_calls++;return f->mode!=1;}
static bool runtime_deliver(void *context,c3_sched_dispatch_t *d,const c3_sched_engine_t *e,c3_sched_dispatch_ticket_t t)
{runtime_fixture_t *f=context;uint8_t sources=f->sources;f->sources=0;return f->mode!=2&&(!sources||c3_sched_dispatch_post(d,e,t,sources));}
static bool runtime_publish(void *context)
{runtime_fixture_t *f=context;f->publishes++;return f->mode!=3;}
static c3_sched_kick_result_t runtime_kick(void *context,c3_sched_dispatch_t *d,c3_sched_engine_t *e,c3_sched_dispatch_ticket_t t,uint32_t serial)
{
 runtime_fixture_t *f=context;f->kicks++;
 if(f->mode==4)return C3_SCHED_KICK_SKIP_PENDING;
 if(f->mode==5)return C3_SCHED_KICK_UNCERTAIN;
 if(f->mode==6)return C3_SCHED_KICK_COMPLETED; /* missing acknowledgement must fault */
 return c3_sched_dispatch_start_complete(d,e,t,serial)?C3_SCHED_KICK_COMPLETED:C3_SCHED_KICK_UNCERTAIN;
}
static void runtime_init(runtime_fixture_t *f)
{
 memset(f,0,sizeof *f);init(&f->x);
 c3_sched_runtime_driver_t d={.context=f,.guard=runtime_guard,.deliver=runtime_deliver,.publish=runtime_publish,
  .kick=runtime_kick,.callbacks=f->x.io,.prog_delay=2};
 assert(c3_sched_runtime_init(&f->runtime,&f->x.engine,&d));
}
static void runtime_tests(void)
{
 {
  runtime_fixture_t f;runtime_init(&f);c3_sched_key_t key;add(&f.x,1,16,&key);f.sources=C3_DISPATCH_HUS;f.mode=4;
  assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_KICK_HELD);
  assert(f.x.calls==1&&f.kicks==1&&f.runtime.dispatch.kick_pending);
  assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_KICK_HELD&&f.x.calls==1&&f.kicks==2);
  f.mode=0;assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_IDLE);
  assert(!f.runtime.dispatch.kick_pending&&f.kicks==3&&!f.runtime.uncertain);
 }
 for(unsigned mode=1;mode<=6;mode++)if(mode!=4) {
  runtime_fixture_t f;runtime_init(&f);c3_sched_key_t key;add(&f.x,1,16,&key);f.sources=C3_DISPATCH_HUS;f.mode=mode;
  assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_UNCONFIRMED);
  assert(f.runtime.uncertain&&f.x.engine.fault&&!f.runtime.busy);
  assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_REFUSED);
 }
 {
  runtime_fixture_t f;runtime_init(&f);
  c3_sched_timer_quiescence_t q={.epoch=f.runtime.ticket.hs_epoch,.complete=true,.serialized=true,.producer_frozen=true,
   .timer_disabled=true,.sleep_mirror_disabled=true,.irq_quiescent=true,.callbacks_quiescent=true,.programmer_empty=true,.calendar_empty=true};
  c3_sched_timer_quiescence_t wrong=q;wrong.timer_disabled=false;
  assert(!c3_sched_runtime_pause(&f.runtime,&wrong,&q));
  assert(c3_sched_runtime_pause(&f.runtime,&q,&q));
  assert(c3_sched_runtime_run(&f.runtime,3)==C3_RUNTIME_REFUSED);
  assert(c3_sched_runtime_resume(&f.runtime));
  assert(c3_sched_runtime_pause(&f.runtime,&q,&q));f.x.engine.hs_owner.epoch++;
  assert(!c3_sched_runtime_resume(&f.runtime)&&f.runtime.uncertain&&f.x.engine.fault);
 }
}
int main(void)
{runtime_tests();order_budget();retained();busy_fault();timer_intents();kick_barrier();delivery();irq();puts("scheduler dispatch: PASS (ordered bounded pass, repost retention, busy/fault/epoch guards, preserved non-scheduler IRQ bits)");}
