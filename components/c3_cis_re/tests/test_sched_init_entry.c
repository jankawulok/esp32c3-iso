#include "c3_sched_init_entry.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_sched_engine_t engine,saved;
static void fresh(void)
{
 assert(c3_sched_engine_init(&engine,7,5,10000));
 assert(c3_sched_timer_owner_init(&engine.hs_owner,3,C3_TIMER_COMPONENT));
 assert(c3_sched_timer_owner_init(&engine.hus_owner,4,C3_TIMER_COMPONENT));
 engine.bridge.events.last_id=123;engine.bridge.calendar.last_id=122;
 engine.plans.last_id=121;engine.alarms.last_id=120;
 assert(c3_sched_engine_valid(&engine));
}
static void refused(c3_sched_init_operation_t op,uintptr_t reason,const c3_sched_init_parameter_t *p)
{
 saved=engine;c3_sched_init_receipt_t out,old;memset(&out,0x5a,sizeof out);old=out;
 assert(!c3_sched_init_entry_apply(&engine,op,reason,p,&out));
 assert(!memcmp(&engine,&saved,sizeof engine)&&!memcmp(&out,&old,sizeof out));
}
int main(void)
{
 assert(c3_sched_engine_init(&engine,7,5,10000));
 assert(c3_sched_init_entry_idle(&engine)&&!c3_sched_init_entry_empty(&engine));
 refused(C3_INIT_ENTRY_ARB,1,NULL); /* idle bootstrap storage grants no INIT permission */
 c3_sched_init_parameter_t parameter={.status=0,.value=12345,.length=2,.verified=true};
 for(unsigned op=1;op<=4;op++)for(unsigned reason=0;reason<512;reason++) {
  fresh();engine.slices.opaque1[0]=0x55;engine.slices.opaque94=0x1234;engine.slices.rows[0].opaque16=0x789a;
  engine.plans.time_msb=true;saved=engine;
  c3_sched_init_receipt_t r;assert(c3_sched_init_entry_apply(&engine,(c3_sched_init_operation_t)op,reason,&parameter,&r));
  bool changed=((reason-1u)&255u)<=1;
  assert(r.changed==changed&&r.reason==(uint8_t)reason&&r.generation==7);
  assert(engine.bridge.events.last_id==123&&engine.bridge.calendar.last_id==122&&engine.plans.last_id==121&&engine.alarms.last_id==120);
  assert(engine.hs_owner.epoch==3&&engine.hus_owner.epoch==4&&c3_sched_engine_valid(&engine));
  if(!changed){assert(!memcmp(&engine,&saved,sizeof engine));continue;}
  assert(r.after_revision==r.before_revision+1);
  if(op==C3_INIT_ENTRY_ARB)assert(r.offset==0x6ac&&engine.bridge.calendar.revision==saved.bridge.calendar.revision+1);
  if(op==C3_INIT_ENTRY_PLAN)assert(r.offset==0x6e0&&!engine.plans.time_msb);
  if(op==C3_INIT_ENTRY_ALARM)assert(r.offset==0x704&&engine.alarms.revision==saved.alarms.revision+1);
  if(op==C3_INIT_ENTRY_SLICE)assert(r.offset==0x728&&r.max_hus==12345&&engine.slices.max_hus==12345&&engine.slices.foreground_raw==UINT32_MAX&&
    !engine.slices.opaque1[0]&&!engine.slices.opaque94&&!engine.slices.rows[0].opaque16);
 }
 for(unsigned status=0;status<4;status++)for(unsigned length=0;length<4;length++) {
  fresh();parameter=(c3_sched_init_parameter_t){.status=status,.value=0,.length=(uint8_t)length,.verified=true};
  c3_sched_init_receipt_t r;assert(c3_sched_init_entry_apply(&engine,C3_INIT_ENTRY_SLICE,2,&parameter,&r));
  assert(r.max_hus==(status?22500:0)&&engine.slices.max_hus==r.max_hus);
 }
 fresh();parameter.verified=false;refused(C3_INIT_ENTRY_SLICE,1,&parameter);refused(C3_INIT_ENTRY_SLICE,1,NULL);parameter.verified=true;
 fresh();engine.plans.revision=UINT32_MAX;refused(C3_INIT_ENTRY_PLAN,1,NULL);
 fresh();engine.bridge.calendar.revision=UINT32_MAX;refused(C3_INIT_ENTRY_ARB,1,NULL);
 fresh();engine.alarms.revision=UINT32_MAX;refused(C3_INIT_ENTRY_ALARM,1,NULL);
 fresh();engine.slices.revision=UINT32_MAX;refused(C3_INIT_ENTRY_SLICE,1,&parameter);
 fresh();engine.dispatch_busy=true;refused(C3_INIT_ENTRY_ARB,1,NULL);
 c3_sched_init_receipt_t r;assert(c3_sched_init_entry_apply(&engine,C3_INIT_ENTRY_ARB,0,NULL,&r)&&!r.changed&&engine.dispatch_busy);
 fresh();engine.slices.background_mask=1;refused(C3_INIT_ENTRY_SLICE,1,&parameter);
 fresh();engine.slices.foreground_raw=3;refused(C3_INIT_ENTRY_SLICE,1,&parameter);
 fresh();engine.slices.periodic_mask=1;refused(C3_INIT_ENTRY_SLICE,1,&parameter);
 fresh();engine.hs_command.uncertain=true;refused(C3_INIT_ENTRY_ALARM,1,NULL);
 fresh();engine.hus_owner.uncertain=true;refused(C3_INIT_ENTRY_ARB,1,NULL);
 fresh();uint8_t prefix[36]={0};prefix[4]=16;prefix[16]=0xe8;prefix[17]=3;c3_sched_key_t live;
 assert(c3_sched_engine_admit(&engine,C3_SCHED_ACL,0x1000,prefix,36,0,0,2,&live)&&c3_sched_engine_valid(&engine));
 for(unsigned op=1;op<=4;op++)refused((c3_sched_init_operation_t)op,1,&parameter);
 saved=engine;assert(c3_sched_init_entry_apply(&engine,C3_INIT_ENTRY_ARB,0,NULL,&r)&&!memcmp(&engine,&saved,sizeof engine));
 fresh();c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};c3_sched_key_t key;
 assert(c3_sched_bridge_admit(&engine.bridge,C3_SCHED_ACL,1,&q,0,0,0,0,2,&key,&engine.workspace));
 /* Incomplete engine record identity is itself invalid and must not be erased. */
 refused(C3_INIT_ENTRY_ARB,1,NULL);
 fresh();assert(!c3_sched_init_entry_apply(&engine,C3_INIT_ENTRY_ARB,1,NULL,(void *)&engine));
 refused((c3_sched_init_operation_t)0,1,NULL);
#if UINTPTR_MAX>UINT32_MAX
 refused(C3_INIT_ENTRY_ARB,(uintptr_t)UINT32_MAX+1,NULL);
#endif
 const uint8_t rom_zero[4]={0};
 assert(c3_sched_insert_hook_profile(0x40001ce0,0x40001ce0,rom_zero)==C3_SCHED_INSERT_HOOK_PINNED_ROM_ZERO);
 assert(c3_sched_insert_hook_profile(0x40001ce0,0x40001ce2,rom_zero)==C3_SCHED_INSERT_HOOK_UNKNOWN);
 assert(!c3_sched_init_default_hook(0x40001ce0,0x40001ce0,rom_zero));
 assert(c3_sched_insert_hook_profile(0x40001ce2,0x40001ce2,rom_zero)==C3_SCHED_INSERT_HOOK_UNKNOWN);
 uint8_t body[4]={1,0x45,0x82,0x80};
 assert(c3_sched_insert_hook_profile(0x40380020,0x40380020,body)==C3_SCHED_INSERT_HOOK_CANONICAL);
 assert(c3_sched_init_default_hook(0x40380020,0x40380020,body));
 assert(!c3_sched_init_default_hook(0x40380022,0x40380020,body));
 for(unsigned i=0;i<4;i++){body[i]^=1;assert(!c3_sched_init_default_hook(0x40380020,0x40380020,body));body[i]^=1;}
 c3_sched_init_entry_native_t native={0},old=native;c3_sched_init_entry_targets_t targets,prior;memset(&targets,0x5a,sizeof targets);prior=targets;
 assert(!c3_sched_init_entry_native_targets(&targets)&&!memcmp(&targets,&prior,sizeof targets));
 assert(!c3_sched_init_entry_native_bind(&native,&targets)&&!memcmp(&targets,&prior,sizeof targets)&&!memcmp(&native,&old,sizeof native));
 puts("scheduler init entries: PASS (four low-byte reasons, preserved IDs/epochs, zero/fallback slice limit, live refusal, canonical hook, native OFF)");
}
