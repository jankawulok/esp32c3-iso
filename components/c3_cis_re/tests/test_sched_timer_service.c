#include "c3_sched_timer_service.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_bridge_t b,w;c3_sched_timer_owner_t owner;c3_sched_timer_command_t cmd;
 c3_sched_timer_service_t io;unsigned mode,sets,reads,clocks;uint32_t now_c; c3_iso_timer_target_t target;
} fixture_t;
static bool now(void *ctx,uint32_t *c,uint32_t *f)
{fixture_t *x=ctx;x->clocks++;if(x->mode==8)return true;*c=(x->mode==4&&x->clocks>1)?30:x->now_c;*f=0;return x->mode!=5;}
static bool set(void *ctx,c3_iso_timer_target_t t)
{
 fixture_t *x=ctx;x->sets++;x->target=t;
 if(x->mode==6) {c3_iso_timer_target_t out;assert(c3_sched_timer_service_apply(&x->b,&x->owner,1,2,&x->cmd,&x->io,&out)==C3_TIMER_COMMAND_REFUSED);}
 if(x->mode==7)x->b.calendar.revision++;
 return x->mode!=1;
}
static bool readback(void *ctx,c3_sched_timer_readback_t *r)
{
 fixture_t *x=ctx;x->reads++;if(x->mode==2)return false;
 *r=(c3_sched_timer_readback_t){.complete=true,.stable=true,.sleep_coarse=x->target.coarse,
 .control=x->target.coarse==UINT32_MAX?0:0x800,.coarse=x->target.coarse,.fine_raw=624-x->target.fine};
 if(x->mode==3)r->sleep_coarse^=1;
 return true;
}
static void init(fixture_t *x,bool pending)
{
 memset(x,0,sizeof *x);assert(c3_sched_bridge_init(&x->b,1));
 assert(c3_sched_timer_owner_init(&x->owner,1,C3_TIMER_COMPONENT));
 x->io=(c3_sched_timer_service_t){x,now,set,readback};
 if(pending) {c3_sched_key_t k;c3_iso_sched_request_t q={.start_hus=20000,.duration_hus=1000};
 assert(c3_sched_bridge_admit(&x->b,C3_SCHED_ACL,1,&q,0,0,0,0,2,&k,&x->w));}
}
int main(void)
{
 for(unsigned pending=0;pending<2;pending++)for(unsigned mode=0;mode<9;mode++) {
  fixture_t x;init(&x,pending);x.mode=mode;c3_iso_timer_target_t out={12,34},saved=out;
  c3_sched_timer_command_result_t rc=c3_sched_timer_service_apply(&x.b,&x.owner,1,2,&x.cmd,&x.io,&out);
  bool success=mode==0||mode==6||(mode==4&&!pending);
  assert(rc==((mode==5||mode==8)?C3_TIMER_COMMAND_REFUSED:success?C3_TIMER_COMMAND_CONFIRMED:C3_TIMER_COMMAND_UNKNOWN));
  assert(!x.cmd.busy&&x.sets==((mode==5||mode==8)?0u:1u));
  if(success) {assert(!x.owner.uncertain&&!x.cmd.uncertain);assert(out.coarse==x.target.coarse);}
  else {assert(!memcmp(&out,&saved,sizeof out));
   if(mode!=5&&mode!=8) {assert(x.owner.uncertain&&x.cmd.uncertain);unsigned n=x.sets;
    assert(c3_sched_timer_service_apply(&x.b,&x.owner,1,2,&x.cmd,&x.io,&out)==C3_TIMER_COMMAND_REFUSED);assert(n==x.sets);}}
 }
 fixture_t x;init(&x,true);c3_iso_timer_target_t out;
 assert(c3_sched_timer_service_apply(&x.b,&x.owner,2,2,&x.cmd,&x.io,&out)==C3_TIMER_COMMAND_REFUSED&&x.sets==0);
 x.owner.transferring=true;
 assert(c3_sched_timer_service_apply(&x.b,&x.owner,1,2,&x.cmd,&x.io,&out)==C3_TIMER_COMMAND_REFUSED&&x.sets==0);
 {
  fixture_t active;init(&active,true);c3_sched_key_t head,next;
  c3_iso_sched_request_t q={.start_hus=40000,.duration_hus=1000};
  assert(c3_sched_bridge_admit(&active.b,C3_SCHED_SCAN,2,&q,0,0,0,0,2,&next,&active.w));
  c3_sched_key_t deferred;q.start_hus=30000;
  assert(c3_sched_bridge_admit(&active.b,C3_SCHED_SCAN,3,&q,0,0,0,0,2,&deferred,&active.w));
  assert(c3_sched_bridge_cancel(&active.b,deferred,&active.w));
  active.now_c=30;
  assert(c3_sched_bridge_prepare_next(&active.b,30,0,2,&head,&active.w));
  c3_iso_timer_target_t target;
  c3_sched_event_t held;assert(c3_sched_bridge_lookup(&active.b,head,&held));
  assert(c3_sched_timer_service_apply(&active.b,&active.owner,1,2,&active.cmd,&active.io,&target)==C3_TIMER_COMMAND_CONFIRMED);
  c3_sched_event_t after;assert(c3_sched_bridge_lookup(&active.b,head,&after));
  assert(active.sets==1&&active.b.calendar.start_callback_pending&&held.owners==after.owners);
  assert(c3_sched_bridge_receipt(&active.b,head,C3_SCHED_START_CONFIRMED,&active.w));
  assert(c3_sched_timer_service_apply(&active.b,&active.owner,1,2,&active.cmd,&active.io,&target)==C3_TIMER_COMMAND_CONFIRMED);
  assert(target.coarse==62&&target.fine==0&&active.b.calendar.cancel_count==1);
  assert(active.b.calendar.active.id==head.id&&active.b.calendar.programmer_owned&&active.b.calendar.arbiter_owned);
 }
 {
  fixture_t during;init(&during,true);c3_sched_key_t pending,callback;
  c3_iso_sched_request_t q={.start_hus=40000,.duration_hus=1000};
  assert(c3_sched_bridge_admit(&during.b,C3_SCHED_SCAN,2,&q,0,0,0,0,2,&pending,&during.w));
  c3_sched_key_t old={during.b.events.generation,1};
  assert(c3_sched_bridge_cancel(&during.b,old,&during.w));
  assert(c3_sched_bridge_cancel_dispatch(&during.b,C3_SCHED_CANCEL_BEGIN,(c3_sched_key_t){0},NULL,&during.w));
  assert(c3_sched_bridge_cancel_dispatch(&during.b,C3_SCHED_CANCEL_TAKE,(c3_sched_key_t){0},&callback,&during.w));
  c3_sched_event_t held,after;assert(c3_sched_bridge_lookup(&during.b,callback,&held));
  assert(c3_sched_timer_service_apply(&during.b,&during.owner,1,2,&during.cmd,&during.io,&out)==C3_TIMER_COMMAND_CONFIRMED);
  assert(c3_sched_bridge_lookup(&during.b,callback,&after)&&held.owners==after.owners);
  assert(during.b.calendar.callback_pending&&during.b.calendar.dispatch_open&&out.coarse==62);
  assert(c3_sched_bridge_cancel_dispatch(&during.b,C3_SCHED_CANCEL_COMPLETE,callback,NULL,&during.w));
  assert(c3_sched_bridge_cancel_dispatch(&during.b,C3_SCHED_CANCEL_END,(c3_sched_key_t){0},NULL,&during.w));
 }
 puts("timer service: PASS (enable/disable, partial/failed write, readback, stale time/revision, reentry, sticky fault)");
}
