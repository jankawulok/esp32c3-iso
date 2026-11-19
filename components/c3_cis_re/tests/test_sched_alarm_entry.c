#include "c3_sched_alarm_entry_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_engine_t engine;c3_sched_alarm_entry_t entry;
 c3_sched_alarm_service_t hs;c3_sched_alarm_entry_driver_t driver;
 uint32_t now_c,now_f,target;unsigned pubs,sets,reads,guards,fail_pub,fail_guard;
 bool fail_set,fail_read,fail_now,reenter,mutate,epoch;
 char trace[64];unsigned trace_n;
} fixture_t;
static fixture_t f;
static void trace(fixture_t *x,char c){assert(x->trace_n+1<sizeof x->trace);x->trace[x->trace_n++]=c;}
static bool guard(void *p){fixture_t *x=p;return ++x->guards!=x->fail_guard;}
static bool publish(void *p)
{
 fixture_t *x=p;trace(x,'P');x->pubs++;
 if(x->mutate&&x->pubs==2)x->engine.alarms.revision++;
 if(x->epoch&&x->pubs==2)x->engine.hs_owner.epoch++;
 if(x->reenter&&x->pubs==2){c3_sched_alarm_entry_receipt_t r={.id=55};assert(c3_sched_alarm_entry_run(&x->entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_FAULT&&r.id==55);}
 return x->pubs!=x->fail_pub;
}
static bool now(void *p,uint32_t *c,uint32_t *fine)
{fixture_t *x=p;*c=x->now_c;*fine=x->now_f;return !x->fail_now;}
static bool set(void *p,uint32_t c)
{fixture_t *x=p;x->sets++;trace(x,'T');x->target=c;return !x->fail_set;}
static bool readback(void *p,c3_sched_alarm_readback_t *r)
{
 fixture_t *x=p;x->reads++;if(x->fail_read)return false;
 *r=(c3_sched_alarm_readback_t){.complete=true,.stable=true,.control=x->target==UINT32_MAX?0:0x400,
 .coarse=x->target,.sleep_coarse=x->target};return true;
}
static void activate(c3_sched_timer_owner_t *o)
{
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,.timer_disabled=true,
 .sleep_mirror_disabled=true,.irq_quiescent=true,.callbacks_quiescent=true,.programmer_empty=true,.calendar_empty=true};
 c3_sched_timer_ticket_t t;assert(c3_sched_timer_transfer_begin(o,C3_TIMER_COMPONENT,&q,&t));
 assert(c3_sched_timer_transfer_complete(o,t,&q,true));
}
static void init(void)
{
 memset(&f,0,sizeof f);assert(c3_sched_engine_init(&f.engine,1,5,10000));activate(&f.engine.hs_owner);activate(&f.engine.hus_owner);
 f.hs=(c3_sched_alarm_service_t){&f,now,set,readback};f.driver=(c3_sched_alarm_entry_driver_t){&f,guard,publish};
 assert(c3_sched_alarm_entry_init(&f.entry,&f.engine,&f.hs,&f.driver));
}
static void put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static void raw(uint8_t p[12],uint32_t coarse){memset(p,0,12);put(p+4,coarse);put(p+8,0x40001000);}
static c3_sched_alarm_entry_receipt_t add(uintptr_t cookie,uint32_t coarse)
{
 uint8_t p[12];raw(p,coarse);c3_sched_alarm_entry_receipt_t r;
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,cookie,p,12,&r)==C3_ALARM_ENTRY_DONE);return r;
}
int main(void)
{
 c3_sched_alarm_entry_receipt_t r,saved;uint8_t p[12];
 init();r=add(0x1000,10);assert(r.id==1&&r.rearmed&&r.confirmed_coarse==10&&f.sets==1&&!strcmp(f.trace,"PPTP"));
 unsigned sets=f.sets;r=add(0x2000,20);assert(!r.rearmed&&f.sets==sets&&f.engine.alarms.count==2);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0x2000,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==0&&!r.rearmed&&f.sets==sets);
 add(0x2000,20);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0x1000,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==0&&r.rearmed&&f.target==20);
 sets=f.sets;assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0x2000,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==0&&!r.rearmed&&f.sets==sets&&f.target==20);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.rearmed&&r.confirmed_coarse==UINT32_MAX&&f.target==UINT32_MAX);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==0&&!r.rearmed);
 add(0x1000,10);sets=f.sets;
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==2&&!r.rearmed&&f.sets==sets);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0x9000,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==2&&!r.rearmed);
 init();add(0x1000,10);r=add(0x2000,10);assert(f.engine.alarms.pending[0].id==r.id&&r.rearmed);
 init();f.now_c=100;f.now_f=123;r=add(0x1000,0);assert(f.target==101);
 f.now_f=224;
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&f.target==102&&f.engine.alarms.pending[0].coarse==102);
 init();r=add(0x1000,1);f.now_c=1;c3_sched_alarm_node_t callback;
 assert(c3_sched_alarm_take(&f.engine.alarms,1,&callback));f.engine.dispatch_busy=true;
 r=add(0x1000,20);assert(r.id!=callback.id&&f.engine.alarms.callback_live&&f.engine.alarms.callback.id==callback.id&&f.target==20);
 assert(f.engine.alarms.callback.coarse==callback.coarse&&f.engine.alarms.callback.cookie==callback.cookie);
 sets=f.sets;assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,0x1000,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&r.raw_status==0&&!r.rearmed&&f.sets==sets&&f.engine.alarms.callback_live);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_DONE&&f.target==UINT32_MAX&&f.engine.alarms.callback_live);
 assert(c3_sched_alarm_complete(&f.engine.alarms,callback.id?1:0,callback.id));f.engine.dispatch_busy=false;assert(c3_sched_engine_valid(&f.engine));
 for(unsigned failed=1;failed<=3;failed++) {
  init();f.fail_pub=failed;raw(p,10);memset(&r,0xa5,sizeof r);saved=r;
  assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT&&!memcmp(&r,&saved,sizeof r));
  assert(f.entry.uncertain&&f.engine.fault&&f.engine.hs_owner.uncertain&&f.engine.hus_owner.uncertain);
  assert(f.engine.alarms.count==(failed==1?0:1)&&f.sets==(failed==3?1:0));
  assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_REFUSED);
 }
 for(unsigned mode=0;mode<3;mode++) {
  init();f.fail_set=mode==0;f.fail_read=mode==1;f.fail_now=mode==2;raw(p,10);r=(c3_sched_alarm_entry_receipt_t){.id=55};
  assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT&&r.id==55&&f.entry.uncertain);
  if(mode<2)assert(f.engine.hs_command.uncertain&&f.engine.alarms.count==1);
 }
 for(unsigned failed=1;failed<=4;failed++) {
  init();f.fail_guard=failed;raw(p,10);r=(c3_sched_alarm_entry_receipt_t){.id=55};
  assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT&&r.id==55);
 }
 init();f.epoch=true;raw(p,10);assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT&&!f.sets);
 init();f.reenter=true;raw(p,10);assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT);
 init();f.mutate=true;raw(p,10);assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_FAULT&&!f.sets);
 init();raw(p,10);r=(c3_sched_alarm_entry_receipt_t){.id=55};
 for(unsigned n=0;n<12;n++)assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,n,&r)==C3_ALARM_ENTRY_REFUSED&&r.id==55&&!f.guards);
 put(p+8,0);assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_REFUSED&&!f.guards);
 raw(p,10);add(0x1000,10);unsigned pubs=f.pubs;
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_SET,0x1000,p,12,&r)==C3_ALARM_ENTRY_REFUSED&&f.pubs==pubs);
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,(void *)&f.entry)==C3_ALARM_ENTRY_REFUSED);
 init();f.entry.completed=UINT32_MAX;unsigned before=f.guards;
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_PROGRAM,0,NULL,0,&r)==C3_ALARM_ENTRY_REFUSED&&f.guards==before);
 init();
#if UINTPTR_MAX>UINT32_MAX
 assert(c3_sched_alarm_entry_run(&f.entry,C3_ALARM_ENTRY_CLEAR,(uintptr_t)UINT32_MAX+1,NULL,0,&r)==C3_ALARM_ENTRY_REFUSED&&!f.guards);
#endif
 c3_sched_alarm_entry_native_t native={0},old=native;c3_sched_alarm_entry_targets_t targets,oldtargets;memset(&targets,0xa5,sizeof targets);oldtargets=targets;
 assert(!c3_sched_alarm_entry_native_targets(&targets)&&!memcmp(&targets,&oldtargets,sizeof targets));
 assert(!c3_sched_alarm_entry_native_bind(&native,&targets)&&!memcmp(&targets,&oldtargets,sizeof targets)&&!memcmp(&native,&old,sizeof old));
 puts("alarm entries: PASS (SET/CLEAR/PROG, native null clear, callback successor, confirmed HS, retained failures)");return 0;
}
