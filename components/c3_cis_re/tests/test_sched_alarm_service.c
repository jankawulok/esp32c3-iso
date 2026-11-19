#include "c3_sched_alarm_service.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_alarm_t alarms,work;c3_sched_timer_owner_t owner;c3_sched_timer_command_t command;
 c3_sched_alarm_service_t io;unsigned mode,sets,reads,clocks;uint32_t target;
} fixture_t;
static bool now(void *context,uint32_t *c,uint32_t *f)
{fixture_t *x=context;x->clocks++;if(x->mode==8)return true;*c=x->mode==4&&x->clocks>1?50:0;*f=0;return true;}
static bool set(void *context,uint32_t target)
{
 fixture_t *x=context;x->sets++;x->target=target;
 if(x->mode==5)x->alarms.revision++;
 if(x->mode==6)x->work.revision++;
 if(x->mode==7) {uint32_t ignored;assert(c3_sched_alarm_service_apply(&x->alarms,&x->owner,1,&x->command,&x->io,&ignored,&x->work)==C3_TIMER_COMMAND_REFUSED);}
 return x->mode!=1;
}
static bool readback(void *context,c3_sched_alarm_readback_t *r)
{
 fixture_t *x=context;x->reads++;if(x->mode==2)return false;
 *r=(c3_sched_alarm_readback_t){.complete=true,.stable=true,.sleep_coarse=x->target,.control=x->target==UINT32_MAX?0:0x400,.coarse=x->target};
 if(x->mode==3)r->sleep_coarse^=1;return true;
}
int main(void)
{
 for(unsigned pending=0;pending<2;pending++)for(unsigned mode=0;mode<9;mode++) {
  fixture_t x={0};x.mode=mode;assert(c3_sched_alarm_init(&x.alarms,1));
  assert(c3_sched_timer_owner_init(&x.owner,1,C3_TIMER_COMPONENT));
  if(pending) {uint32_t id;bool rearm;assert(c3_sched_alarm_set(&x.alarms,1,30,1,0,0,&id,&rearm));}
  x.io=(c3_sched_alarm_service_t){&x,now,set,readback};uint32_t out=123;
  bool success=mode==0||mode==7||(mode==4&&!pending);
  c3_sched_timer_command_result_t rc=c3_sched_alarm_service_apply(&x.alarms,&x.owner,1,&x.command,&x.io,&out,&x.work);
  assert(rc==(mode==8?C3_TIMER_COMMAND_REFUSED:success?C3_TIMER_COMMAND_CONFIRMED:C3_TIMER_COMMAND_UNKNOWN));
  assert(x.sets==(mode==8?0u:1u)&&!x.command.busy);
  if(success)assert(out==x.target&&!x.owner.uncertain);
  else {assert(out==123);if(mode!=8)assert(x.owner.uncertain&&x.command.uncertain);}
 }
 c3_sched_alarm_readback_t a={.complete=true,.stable=true,.sleep_coarse=12,.control=0x400,.coarse=12},b=a,out;
 assert(c3_sched_alarm_readback_matches(&a,12));a.control=0x800;assert(!c3_sched_alarm_readback_matches(&a,12));a=b;
 assert(c3_sched_alarm_readback_pair(&a,&b,&out));b.coarse++;assert(!c3_sched_alarm_readback_pair(&a,&b,&out));
 c3_sched_timer_owner_t owner;assert(c3_sched_timer_owner_init(&owner,1,C3_TIMER_NATIVE));
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,.irq_quiescent=true,.callbacks_quiescent=true,.programmer_empty=true,.calendar_empty=true};
 c3_sched_timer_ticket_t ticket;a=(c3_sched_alarm_readback_t){.complete=true,.stable=true,.control=0x800,.sleep_coarse=UINT32_MAX};
 assert(c3_sched_alarm_transfer_begin_readback(&owner,C3_TIMER_COMPONENT,&q,&a,&ticket));
 a.control|=0x400;assert(!c3_sched_alarm_transfer_complete_readback(&owner,ticket,&q,&a,true));a.control&=~0x400u;
 assert(c3_sched_alarm_transfer_complete_readback(&owner,ticket,&q,&a,true));
 puts("HS alarm service: PASS (distinct timer mask/mirror, staged commit, partial writes, reentry and handover gates)");
}
