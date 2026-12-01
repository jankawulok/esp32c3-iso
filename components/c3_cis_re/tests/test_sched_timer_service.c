#include "c3_sched_timer_service.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_bridge_t b,w;c3_sched_timer_owner_t owner;c3_sched_timer_command_t cmd;
 c3_sched_timer_service_t io;unsigned mode,sets,reads,clocks;uint32_t now_c,now_f,now2_c,now2_f;
 bool use_now2;c3_iso_timer_target_t target;
} fixture_t;
static bool now(void *ctx,uint32_t *c,uint32_t *f)
{
 fixture_t *x=ctx;x->clocks++;if(x->mode==8)return true;
 if(x->use_now2&&x->clocks>1){*c=x->now2_c;*f=x->now2_f;}
 else if(x->mode==4&&x->clocks>1){*c=30;*f=0;}
 else{*c=x->now_c;*f=x->now_f;}
 return x->mode!=5;
}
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
 {
  /* DUE head clamps target to now1 + 400 hus (matching ROM r_sch_arb_prog_timer). */
  fixture_t due;init(&due,true);
  due.now_c=30;due.now_f=0;due.use_now2=true;due.now2_c=30;due.now2_f=10;
  assert(c3_sched_timer_service_apply(&due.b,&due.owner,1,2,&due.cmd,&due.io,&out)==C3_TIMER_COMMAND_CONFIRMED);
  assert(out.coarse==30&&out.fine==400&&!due.owner.uncertain&&!due.cmd.uncertain);

  /* LATE head also clamps target to now1 + 400 hus across half-slot wrap. */
  fixture_t late;init(&late,true);
  late.now_c=32;late.now_f=500;late.use_now2=true;late.now2_c=33;late.now2_f=50;
  assert(c3_sched_timer_service_apply(&late.b,&late.owner,1,2,&late.cmd,&late.io,&out)==C3_TIMER_COMMAND_CONFIRMED);
  assert(out.coarse==33&&out.fine==275&&!late.owner.uncertain&&!late.cmd.uncertain);

  /* If clock advances past the clamped target before post-write verification, fault. */
  fixture_t stalled;init(&stalled,true);
  stalled.now_c=32;stalled.now_f=500;stalled.use_now2=true;stalled.now2_c=33;stalled.now2_f=275;
  c3_iso_timer_target_t saved_out={77,88};out=saved_out;
  assert(c3_sched_timer_service_apply(&stalled.b,&stalled.owner,1,2,&stalled.cmd,&stalled.io,&out)==C3_TIMER_COMMAND_UNKNOWN);
  assert(!memcmp(&out,&saved_out,sizeof out)&&stalled.owner.uncertain&&stalled.cmd.uncertain);

  /* WAIT head crossing early_c into DUE during set+read still confirms when target > now2. */
  fixture_t cross;init(&cross,true);
  cross.now_c=28;cross.now_f=600;cross.use_now2=true;cross.now2_c=29;cross.now2_f=10;
  assert(c3_sched_timer_service_apply(&cross.b,&cross.owner,1,2,&cross.cmd,&cross.io,&out)==C3_TIMER_COMMAND_CONFIRMED);
  assert(out.coarse==30&&out.fine==0&&!cross.owner.uncertain&&!cross.cmd.uncertain);

  /* Uncertain calendar refuses before HW access. */
  fixture_t unc;init(&unc,true);unc.b.calendar.uncertain=true;
  assert(c3_sched_timer_service_apply(&unc.b,&unc.owner,1,2,&unc.cmd,&unc.io,&out)==C3_TIMER_COMMAND_REFUSED&&unc.sets==0);
 }
 puts("timer service: PASS (enable/disable, partial/failed write, readback, stale time/revision, reentry, sticky fault, DUE/LATE clamp)");
}
