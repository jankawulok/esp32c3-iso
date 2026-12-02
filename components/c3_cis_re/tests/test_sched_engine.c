#include "c3_sched_engine.h"
#include "c3_sched_remove_native.h"
#include "c3_sched_insert_native.h"
#include "c3_sched_callback_owner.h"
#include "c3_sched_frame_native.h"
#include "c3_sched_finish_native.h"
#include "c3_sched_publication_native.h"
#include "c3_sched_engine_native.h"
#include "c3_sched_runtime_native.h"
#include "c3_sched_program_guard.h"
#include "c3_sched_aux_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_engine_t e;c3_sched_engine_driver_t driver;c3_sched_remove_service_t *remove_service;bool (*nested_insert)(void *);void *nested_context;
 uint32_t c,f;bool stale_geometry;unsigned mode,calls;c3_sched_family_t family;
 uint8_t raw[36];c3_sched_program_snapshot_t hardware,before,after;c3_sched_key_t successor;c3_sched_program_lease_t published;
} fixture_t;
static void put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static bool now(void *ctx,uint32_t *c,uint32_t *f){fixture_t *x=ctx;*c=x->c;*f=x->f;return x->mode!=9;}
static bool invoke(void *ctx,c3_sched_engine_callback_t kind,c3_sched_key_t key,
 uint32_t target,uintptr_t argument,c3_sched_engine_callback_receipt_t *r)
{
 fixture_t *x=ctx;x->calls++;assert(target&&argument);
 if(!(argument&3u)) {
  uint8_t prefix[36];memcpy(prefix,x->raw,sizeof prefix);
  c3_sched_callback_request_t request={.domain=kind==C3_ENGINE_START?C3_NATIVE_CALLBACK_START:
   kind==C3_ENGINE_CANCEL?C3_NATIVE_CALLBACK_CANCEL:C3_NATIVE_CALLBACK_ALARM,
   .key=key,.target_raw=target,.argument_raw=argument};
  if(kind==C3_ENGINE_ALARM)put(prefix+8,target);
  if(x->stale_geometry) {
   /* A real model retry changed geometry; old native bytes must refuse. */
   assert(kind==C3_ENGINE_START);
   assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));
   const c3_sched_engine_record_t *record=NULL;
   for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)
    if(x->e.records[i].used&&x->e.records[i].admission.key.id==key.id&&
       x->e.records[i].admission.key.generation==key.generation)record=&x->e.records[i];
   assert(record);
   put(prefix+4,(uint32_t)(record->current.start_hus/625u));
   put(prefix+8,(uint32_t)(record->current.start_hus%625u));
   put(prefix+16,record->current.duration_hus);prefix[22]=record->current.priority;
   /* Corrected copied evidence now agrees; no native memory is written. */
  }

  assert(c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));
  if(kind!=C3_ENGINE_ALARM) {
   const unsigned geometry[]={4,8,16,22};
   for(unsigned j=0;j<sizeof geometry/sizeof geometry[0];j++) {
    prefix[geometry[j]]^=1;
    assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));
    prefix[geometry[j]]^=1;
   }
  }

  if(kind!=C3_ENGINE_ALARM) {
   uint8_t environment[156]={0};memcpy(environment,prefix,sizeof prefix);
   environment[142]=2;environment[143]=1;
   c3_acl_timing_snapshot_t source={.lifecycle_epoch=256,.captured_coarse=x->c,.captured_fine=x->f,
    .scheduled_coarse=get(prefix+4),.scheduled_fine=get(prefix+8),.duration_hus=get(prefix+16),
    .priority=prefix[22],.state_raw=1,.start_callback=get(prefix+24),.cancel_callback=get(prefix+32),
    .frame_callback=0x400010cc};
   source.identity=(c3_coex_identity_t){.count=5,.flags=7,.manager=0x3fcb0000,
    .link_env=(uint32_t)argument,.record=0x3fcb2000,.link_mask=4,.link_id=2,.record_id=0x802};
   source.identity.states[2]=9;
   assert(c3_sched_acl_source_matches(&source,256,&request,environment,sizeof environment));
   assert(c3_sched_callback_acl_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,
    &source,256,&request,environment,sizeof environment)==(x->family==C3_SCHED_ACL));
   if(x->family==C3_SCHED_ACL) {
    assert(!c3_sched_callback_acl_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,
     &source,512,&request,environment,sizeof environment));
    assert(!c3_sched_callback_acl_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,
     &source,256,&request,environment,155));
    source.identity.link_env+=4;
    assert(!c3_sched_callback_acl_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,
     &source,256,&request,environment,sizeof environment));source.identity.link_env-=4;
    environment[142]^=1;
    assert(!c3_sched_callback_acl_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,
     &source,256,&request,environment,sizeof environment));
   }
  }

  assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch+1,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));
  assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch+1,&request,prefix,sizeof prefix));
  request.key.id++;assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));request.key.id--;
  request.target_raw^=2;assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));request.target_raw^=2;
  bool busy=x->e.dispatch_busy;x->e.dispatch_busy=false;
  assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));x->e.dispatch_busy=busy;
  prefix[kind==C3_ENGINE_START?24:kind==C3_ENGINE_CANCEL?32:8]^=2;
  assert(!c3_sched_callback_owner_matches(&x->e,x->e.hs_owner.epoch,x->e.hus_owner.epoch,&request,prefix,sizeof prefix));
 }

 assert(c3_sched_engine_event_step(&x->e,&x->driver,2)==C3_ENGINE_REFUSED);
 assert(c3_sched_engine_cancel_step(&x->e,&x->driver)==C3_ENGINE_REFUSED);
 x->before=x->hardware;x->after=x->hardware;
 *r=(c3_sched_engine_callback_receipt_t){.scope_exclusive=true,.before=&x->before,.after=&x->after};
 if(x->mode==3)return false;
 if(x->mode==4){r->scope_exclusive=false;return true;}
 if(x->mode==8){x->before.raw[12]=1;x->before.raw[257]=1;x->before.raw[258]=1;x->after=x->before;return true;} /* foreign queue */
 if(x->mode==5){x->after.raw[258]=1;return true;} /* no-publication contradiction */
 if(kind==C3_ENGINE_START) {
  if(x->mode==0||x->mode==1) {c3_sched_remove_result_t removed;
   assert(c3_sched_engine_remove(&x->e,argument,1,&removed));assert(removed.place==C3_SCHED_REMOVE_ACTIVE);}
  if(x->mode==13) {uint32_t status=99;
   assert(x->remove_service&&c3_sched_remove_service_run(x->remove_service,argument,1,&status)==C3_REMOVE_SERVICE_DONE&&status==0);}
  if(x->mode==1||x->mode==2||x->mode==13) {
   unsigned slot=x->after.raw[257];uint8_t *entry=x->after.raw+16u*slot;
   put(entry,16);put(entry+4,0x40380000);put(entry+8,slot+1);entry[12]=1;
   x->after.raw[257]=(uint8_t)((slot+1)&15);x->after.raw[258]++;
   r->backing=0x3000+slot*0x100;
   x->published=(c3_sched_program_lease_t){.key=key,.callback=0x40380000,.backing=r->backing,.token=slot+1,.coarse_raw=16};
  }
 } else if(kind==C3_ENGINE_CANCEL&&x->mode==6) {
  put(x->raw+4,32);
  assert(c3_sched_engine_admit(&x->e,x->family,argument,x->raw,36,0,0,2,&x->successor));
 } else if(kind==C3_ENGINE_CANCEL&&x->mode==12) {
  c3_sched_key_t added;put(x->raw+4,64);
  assert(c3_sched_engine_admit(&x->e,x->family,99,x->raw,36,0,0,2,&added));
  assert(c3_sched_engine_cancel(&x->e,added));
 } else if(kind==C3_ENGINE_ALARM&&x->mode==7) {
  uint32_t id;bool rearm;
  assert(c3_sched_alarm_set(&x->e.alarms,argument,120,target,100,0,&id,&rearm));
 }
 if(x->nested_insert)assert(x->nested_insert(x->nested_context));
 x->hardware=x->after;return true;
}
static void activate(c3_sched_timer_owner_t *owner)
{
 c3_sched_timer_quiescence_t q={.epoch=1,.complete=true,.serialized=true,.producer_frozen=true,
 .timer_disabled=true,.sleep_mirror_disabled=true,.irq_quiescent=true,.callbacks_quiescent=true,
 .programmer_empty=true,.calendar_empty=true};c3_sched_timer_ticket_t t;
 assert(c3_sched_timer_transfer_begin(owner,C3_TIMER_COMPONENT,&q,&t));
 assert(c3_sched_timer_transfer_complete(owner,t,&q,true)); /* synthetic only, not hardware evidence */
}
static void init(fixture_t *x,c3_sched_family_t family)
{
 memset(x,0,sizeof *x);assert(c3_sched_engine_init(&x->e,1,5,10000));x->c=14;x->family=family;
 put(x->raw+4,16);put(x->raw+16,1000);x->raw[22]=5;put(x->raw+24,0x40001234);put(x->raw+32,0x40005678);
 x->driver=(c3_sched_engine_driver_t){x,now,invoke};
 c3_sched_key_t k;assert(!c3_sched_engine_admit(&x->e,family,1,x->raw,36,0,0,2,&k));
 activate(&x->e.hus_owner);activate(&x->e.hs_owner);
 assert(c3_sched_engine_valid(&x->e));
}
static void frame_successor(void)
{
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t old,extra,next={99,99};
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&old));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  for(unsigned i=0;i<7;i++){put(x.raw+4,64+16*i);assert(c3_sched_engine_admit(&x.e,x.family,100+i,x.raw,36,0,0,2,&extra));}
  c3_sched_frame_ticket_t t;
  assert(c3_sched_engine_frame_begin(&x.e,0,x.e.programmer.slots[0],4,&x.hardware,true,&t));
  c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&x.e,1,1,&removed));put(x.raw+4,32);
  assert(!c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  assert(next.id==99&&next.generation==99&&!x.e.frame.successor&&x.e.programmer.slots[0].used);
  assert(c3_sched_engine_remove(&x.e,100,0,&removed));
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  assert(c3_sched_engine_frame_end(&x.e,t,&x.hardware,true)&&c3_sched_engine_valid(&x.e));
 }
 for(unsigned mode=0;mode<5;mode++) {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t old,next;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&old));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  c3_sched_program_lease_t held=x.e.programmer.slots[0];c3_sched_frame_ticket_t t;
  assert(!c3_sched_engine_frame_begin(&x.e,0,held,4,&x.hardware,false,&t));
  c3_sched_program_lease_t wrong=held;wrong.backing++;
  assert(!c3_sched_engine_frame_begin(&x.e,0,wrong,4,&x.hardware,true,&t));
  assert(!c3_sched_engine_frame_begin(&x.e,0,held,2,&x.hardware,true,&t));
  assert(!c3_sched_engine_frame_begin(&x.e,0,held,3,&x.hardware,true,&t));
  assert(c3_sched_engine_frame_begin(&x.e,0,held,4,&x.hardware,true,&t));
  assert(!c3_sched_engine_frame_begin(&x.e,0,held,4,&x.hardware,true,&t));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_REFUSED);
  c3_sched_program_snapshot_t drained=x.hardware;drained.raw[12]=0;drained.raw[256]=1;drained.raw[258]=0;
  assert(!c3_sched_engine_pop_observed(&x.e,&x.hardware,&drained,true));
  put(x.raw+4,32);
  /* Arbiter ownership must be removed before granting the exception. */
  assert(!c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&x.e,1,1,&removed));
  assert(!c3_sched_engine_admit(&x.e,C3_SCHED_SCAN,1,x.raw,36,0,0,2,&next));
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  assert(next.id!=old.id&&x.e.programmer.slots[0].used&&c3_sched_engine_valid(&x.e));
  assert(!c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  c3_sched_frame_ticket_t stale=t;stale.serial++;
  assert(!c3_sched_engine_frame_end(&x.e,stale,&x.hardware,true));
  assert(x.e.frame.live&&!x.e.fault);
  if(mode==1) {
   assert(c3_sched_engine_remove(&x.e,1,0,&removed));
   assert(!c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&next));
  }
  c3_sched_program_snapshot_t after=x.hardware;
  if(mode==2)after.raw[4]^=1;
  if(mode==3)x.e.hs_owner.epoch++;
  if(mode>=2) {
   assert(!c3_sched_engine_frame_end(&x.e,t,&after,mode!=4));
   assert(x.e.fault&&x.e.frame.live&&x.e.programmer.slots[0].used);
   assert(!c3_sched_engine_pop_observed(&x.e,&x.hardware,&drained,true));continue;
  }
  assert(c3_sched_engine_frame_end(&x.e,t,&after,true));
  assert(!c3_sched_engine_frame_end(&x.e,t,&after,true));
  assert(!c3_sched_engine_frame_begin(&x.e,0,held,4,&after,true,&t));
  assert(x.e.frame_claimed==1);
  assert(!memcmp(&held,&x.e.programmer.slots[0],sizeof held));
  assert(c3_sched_engine_pop_observed(&x.e,&x.hardware,&drained,true));x.hardware=drained;
  assert(c3_sched_programmer_empty(&x.e.programmer)&&!x.e.frame_claimed&&c3_sched_engine_valid(&x.e));
  if(!mode) {x.c=30;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);}
 }
}
/* Synthetic component services: no native function is executed here. */
typedef struct {
 fixture_t x;c3_sched_frame_command_t command;c3_sched_frame_driver_t driver;
 unsigned mode,captures,calls;
} frame_fixture_t;
static bool frame_capture(void *context,c3_sched_program_snapshot_t *out,bool *exclusive)
{
 frame_fixture_t *f=context;f->captures++;
 if(f->mode==10||(f->mode==3&&f->captures==2))return false;
 *out=f->x.hardware;*exclusive=!(f->mode==11||(f->mode==4&&f->captures==2));
 if(f->mode==5&&f->captures==2)out->raw[4]^=2;
 return true;
}
static c3_sched_frame_result_t frame_invoke(void *context,const c3_sched_frame_request_t *r)
{
 frame_fixture_t *f=context;fixture_t *x=&f->x;f->calls++;
 assert(c3_sched_frame_request_matches(&x->e,r));
 c3_sched_frame_request_t bad=*r;
 bad.token_raw++;assert(!c3_sched_frame_request_matches(&x->e,&bad));bad=*r;
 bad.coarse_raw++;assert(!c3_sched_frame_request_matches(&x->e,&bad));bad=*r;
 bad.target_raw^=2;assert(!c3_sched_frame_request_matches(&x->e,&bad));bad=*r;
 bad.ticket.serial++;assert(!c3_sched_frame_request_matches(&x->e,&bad));bad=*r;
 bad.ticket.status_raw=2;assert(!c3_sched_frame_request_matches(&x->e,&bad));
 assert(c3_sched_frame_run(&f->command,&x->e,0,4,&f->driver)==C3_FRAME_REFUSED);
 assert(c3_sched_engine_event_step(&x->e,&x->driver,2)==C3_ENGINE_REFUSED);
 c3_sched_program_snapshot_t drained=x->hardware;drained.raw[12]=0;drained.raw[256]=1;drained.raw[258]=0;
 assert(!c3_sched_engine_pop_observed(&x->e,&x->hardware,&drained,true));
 c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&x->e,1,1,&removed));
 put(x->raw+4,32);assert(c3_sched_engine_admit(&x->e,x->family,1,x->raw,36,0,0,2,&x->successor));
 if(f->mode==1)return C3_FRAME_REFUSED;
 if(f->mode==2)return C3_FRAME_UNCONFIRMED;
 if(f->mode==6)x->e.hs_owner.epoch++;
 if(f->mode==7)f->command.completed++;
 if(f->mode==8)f->command.request.token_raw++;
 if(f->mode==14)f->command.retired++;
 if(f->mode==15)f->command.pending_retirement=true;
 return C3_FRAME_RETURNED;
}
static void frame_driver_tests(void)
{
 for(unsigned mode=0;mode<=15;mode++) {
  frame_fixture_t f={0};init(&f.x,C3_SCHED_ACL);f.x.mode=2;f.mode=mode;
  f.driver=(c3_sched_frame_driver_t){&f,frame_capture,frame_invoke};
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.x.e,f.x.family,1,f.x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  if(mode==9) {f.x.e.programmer.slots[0].callback=0;put(f.x.hardware.raw+4,0);}
  uint8_t status=mode==12?0:mode==13?1:4;
  c3_sched_program_lease_t held=f.x.e.programmer.slots[0];
  c3_sched_engine_t saved=f.x.e;
  assert(c3_sched_frame_run(&f.command,&f.x.e,16,status,&f.driver)==C3_FRAME_REFUSED);
  assert(c3_sched_frame_run(&f.command,&f.x.e,0,2,&f.driver)==C3_FRAME_REFUSED);
  assert(!f.captures&&!memcmp(&saved,&f.x.e,sizeof saved));
  c3_sched_frame_result_t result=c3_sched_frame_run(&f.command,&f.x.e,0,status,&f.driver);
  assert(!f.command.in_call&&!memcmp(&held,&f.x.e.programmer.slots[0],sizeof held));
  if(mode==9||mode==10||mode==11) {
   assert(result==C3_FRAME_REFUSED&&!f.command.uncertain&&!f.x.e.frame.live&&!f.x.e.fault&&!f.calls);
   assert(!memcmp(&saved,&f.x.e,sizeof saved));continue;
  }
  if((mode>=1&&mode<=8)||mode>=14) {
   assert(result==C3_FRAME_UNCONFIRMED&&f.command.uncertain&&f.x.e.frame.live&&f.x.e.fault);
   assert(f.x.e.hs_owner.uncertain&&f.x.e.hus_owner.uncertain);
   unsigned calls=f.calls,captures=f.captures;
   assert(c3_sched_frame_run(&f.command,&f.x.e,0,status,&f.driver)==C3_FRAME_REFUSED);
   assert(calls==f.calls&&captures==f.captures);continue;
  }
  assert(result==C3_FRAME_RETURNED&&f.command.completed==1&&!f.command.uncertain);
  assert(!f.x.e.frame.live&&!f.x.e.fault&&f.captures==2&&f.calls==1);
  assert(f.x.e.frame_claimed==1);
  assert(c3_sched_frame_run(&f.command,&f.x.e,0,status,&f.driver)==C3_FRAME_REFUSED);
  assert(f.captures==2&&f.calls==1);
  c3_sched_program_snapshot_t after=f.x.hardware;after.raw[12]=0;after.raw[256]=1;after.raw[258]=0;
  assert(c3_sched_frame_retire(&f.command,&f.x.e,&after,6u<<3,true)==C3_FRAME_RETURNED);
  assert(!f.command.pending_retirement&&f.command.completed==f.command.retired);
  assert(c3_sched_programmer_empty(&f.x.e.programmer)&&!f.x.e.frame_claimed);
 }
 /* Every ring position, wraparound, end/skip status and independent retirement. */
 for(unsigned slot=0;slot<16;slot++)for(unsigned kind=0;kind<3;kind++) {
  frame_fixture_t f={0};init(&f.x,C3_SCHED_ACL);f.x.mode=2;
  f.driver=(c3_sched_frame_driver_t){&f,frame_capture,frame_invoke};
  c3_sched_key_t key;assert(c3_sched_engine_admit(&f.x.e,f.x.family,1,f.x.raw,36,0,0,2,&key));
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  c3_sched_program_lease_t held=f.x.e.programmer.slots[0];
  f.x.e.programmer.slots[0]=(c3_sched_program_lease_t){0};f.x.e.programmer.slots[slot]=held;
  c3_sched_program_snapshot_t moved={0};memcpy(moved.raw+16*slot,f.x.hardware.raw,16);
  moved.raw[256]=(uint8_t)slot;moved.raw[257]=(uint8_t)((slot+1)&15);moved.raw[258]=1;f.x.hardware=moved;
  uint8_t status=kind==2?4:(uint8_t)kind;
  assert(c3_sched_frame_run(&f.command,&f.x.e,slot,status,&f.driver)==C3_FRAME_RETURNED);
  assert(f.x.e.frame_claimed==(1u<<slot));
  c3_sched_program_snapshot_t after=moved;after.raw[16*slot+12]=0;after.raw[256]=after.raw[257];after.raw[258]=0;
  assert(f.command.pending_retirement&&f.command.retired==0);
  assert(c3_sched_frame_retire(&f.command,&f.x.e,&after,6u<<3,true)==C3_FRAME_RETURNED);
  assert(!f.command.pending_retirement&&f.command.retired==1);
  assert(c3_sched_frame_retire(&f.command,&f.x.e,&after,6u<<3,true)==C3_FRAME_REFUSED);
  assert(!f.x.e.frame_claimed&&c3_sched_programmer_empty(&f.x.e.programmer)&&c3_sched_engine_valid(&f.x.e));
  /* The same fixed command can serve the successor only after retirement. */
  f.x.hardware=after;f.x.c=30;
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  unsigned next=(slot+1)&15u;
  assert(c3_sched_frame_run(&f.command,&f.x.e,next,status,&f.driver)==C3_FRAME_RETURNED);
  assert(f.command.completed==2&&f.command.retired==1&&f.command.pending_retirement);
  after=f.x.hardware;after.raw[16*next+12]=0;after.raw[256]=after.raw[257];after.raw[258]=0;
  assert(c3_sched_frame_retire(&f.command,&f.x.e,&after,6u<<3,true)==C3_FRAME_RETURNED);
  assert(f.command.retired==2&&!f.command.pending_retirement&&!f.x.e.frame_claimed);
 }
 /* Bad/stale retirement evidence never frees the held physical lease. */
 for(unsigned mode=0;mode<12;mode++) {
  frame_fixture_t f={0};init(&f.x,C3_SCHED_ACL);f.x.mode=2;
  f.driver=(c3_sched_frame_driver_t){&f,frame_capture,frame_invoke};
  c3_sched_key_t key;assert(c3_sched_engine_admit(&f.x.e,f.x.family,1,f.x.raw,36,0,0,2,&key));
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_frame_run(&f.command,&f.x.e,0,4,&f.driver)==C3_FRAME_RETURNED);
  assert(f.command.pending_retirement&&f.command.retired==0);
  c3_sched_program_snapshot_t after=f.x.hardware;after.raw[12]=0;after.raw[256]=1;after.raw[258]=0;
  c3_sched_program_lease_t held=f.x.e.programmer.slots[0];
  const c3_sched_program_snapshot_t *receipt=&after;uint16_t control=6u<<3;bool exclusive=true;
  if(mode==1)after=f.x.hardware;
  if(mode==2)exclusive=false;
  if(mode==3)control=3u<<3;
  if(mode==4)f.command.lease.backing++;
  if(mode==5)f.command.request.ticket.generation++;
  if(mode==6)f.command.request.target_raw^=2;
  if(mode==7)after.raw[16]^=1;
  if(mode==8)f.x.e.hs_owner.epoch++;
  if(mode==9)receipt=&f.command.after;
  if(mode==10)f.command.request.ticket.serial++;
  if(mode==11)f.command.request.ticket.status_raw=0;
  c3_sched_frame_result_t result=c3_sched_frame_retire(&f.command,&f.x.e,receipt,control,exclusive);
  if(!mode) {
   assert(result==C3_FRAME_RETURNED&&!f.command.pending_retirement&&f.command.retired==1);continue;
  }
  assert(f.command.pending_retirement&&f.command.retired==0&&f.x.e.frame_claimed==1);
  assert(!memcmp(&held,&f.x.e.programmer.slots[0],sizeof held));
  if(mode==9) {
   assert(result==C3_FRAME_REFUSED&&!f.command.uncertain&&!f.x.e.fault);
   assert(c3_sched_frame_retire(&f.command,&f.x.e,&after,control,true)==C3_FRAME_RETURNED);
  } else assert(result==C3_FRAME_UNCONFIRMED&&f.command.uncertain&&f.x.e.fault&&
    f.x.e.hs_owner.uncertain&&f.x.e.hus_owner.uncertain);
 }
 /* A final scan image retiring two entries cannot substitute for one receipt. */
 for(unsigned aggregate=0;aggregate<2;aggregate++) {
  frame_fixture_t f={0};init(&f.x,C3_SCHED_ACL);f.x.mode=1;
  f.driver=(c3_sched_frame_driver_t){&f,frame_capture,frame_invoke};
  c3_sched_key_t first,second;
  assert(c3_sched_engine_admit(&f.x.e,f.x.family,1,f.x.raw,36,0,0,2,&first));
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  put(f.x.raw+4,32);assert(c3_sched_engine_admit(&f.x.e,f.x.family,2,f.x.raw,36,0,0,2,&second));
  f.x.c=30;assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  assert(f.x.hardware.raw[258]==2);
  assert(c3_sched_frame_run(&f.command,&f.x.e,0,4,&f.driver)==C3_FRAME_RETURNED);
  c3_sched_program_lease_t survivor=f.x.e.programmer.slots[1];
  c3_sched_program_snapshot_t after=f.x.hardware;after.raw[12]=0;after.raw[256]=1;after.raw[258]=1;
  if(aggregate){after.raw[28]=0;after.raw[256]=2;after.raw[258]=0;}
  c3_sched_frame_result_t result=c3_sched_frame_retire(&f.command,&f.x.e,&after,6u<<3,true);
  assert(!memcmp(&survivor,&f.x.e.programmer.slots[1],sizeof survivor));
  if(aggregate)assert(result==C3_FRAME_UNCONFIRMED&&f.x.e.fault&&f.command.pending_retirement&&f.x.e.programmer.slots[0].used);
  else assert(result==C3_FRAME_RETURNED&&!f.x.e.fault&&!f.command.pending_retirement&&!f.x.e.programmer.slots[0].used);
 }
 /* A completion of another slot cannot make an earlier held slot callable again. */
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=1;c3_sched_key_t first,second;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&first));
  put(x.raw+4,32);assert(c3_sched_engine_admit(&x.e,x.family,2,x.raw,36,0,0,2,&second));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  x.c=30;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  for(unsigned slot=0;slot<2;slot++) {
   c3_sched_frame_ticket_t ticket;
   assert(c3_sched_engine_frame_begin(&x.e,slot,x.e.programmer.slots[slot],4,&x.hardware,true,&ticket));
   assert(c3_sched_engine_frame_end(&x.e,ticket,&x.hardware,true));
  }
  c3_sched_frame_ticket_t ticket;
  assert(!c3_sched_engine_frame_begin(&x.e,0,x.e.programmer.slots[0],4,&x.hardware,true,&ticket));
  assert(x.e.frame_claimed==3&&c3_sched_engine_valid(&x.e));
 }
 /* Native adapter OFF: no verifier/native/context read or state mutation. */
 c3_sched_frame_native_t native={0},copy=native;c3_sched_frame_request_t request={0};
 assert(c3_sched_frame_native_invoke(&native,&request)==C3_FRAME_REFUSED);
 assert(!memcmp(&native,&copy,sizeof native));
 assert(c3_sched_frame_native_invoke(NULL,NULL)==C3_FRAME_REFUSED);
}
typedef struct {
 fixture_t x;c3_sched_finish_t finish;c3_sched_finish_driver_t driver;
 uint8_t hardware[256];unsigned mode,calls,commits,captures,idles;
} finish_fixture_t;
static bool finish_capture(void *context,c3_sched_program_capture_image_t *out)
{
 finish_fixture_t *f=context;f->captures++;
 if(f->mode==1||(f->mode==5&&f->commits))return false;
 out->software=f->x.hardware;memcpy(out->hardware,f->hardware,sizeof out->hardware);return true;
}
static c3_sched_frame_result_t finish_invoke(void *context,const c3_sched_frame_request_t *r)
{
 finish_fixture_t *f=context;f->calls++;assert(c3_sched_frame_request_matches(&f->x.e,r));
 assert(c3_sched_finish_run(&f->finish,&f->x.e,C3_FINISH_SKIP,&f->driver)==C3_FINISH_REFUSED);
 assert(c3_sched_engine_event_step(&f->x.e,&f->x.driver,2)==C3_ENGINE_REFUSED);
 if(f->mode==2)return C3_FRAME_UNCONFIRMED;
 c3_sched_event_t event;assert(c3_sched_bridge_lookup(&f->x.e.bridge,r->ticket.key,&event));
 c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&f->x.e,event.producer_cookie,1,&removed));
 if(f->mode==9) {
  c3_sched_key_t next;put(f->x.raw+4,100);
  assert(c3_sched_engine_admit(&f->x.e,event.family,event.producer_cookie,f->x.raw,36,0,0,2,&next));
 }
 return C3_FRAME_RETURNED;
}
static bool finish_commit(void *context,const c3_sched_finish_plan_t *p)
{
 finish_fixture_t *f=context;f->commits++;
 if(f->mode==3)return false;
 assert(c3_sched_finish_apply_owned(p,&f->x.hardware));
 if(f->mode==4)f->x.hardware.raw[4]^=2;
 return true;
}
static bool finish_idle(void *context)
{finish_fixture_t *f=context;f->idles++;assert(!f->x.hardware.raw[258]);return f->mode!=6;}
static void finish_init(finish_fixture_t *f,unsigned count,unsigned first)
{
 memset(f,0,sizeof *f);init(&f->x,C3_SCHED_ACL);f->x.mode=1;
 f->driver=(c3_sched_finish_driver_t){f,finish_capture,finish_invoke,finish_commit,finish_idle,NULL};
 for(unsigned i=0;i<count;i++) {
  put(f->x.raw+4,16+16*i);f->x.c=14+16*i;c3_sched_key_t key;
  assert(c3_sched_engine_admit(&f->x.e,f->x.family,i+1,f->x.raw,36,0,0,2,&key));
  assert(c3_sched_engine_event_step(&f->x.e,&f->x.driver,2)==C3_ENGINE_STARTED);
 }
 c3_sched_program_snapshot_t raw=f->x.hardware;memset(&f->x.hardware,0,sizeof f->x.hardware);
 c3_sched_programmer_t slots=f->x.e.programmer;memset(&f->x.e.programmer,0,sizeof f->x.e.programmer);
 for(unsigned i=0;i<count;i++) {
  unsigned slot=(first+i)&15u;memcpy(f->x.hardware.raw+16*slot,raw.raw+16*i,16);
  f->x.e.programmer.slots[slot]=slots.slots[i];f->hardware[16*slot]=6u<<3;
 }
 f->x.hardware.raw[256]=(uint8_t)first;f->x.hardware.raw[257]=(uint8_t)((first+count)&15u);f->x.hardware.raw[258]=(uint8_t)count;
}
typedef struct {
 finish_fixture_t base;
 unsigned sw_captures;
 bool fail_after_commit;
} finish_sw_fixture_t;
static bool finish_capture_sw(void *context,c3_sched_program_snapshot_t *out)
{
 finish_sw_fixture_t *sw=context;finish_fixture_t *f=&sw->base;
 sw->sw_captures++;
 if(sw->fail_after_commit&&f->commits)return false;
 *out=f->x.hardware;return true;
}
static void finish_tests(void)
{
 for(unsigned first=0;first<16;first++) {
  finish_fixture_t f;finish_init(&f,3,first);
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_RETIRED);
  assert(f.calls==3&&f.commits==3&&f.idles==1&&f.finish.completed==3);
  assert(!f.finish.uncertain&&!f.finish.frame.pending_retirement&&!f.x.e.frame_claimed);
  assert(c3_sched_programmer_empty(&f.x.e.programmer)&&c3_sched_engine_valid(&f.x.e));
  assert(f.finish.frame.completed==3&&f.finish.frame.retired==3);
  finish_init(&f,3,first);f.hardware[16*first]=3u<<3;
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_SCAN_DONE);
  assert(f.calls==2&&f.commits==3&&!f.idles&&f.x.hardware.raw[258]==1);
  assert(f.x.hardware.raw[257]==((first+1)&15u)&&f.x.e.programmer.slots[first].used);
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_END,&f.driver)==C3_FINISH_RETIRED);
  assert(f.calls==3&&f.commits==4&&f.idles==1&&c3_sched_programmer_empty(&f.x.e.programmer));
 }
 for(unsigned state=0;state<8;state++) {
  finish_fixture_t f;finish_init(&f,1,0);f.hardware[0]=(uint8_t)(state<<3);
  c3_sched_finish_result_t result=c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_END,&f.driver);
  bool done=state>=3&&state<=5;
  assert(result==(done?C3_FINISH_RETIRED:C3_FINISH_IDLE));
  assert(f.calls==(done?1u:0u)&&f.commits==(done?1u:0u));
  if(done)assert(f.finish.frame.request.ticket.status_raw==(state==4?1:0));
 }
 for(unsigned mode=1;mode<=6;mode++) {
  finish_fixture_t f;finish_init(&f,1,0);f.mode=mode;
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_UNCONFIRMED);
  assert(f.finish.uncertain&&f.x.e.fault&&!f.finish.busy);
  if(mode!=6)assert(f.x.e.programmer.slots[0].used);
  unsigned calls=f.calls,commits=f.commits;
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_REFUSED);
  assert(calls==f.calls&&commits==f.commits);
 }
 {
  finish_fixture_t f;finish_init(&f,1,0);f.mode=9;
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_RETIRED);
  assert(f.x.e.bridge.calendar.count==1&&c3_sched_programmer_empty(&f.x.e.programmer));
 }
 {
  finish_fixture_t f;finish_init(&f,0,0);
  assert(c3_sched_finish_run(&f.finish,&f.x.e,C3_FINISH_SKIP,&f.driver)==C3_FINISH_IDLE);
  assert(f.idles==1&&!f.calls&&!f.commits);
  assert(!c3_sched_finish_native_ready(NULL,&f.x.e));
  assert(c3_sched_finish_native_run(&f.finish,&f.x.e,C3_FINISH_SKIP,NULL)==C3_FINISH_REFUSED);
  assert(!c3_sched_program_capture_native_commit(NULL,NULL));
  assert(!c3_sched_program_capture_native_idle(NULL));
  assert(!c3_sched_program_capture_native_observe_empty(NULL));
 }
 {
  finish_sw_fixture_t sw={0};finish_init(&sw.base,1,0);
  sw.base.driver=(c3_sched_finish_driver_t){&sw,finish_capture,finish_invoke,finish_commit,finish_idle,finish_capture_sw};
  sw.base.hardware[0]=3u<<3;
  assert(c3_sched_finish_run(&sw.base.finish,&sw.base.x.e,C3_FINISH_END,&sw.base.driver)==C3_FINISH_RETIRED);
  assert(sw.base.calls==1&&sw.base.commits==1&&sw.base.idles==1&&sw.base.captures==1&&sw.sw_captures==4);
  finish_sw_fixture_t skip={0};finish_init(&skip.base,2,3);
  skip.base.driver=(c3_sched_finish_driver_t){&skip,finish_capture,finish_invoke,finish_commit,finish_idle,finish_capture_sw};
  assert(c3_sched_finish_run(&skip.base.finish,&skip.base.x.e,C3_FINISH_SKIP,&skip.base.driver)==C3_FINISH_RETIRED);
  assert(skip.base.calls==2&&skip.base.commits==2&&skip.base.idles==1&&skip.base.captures==4&&skip.sw_captures==7);
  finish_sw_fixture_t fail={0};finish_init(&fail.base,1,0);
  fail.base.driver=(c3_sched_finish_driver_t){&fail,finish_capture,finish_invoke,finish_commit,finish_idle,finish_capture_sw};
  fail.fail_after_commit=true;fail.base.hardware[0]=3u<<3;
  assert(c3_sched_finish_run(&fail.base.finish,&fail.base.x.e,C3_FINISH_END,&fail.base.driver)==C3_FINISH_UNCONFIRMED);
  assert(fail.base.finish.uncertain&&fail.base.x.e.fault);
 }
}
typedef struct {
 fixture_t x;c3_sched_publication_t publication;c3_sched_publication_driver_t driver;
 uint8_t roots[20],nodes[C3_ISO_SCHED_CAPACITY][36];unsigned mode,reads,writes;
} publication_fixture_t;
static bool publication_read(void *context,uint8_t roots[20],c3_sched_publication_source_t *out,unsigned cap,unsigned *count)
{
 publication_fixture_t *f=context;f->reads++;if(f->mode==1)return false;
 assert(cap==C3_ISO_SCHED_CAPACITY);memcpy(roots,f->roots,20);unsigned n=0;
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(f->x.e.records[i].used) {
  const c3_sched_native_admission_t *a=&f->x.e.records[i].admission;c3_sched_event_t event;
  assert(c3_sched_bridge_lookup(&f->x.e.bridge,a->key,&event));if(!(event.owners&C3_SCHED_OWNER_ARBITER))continue;
  unsigned slot=(unsigned)(a->producer_cookie-0x1000)/0x100;assert(slot<C3_ISO_SCHED_CAPACITY);
  out[n].key=a->key;out[n].cookie=a->producer_cookie;memcpy(out[n].raw,f->nodes[slot],36);n++;
 }
 if(f->mode==4&&f->writes&&n)out[0].raw[24]^=2;
 *count=f->mode==5?0:n;return true;
}
static bool publication_write(void *context,const c3_sched_publication_plan_t *p)
{
 publication_fixture_t *f=context;f->writes++;
 assert(c3_sched_publication_valid(&f->x.e,p));
 assert(!memcmp(f->roots,p->before,20));if(f->mode==2)return false;
 for(unsigned i=0;i<p->count;i++) {
  unsigned slot=(unsigned)(p->nodes[i].cookie-0x1000)/0x100;
  assert(!memcmp(f->nodes[slot],p->nodes[i].before,36));memcpy(f->nodes[slot],p->nodes[i].after,36);
 }
 memcpy(f->roots,p->after,20);
 if(f->mode==3)return false;
 if(f->mode==7)f->x.e.hs_owner.epoch++;
 return true;
}
static void publication_init(publication_fixture_t *f,c3_sched_family_t family)
{
 memset(f,0,sizeof *f);init(&f->x,family);
 f->driver=(c3_sched_publication_driver_t){f,publication_read,publication_write};
 assert(c3_sched_publication_init(&f->publication,&f->x.e,f->roots));
}
static c3_sched_key_t publication_admit(publication_fixture_t *f,unsigned slot)
{
 c3_sched_key_t k;put(f->x.raw+4,16+slot*16);
 assert(c3_sched_engine_admit(&f->x.e,f->x.family,0x1000+0x100*slot,f->x.raw,36,0,0,2,&k));
 memcpy(f->nodes[slot],f->x.raw,36);return k;
}
static void publication_tests(void)
{
 for(unsigned family=C3_SCHED_ADV;family<=C3_SCHED_PRIVACY;family++) {
  publication_fixture_t f;publication_init(&f,(c3_sched_family_t)family);publication_admit(&f,0);publication_admit(&f,1);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(get(f.roots)==0x1000&&get(f.roots+4)==0x1100&&get(f.nodes[0])==0x1100&&!get(f.nodes[1]));
  c3_sched_publication_plan_t p=f.publication.plan;p.after[0]^=1;assert(!c3_sched_publication_valid(&f.x.e,&p));
  p=f.publication.plan;p.nodes[0].after[24]^=2;assert(!c3_sched_publication_valid(&f.x.e,&p));
  p=f.publication.plan;p.nodes[1].after[0]=1;assert(!c3_sched_publication_valid(&f.x.e,&p));
  c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&f.x.e,0x1000,0,&removed));
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(get(f.roots)==0x1100&&get(f.roots+4)==0x1100&&!get(f.roots+8));
  f.x.c=30;f.x.mode=2;
  assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(!get(f.roots)&&!get(f.roots+4)&&get(f.roots+8)==0x1100);
  assert(c3_sched_engine_remove(&f.x.e,0x1100,1,&removed));
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  for(unsigned i=0;i<20;i++)assert(!f.roots[i]);
  assert(f.x.e.programmer.slots[0].used); /* publishing removal never frees radio backing */
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_SCAN);c3_sched_key_t k=publication_admit(&f,0);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));assert(c3_sched_engine_cancel(&f.x.e,k));
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(!get(f.roots)&&get(f.roots+12)==0x1000&&get(f.roots+16)==0x1000);
 }
 for(unsigned mode=1;mode<=7;mode++) {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);publication_admit(&f,0);f.mode=mode;
  if(mode==6)f.roots[0]=1;
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault&&!f.publication.busy);
  if(mode==1||mode==5||mode==6)assert(!f.writes);
  unsigned writes=f.writes;assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));assert(writes==f.writes);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);
  c3_sched_key_t k0=publication_admit(&f,0);(void)k0;
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  unsigned writes=f.writes;
  put(f.nodes[0]+16,9180);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.writes==writes);
  assert(c3_sched_engine_valid(&f.x.e));
  assert(f.x.e.bridge.calendar.pending[0].request.duration_hus==9180);
  assert(get(f.nodes[0]+16)==9180);
  put(f.nodes[0]+16,4000);
  c3_sched_key_t k1=publication_admit(&f,1);(void)k1;
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.writes==writes+1);
  assert(c3_sched_engine_valid(&f.x.e));
  assert(f.x.e.bridge.calendar.pending[0].request.duration_hus==4000);
  assert(get(f.nodes[0]+16)==4000);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ADV);
  publication_admit(&f,0);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  put(f.nodes[0]+16,2000);
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);
  publication_admit(&f,0);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  put(f.nodes[0]+16,624);
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);
  publication_admit(&f,0);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  put(f.nodes[0]+16,400001);
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);
  publication_admit(&f,0);publication_admit(&f,1);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  put(f.nodes[0]+16,20000);
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault);
 }
 {
  publication_fixture_t f;publication_init(&f,C3_SCHED_ACL);
  publication_admit(&f,0);
  assert(c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  put(f.nodes[0]+16,4000);f.nodes[0][24]^=1;
  assert(!c3_sched_publication_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault);
 }
 c3_sched_publication_native_t native={0};c3_sched_publication_driver_t d={0},saved=d;
 assert(!c3_sched_publication_native_bind(&native,&d));assert(!memcmp(&d,&saved,sizeof d));
 c3_sched_engine_native_t engine_native={0};c3_sched_engine_driver_t driver={0},copy=driver;
 assert(!c3_sched_engine_native_bind(&engine_native,&driver));assert(!memcmp(&driver,&copy,sizeof driver));
 c3_sched_runtime_native_t rt={0};c3_sched_runtime_native_targets_t targets={0},before=targets;
 assert(!c3_sched_runtime_native_prepare(&rt));assert(!c3_sched_runtime_native_arm(&rt,&targets));
 assert(!memcmp(&before,&targets,sizeof targets));
 assert(c3_sched_runtime_native_run(&rt,3)==C3_RUNTIME_REFUSED);
 c3_sched_runtime_native_t before_disarm=rt;
 assert(!c3_sched_runtime_native_disarm(&rt,NULL,NULL));
 assert(!memcmp(&rt,&before_disarm,sizeof rt));
}
static void program_guard_tests(void)
{
 for(unsigned slot=0;slot<16;slot++)for(unsigned id=0;id<10;id++) {
  c3_sched_program_capture_image_t before={0},after;uint8_t d[32]={0};
  put(d,0x40001234);put(d+4,0x0abcd123);put(d+8,133);put(d+16,0x34567890);d[24]=(uint8_t)id;
  before.software.raw[256]=(uint8_t)slot;before.software.raw[257]=(uint8_t)slot;after=before;
  uint8_t *q=after.software.raw+16*slot;put(q,get(d+4));put(q+4,get(d));put(q+8,get(d+16));q[12]=1;
  after.software.raw[257]=(uint8_t)((slot+1)&15);after.software.raw[258]=1;
  uint8_t *h=after.hardware+16*slot;uint16_t hw[]={0,(uint16_t)get(d+4),(uint16_t)(get(d+4)>>16),624-133,(uint16_t)((0x400+90*id)>>1)};
  for(unsigned i=0;i<5;i++){h[2*i]=(uint8_t)hw[i];h[2*i+1]=(uint8_t)(hw[i]>>8);}
  assert(c3_sched_program_guard_publication(d,&before,&after));
  for(unsigned i=2;i<10;i++){h[i]^=1;assert(!c3_sched_program_guard_publication(d,&before,&after));h[i]^=1;}
  q[8]^=1;assert(!c3_sched_program_guard_publication(d,&before,&after));q[8]^=1;
  d[24]^=1;assert(!c3_sched_program_guard_publication(d,&before,&after));
 }
 c3_sched_program_guard_t guard={0},saved=guard;uint32_t target=0xfeedbeef;
 assert(!c3_sched_program_guard_native_bind(&guard,&target)&&target==0xfeedbeef);
 c3_sched_program_guard_t before_release=guard;
 assert(!c3_sched_program_guard_native_release(&guard));
 assert(c3_sched_program_guard_submit(NULL)==C3_SCHED_PUSH_UNBOUND);
 assert(!c3_sched_program_guard_is_target(0x40001540u));
 assert(!memcmp(&guard,&before_release,sizeof guard));
 assert(!c3_sched_program_guard_native_target(&target)&&target==0xfeedbeef);
 assert(!memcmp(&guard,&saved,sizeof guard));
 uintptr_t backing=0x1234;
 assert(!c3_sched_program_guard_native_source(&guard,NULL,false,NULL,&backing)&&backing==0x1234);
}
typedef struct {
 fixture_t x;c3_sched_aux_publication_t publication;c3_sched_aux_driver_t driver;
 c3_sched_aux_image_t image;uint8_t alarm[28],plan[28];unsigned mode,reads,writes;
} aux_fixture_t;
static bool aux_read(void *context,c3_sched_aux_image_t *out,c3_sched_aux_source_t *nodes,unsigned cap,unsigned *count)
{
 aux_fixture_t *f=context;f->reads++;if(f->mode==1)return false;
 assert(cap==C3_SCHED_AUX_NODES);*out=f->image;unsigned n=0;
 for(unsigned i=0;i<f->x.e.alarms.count;i++) {
  nodes[n]=(c3_sched_aux_source_t){.kind=C3_AUX_ALARM,.id=f->x.e.alarms.pending[i].id,.cookie=0x8000};memcpy(nodes[n].raw,f->alarm,28);n++;
 }
 for(unsigned i=0;i<f->x.e.plans.count;i++) {
  nodes[n]=(c3_sched_aux_source_t){.kind=C3_AUX_PLAN,.id=f->x.e.plans.nodes[i].id,.cookie=0x9000};memcpy(nodes[n].raw,f->plan,28);n++;
 }
 if(f->mode==4&&f->writes)out->params[6]^=1;
 *count=n;return true;
}
static bool aux_write(void *context,const c3_sched_aux_plan_t *p)
{
 aux_fixture_t *f=context;f->writes++;assert(c3_sched_aux_valid(&f->x.e,p));if(f->mode==2)return false;
 for(unsigned i=0;i<p->count;i++)memcpy(p->nodes[i].source.kind==C3_AUX_ALARM?f->alarm:f->plan,p->nodes[i].after,p->nodes[i].source.kind==C3_AUX_ALARM?12:28);
 f->image=p->after;return f->mode!=3;
}
static void aux_init(aux_fixture_t *f)
{
 memset(f,0,sizeof *f);init(&f->x,C3_SCHED_ACL);
 put(f->image.slice+4,UINT32_MAX);f->image.slice[92]=0x10;f->image.slice[93]=0x27;
 f->image.slice[1]=0x55;f->image.slice[94]=0xcd;f->image.slice[95]=0xab;
 f->image.params[6]=0xde;f->image.params[7]=0xad;
 assert(c3_sched_aux_import_empty(&f->x.e,&f->image));
 assert(c3_sched_aux_init(&f->publication,&f->x.e,&f->image));
 f->driver=(c3_sched_aux_driver_t){f,aux_read,aux_write};
}
static void aux_seed(aux_fixture_t *f)
{
 uint32_t id;bool rearm;
 assert(c3_sched_alarm_set(&f->x.e.alarms,0x8000,40,0x40003000,0,0,&id,&rearm));
 put(f->alarm+4,39);put(f->alarm+8,0x40003000);
 c3_sched_plan_prefix_t p={.period=24,.offset=3,.opaque12=321,.opaque16=123,.tag_raw=0x55,.priority_raw=4,.callback_raw=0x40002000};
 assert(c3_sched_plan_append(&f->x.e.plans,0x9000,&p,&id));
 put(f->plan+4,24);put(f->plan+8,3);put(f->plan+12,321);put(f->plan+16,123);f->plan[20]=0x55;f->plan[22]=4;put(f->plan+24,0x40002000);
}
static void aux_tests(void)
{
 {
  aux_fixture_t f;aux_init(&f);aux_seed(&f);
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  assert(get(f.image.alarm)==0x8000&&get(f.image.alarm+4)==0x8000&&get(f.image.plan)==0x9000&&get(f.alarm+4)==40);
  assert(f.image.params[6]==0xde&&f.image.params[7]==0xad&&f.image.slice[1]==0x55&&f.image.slice[94]==0xcd);
  c3_sched_aux_plan_t plan=f.publication.plan;plan.nodes[0].after[8]^=2;assert(!c3_sched_aux_valid(&f.x.e,&plan));
  plan=f.publication.plan;plan.after.plan[0]^=1;assert(!c3_sched_aux_valid(&f.x.e,&plan));
  plan=f.publication.plan;plan.after.params[6]^=1;assert(!c3_sched_aux_valid(&f.x.e,&plan));
  plan=f.publication.plan;plan.after.slice[94]^=1;assert(!c3_sched_aux_valid(&f.x.e,&plan));
  assert(c3_sched_plan_wrap(&f.x.e.plans));f.x.e.plans.time_msb=true;f.publication.conflict=0x9000;
  c3_sched_slice_result_t result;
  assert(c3_sched_slice_foreground_add(&f.x.e.slices,2,123,&result));
  assert(c3_sched_slice_periodic_add(&f.x.e.slices,3,1,16,1250,&result));
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  assert(get(f.plan+8)==f.x.e.plans.nodes[0].value.offset&&f.image.msb==1&&f.image.conflict==0x9000);
  assert(get(f.image.params)==123&&get(f.image.slice+8)==2);
  c3_sched_alarm_node_t callback;assert(c3_sched_alarm_take(&f.x.e.alarms,40,&callback));
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));assert(!get(f.image.alarm));
  assert(c3_sched_alarm_complete(&f.x.e.alarms,f.x.e.alarms.generation,callback.id));
  bool removed;assert(c3_sched_plan_remove(&f.x.e.plans,f.x.e.plans.generation,0x9000,&removed)&&removed);
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));assert(!get(f.image.plan)&&f.image.conflict==0x9000);
  c3_sched_aux_plan_t opaque=f.publication.plan;opaque.after.conflict=0x9100;assert(!c3_sched_aux_valid(&f.x.e,&opaque));
  f.publication.conflict=0;
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));assert(!get(f.image.plan)&&!f.image.conflict);
  /* Pinned r_lld_scan_try_sched_eco temporary scan_evt_dur (0x09c4 LE) in params[4..5]. */
  f.image.params[4]=0xc4u;f.image.params[5]=0x09u;
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.image.params[4]==0xc4u&&f.image.params[5]==0x09u);
  assert(c3_sched_slice_background(&f.x.e.slices,0,false,&result));
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
 }
 {
  aux_fixture_t f;aux_init(&f);aux_seed(&f);
  assert(c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  f.image.params[4]=0xc5u;f.image.params[5]=0x09u;
  assert(!c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault&&!f.publication.busy);
 }
 for(unsigned mode=1;mode<=5;mode++) {
  aux_fixture_t f;aux_init(&f);aux_seed(&f);f.mode=mode;
  if(mode==5)f.image.slice[4]^=1;
  assert(!c3_sched_aux_sync(&f.publication,&f.x.e,&f.driver));
  assert(f.publication.uncertain&&f.x.e.fault&&!f.publication.busy);
  assert(f.x.e.alarms.count==1&&f.x.e.plans.count==1);
  if(mode==1||mode==5)assert(!f.writes);
 }
 c3_sched_aux_native_t native={0};c3_sched_aux_driver_t driver={0},saved=driver;
 assert(!c3_sched_aux_native_bind(&native,&driver)&&!memcmp(&driver,&saved,sizeof driver));
}
typedef struct {
 fixture_t x;c3_sched_remove_service_t service;c3_sched_remove_driver_t driver;
 c3_sched_timer_service_t timer;c3_iso_timer_target_t target,confirmed;
 unsigned pubs,guards,rearms,sets,reads,fail_pub,fail_guard;bool fail_set,fail_read,mutate,reenter;
} remove_fixture_t;
static bool remove_guard(void *p){remove_fixture_t *f=p;return ++f->guards!=f->fail_guard;}
static bool remove_publish(void *p)
{remove_fixture_t *f=p;f->pubs++;if(f->mutate&&f->pubs==2)f->x.e.bridge.calendar.revision++;return f->pubs!=f->fail_pub;}
static bool remove_now(void *p,uint32_t *c,uint32_t *fine)
{(void)p;*c=0;*fine=0;return true;}
static bool remove_set(void *p,c3_iso_timer_target_t t)
{remove_fixture_t *f=p;f->sets++;f->target=t;return !f->fail_set;}
static bool remove_read(void *p,c3_sched_timer_readback_t *r)
{
 remove_fixture_t *f=p;f->reads++;if(f->fail_read)return false;
 *r=(c3_sched_timer_readback_t){.complete=true,.stable=true,.sleep_coarse=f->target.coarse,
  .control=f->target.coarse==UINT32_MAX?0:0x800,.coarse=f->target.coarse,.fine_raw=624-f->target.fine};return true;
}
static bool remove_rearm(void *p)
{
 remove_fixture_t *f=p;f->rearms++;
 if(f->reenter){uint32_t out=55;assert(c3_sched_remove_service_run(&f->service,0,0,&out)==C3_REMOVE_SERVICE_FAULT&&out==55);return false;}
 return c3_sched_timer_service_apply(&f->x.e.bridge,&f->x.e.hus_owner,f->x.e.hus_owner.epoch,2,
  &f->x.e.hus_command,&f->timer,&f->confirmed)==C3_TIMER_COMMAND_CONFIRMED;
}
static void remove_init(remove_fixture_t *f,unsigned count)
{
 memset(f,0,sizeof *f);init(&f->x,C3_SCHED_ACL);
 f->driver=(c3_sched_remove_driver_t){f,remove_guard,remove_publish,remove_rearm};
 f->timer=(c3_sched_timer_service_t){f,remove_now,remove_set,remove_read};
 assert(c3_sched_remove_service_init(&f->service,&f->x.e,&f->driver));
 for(unsigned i=0;i<count;i++){c3_sched_key_t k;put(f->x.raw+4,16+16*i);assert(c3_sched_engine_admit(&f->x.e,C3_SCHED_ACL,1+i,f->x.raw,36,0,0,2,&k));}
}
static void remove_service_tests(void)
{
 c3_sched_remove_native_t native={0},old=native;uint32_t target=0xaabbccdd;
 assert(!c3_sched_remove_native_target(&target)&&target==0xaabbccdd);
 assert(!c3_sched_arb_timer_native_target(&target)&&target==0xaabbccdd);
 assert(!c3_sched_remove_native_bind(&native,&target)&&target==0xaabbccdd&&!memcmp(&native,&old,sizeof old));
 uint32_t raw=0xabc;remove_fixture_t f;
 remove_init(&f,2);
 assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0);
 assert(f.service.receipt.place==C3_SCHED_REMOVE_PENDING&&f.rearms==1&&f.sets==1&&f.reads==1&&f.target.coarse==30);
 assert(c3_sched_remove_service_run(&f.service,2,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0);
 assert(f.target.coarse==UINT32_MAX&&f.target.fine==0&&f.rearms==2&&!f.x.e.bridge.calendar.count);
 remove_init(&f,2);
 assert(c3_sched_remove_service_run(&f.service,2,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0&&!f.rearms);
 assert(c3_sched_remove_service_run(&f.service,999,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==2);
 assert(c3_sched_remove_service_run(&f.service,999,0x100,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0);
 assert(c3_sched_remove_service_run(&f.service,0,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0);
 remove_init(&f,1);f.x.c=14;f.x.mode=2;
 assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
 c3_sched_program_lease_t lease=f.x.e.programmer.slots[0];assert(lease.used);
 assert(c3_sched_remove_service_run(&f.service,1,UINT32_MAX,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0);
 assert(f.service.receipt.place==C3_SCHED_REMOVE_ACTIVE&&!f.rearms&&!memcmp(&lease,&f.x.e.programmer.slots[0],sizeof lease));
 remove_init(&f,1);f.x.c=14;f.x.mode=13;f.x.remove_service=&f.service;
 assert(c3_sched_engine_event_step(&f.x.e,&f.x.driver,2)==C3_ENGINE_STARTED);
 assert(f.service.receipt.place==C3_SCHED_REMOVE_ACTIVE&&f.x.e.programmer.slots[0].used&&!f.rearms&&c3_sched_engine_valid(&f.x.e));
 remove_init(&f,1);c3_sched_key_t k=f.x.e.records[0].admission.key;assert(c3_sched_engine_cancel(&f.x.e,k));
 assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_DONE&&raw==0&&f.service.receipt.place==C3_SCHED_REMOVE_DEFERRED&&!f.rearms);
 for(unsigned i=1;i<=2;i++) {
  remove_init(&f,1);f.fail_pub=i;raw=0xabc;
  assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_FAULT&&raw==0xabc);
  assert(f.service.uncertain&&f.x.e.fault&&f.x.e.hs_owner.uncertain&&f.x.e.hus_owner.uncertain&&!f.rearms);
  assert(f.x.e.bridge.calendar.count==(i==1?1:0));
  assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_REFUSED);
 }
 for(unsigned i=1;i<=4;i++) {
  remove_init(&f,1);f.fail_guard=i;raw=0xabc;
  assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_FAULT&&raw==0xabc&&f.service.uncertain);
 }
 for(unsigned i=0;i<2;i++) {
  remove_init(&f,1);f.fail_set=i==0;f.fail_read=i==1;raw=0xabc;
  assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_FAULT&&raw==0xabc);
  assert(f.x.e.hus_command.uncertain&&f.sets==1&&f.service.uncertain);
 }
 remove_init(&f,1);f.reenter=true;raw=0xabc;
 assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_FAULT&&raw==0xabc&&!f.service.completed);
 remove_init(&f,1);f.mutate=true;
 assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_FAULT&&!f.rearms);
 remove_init(&f,1);raw=0xabc;f.service.completed=UINT32_MAX;
 assert(c3_sched_remove_service_run(&f.service,1,0,&raw)==C3_REMOVE_SERVICE_REFUSED&&raw==0xabc&&!f.pubs);
 remove_init(&f,1);
 assert(c3_sched_remove_service_run(&f.service,1,0,(void *)&f.service)==C3_REMOVE_SERVICE_REFUSED&&!f.pubs);
 assert(c3_sched_remove_service_run(&f.service,1,0,(void *)&f.x.e)==C3_REMOVE_SERVICE_REFUSED&&!f.pubs);
#if UINTPTR_MAX>UINT32_MAX
 assert(c3_sched_remove_service_run(&f.service,(uintptr_t)UINT32_MAX+1,0,&raw)==C3_REMOVE_SERVICE_REFUSED&&!f.pubs);
 assert(c3_sched_remove_service_run(&f.service,1,(uintptr_t)UINT32_MAX+1,&raw)==C3_REMOVE_SERVICE_REFUSED&&!f.pubs);
#endif
}

typedef struct {
 remove_fixture_t base;c3_sched_insert_service_t service;c3_sched_insert_driver_t driver;
 c3_sched_arb_hook_t hook;uint8_t candidate[36];uintptr_t cookie;c3_sched_family_t family;
 char trace[32];unsigned trace_count,writes,sw;bool fail_now,fail_write,fail_sw,reenter;
} insert_fixture_t;
static void insert_trace(insert_fixture_t *f,char c)
{assert(f->trace_count<sizeof f->trace);f->trace[f->trace_count++]=c;}
static bool insert_guard(void *p){insert_fixture_t *f=p;return remove_guard(&f->base);}
static bool insert_publish(void *p)
{insert_fixture_t *f=p;insert_trace(f,'P');return remove_publish(&f->base);}
static bool insert_now(void *p,uint32_t *c,uint32_t *fine)
{insert_fixture_t *f=p;*c=f->base.x.c;*fine=0;return !f->fail_now;}
static bool insert_write(void *p,uintptr_t cookie,const uint8_t before[36],const uint8_t after[36])
{
 insert_fixture_t *f=p;assert(cookie==f->cookie&&!memcmp(before,f->candidate,36));
 for(unsigned i=0;i<36;i++)if(i<4||i>=8)assert(before[i]==after[i]);
 insert_trace(f,'W');f->writes++;memcpy(f->candidate,after,36);return !f->fail_write;
}
static bool insert_rearm(void *p)
{insert_fixture_t *f=p;insert_trace(f,'T');return remove_rearm(&f->base);}
static bool insert_sw(void *p)
{
 insert_fixture_t *f=p;insert_trace(f,'S');f->sw++;
 if(f->reenter){uint32_t out=55;assert(c3_sched_insert_service_run(&f->service,C3_SCHED_ACL,f->cookie,f->candidate,36,&f->hook,&out)==C3_INSERT_SERVICE_FAULT&&out==55);}
 return !f->fail_sw;
}
static void insert_init(insert_fixture_t *f)
{
 memset(f,0,sizeof *f);remove_init(&f->base,0);f->base.x.c=0;f->cookie=0x9000;f->family=C3_SCHED_ACL;
 memcpy(f->candidate,f->base.x.raw,36);put(f->candidate+12,1000);
 f->hook=(c3_sched_arb_hook_t){.profile=C3_ARB_PROFILE_ROM_REV3,.verified=true};
 f->driver=(c3_sched_insert_driver_t){f,insert_guard,insert_now,insert_publish,insert_write,insert_rearm,insert_sw};
 assert(c3_sched_insert_service_init(&f->service,&f->base.x.e,&f->driver,2));
}
static void insert_victim(insert_fixture_t *f,unsigned mode)
{
 uint8_t raw[36];memcpy(raw,f->candidate,36);put(raw+4,32);raw[22]=1;raw[21]=(uint8_t)(mode<<6);raw[20]=0x21;
 c3_sched_key_t k;assert(c3_sched_engine_admit(&f->base.x.e,C3_SCHED_SCAN,0x8000,raw,36,0,0,2,&k));
 put(f->candidate+4,32);f->candidate[22]=10;
}
static bool insert_nested(void *p)
{
 insert_fixture_t *f=p;uint32_t out=99;
 c3_sched_insert_service_result_t rc=c3_sched_insert_service_run(&f->service,f->family,f->cookie,f->candidate,36,&f->hook,&out);
 if(rc!=C3_INSERT_SERVICE_DONE||out)fprintf(stderr,"nested insert rc=%d out=%u trace=%s start=%d alarm=%d frame=%d retry=%u\n",rc,out,f->trace,f->base.x.e.bridge.calendar.start_callback_pending,f->base.x.e.alarms.callback_live,f->base.x.e.frame.live,f->service.retry.count);
 return rc==C3_INSERT_SERVICE_DONE&&out==0;
}
static void insert_service_tests(void)
{
 c3_sched_insert_native_t native={0},old=native;uint32_t target=0xaabbccdd;
 assert(!c3_sched_insert_native_target(&target)&&target==0xaabbccdd);
 assert(!c3_sched_conflict_native_target(&target)&&target==0xaabbccdd);
 assert(!c3_sched_retry_native_target(&target)&&target==0xaabbccdd);
 assert(!c3_sched_insert_native_bind(&native,&target)&&target==0xaabbccdd&&!memcmp(&native,&old,sizeof old));
 insert_fixture_t f;uint32_t out=99;
 insert_init(&f);
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.service.admitted.id&&f.base.x.e.bridge.calendar.count==1&&!strcmp(f.trace,"PPT")&&!f.writes);
 insert_init(&f);put(f.candidate+4,0);
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==1);
 assert(!f.service.admitted.id&&!f.base.x.e.bridge.calendar.count&&!strcmp(f.trace,"P"));
 insert_init(&f);put(f.candidate+4,0);put(f.candidate+12,0);f.candidate[21]=0x80;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==1);
 assert(get(f.candidate+4)==4&&f.writes==1&&!strcmp(f.trace,"PW")&&!f.base.x.e.bridge.calendar.count);
 insert_init(&f);put(f.candidate+4,0);f.candidate[21]=0x40;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(get(f.candidate+4)==4&&!strcmp(f.trace,"PWPT"));
 for(unsigned mode=0;mode<=1;mode++) {
  insert_init(&f);insert_victim(&f,mode);
  assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
  assert(f.service.translated.policy.displaced_mask==1&&f.service.retry.count==1);
  assert(f.base.x.e.bridge.calendar.count==(mode?2:1)&&f.base.x.e.bridge.calendar.cancel_count==(mode?0:1));
  assert(!strcmp(f.trace,mode?"PPTP":"PPTPS")&&f.sw==(mode?0:1));
 }
 insert_init(&f);put(f.candidate+12,33);insert_victim(&f,2);
 assert(insert_nested(&f)&&f.sw==1&&f.service.retry.count==1&&!f.service.retry.reinserted);
 assert(f.base.x.e.bridge.calendar.cancel_count==1&&f.base.x.e.records[0].current.start_hus/625==34);
 assert(f.base.x.e.records[0].retry_options==0x8011&&f.base.x.e.records[0].current.priority==2);
 assert(f.base.x.e.records[0].admission.submitted.timing.start_hus/625==32&&!strcmp(f.trace,"PPTPS"));
 insert_init(&f);insert_victim(&f,1);
 {c3_sched_key_t old=f.base.x.e.records[0].admission.key;assert(c3_sched_engine_cancel(&f.base.x.e,old));}
 put(f.candidate+4,16);
 assert(insert_nested(&f)&&f.service.retry.count==0&&f.sw==0&&f.base.x.e.bridge.calendar.cancel_count==1);
 assert(f.base.x.e.records[0].retry_options==0x4021);
 for(unsigned stage=1;stage<=3;stage++) {
  insert_init(&f);insert_victim(&f,0);f.base.fail_pub=stage;out=99;
  assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99);
  assert(f.service.uncertain&&f.base.x.e.fault&&!f.service.completed&&!f.sw);
  assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_REFUSED);
 }
 insert_init(&f);f.fail_now=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99);
 insert_init(&f);put(f.candidate+4,0);f.candidate[21]=0x40;f.fail_write=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99);
 assert(f.service.admitted.id&&f.base.x.e.bridge.calendar.count==1&&get(f.candidate+4)==4);
 insert_init(&f);f.base.fail_set=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99&&f.base.x.e.hus_command.uncertain);
 insert_init(&f);insert_victim(&f,0);f.fail_sw=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99&&f.base.x.e.bridge.calendar.cancel_count==1);
 insert_init(&f);insert_victim(&f,0);f.reenter=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99);
 insert_init(&f);f.hook.verified=false;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_REFUSED&&out==99&&!f.base.guards);
 insert_init(&f);f.base.x.e.dispatch_busy=true;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE); /* no retry needed */
 insert_init(&f);insert_victim(&f,0);f.base.x.e.dispatch_busy=true;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99); /* unknown callback scope */
 insert_init(&f);
 {c3_sched_key_t old;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ACL,1,f.base.x.raw,36,0,0,2,&old));
  assert(c3_sched_engine_cancel(&f.base.x.e,old));}
 put(f.candidate+4,32);f.base.x.nested_insert=insert_nested;f.base.x.nested_context=&f;
 assert(c3_sched_engine_cancel_step(&f.base.x.e,&f.base.x.driver)==C3_ENGINE_CANCELED);
 assert(f.base.rearms==1&&f.base.x.e.cancellations==1&&!f.base.x.e.bridge.calendar.dispatch_open&&c3_sched_engine_valid(&f.base.x.e));
 /* Cancel callback rescheduling the same cookie via insert_service overlapping a retryable pending SCAN. */
 insert_init(&f);insert_victim(&f,1);f.cookie=0x7001;f.family=C3_SCHED_ADV;
 {c3_sched_key_t adv;uint8_t adv_raw[36];memcpy(adv_raw,f.base.x.raw,36);put(adv_raw+4,16);
  assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ADV,f.cookie,adv_raw,36,0,0,2,&adv));
  assert(c3_sched_engine_cancel(&f.base.x.e,adv));}
 put(f.candidate+4,32);f.candidate[22]=10;
 f.base.x.nested_insert=insert_nested;f.base.x.nested_context=&f;
 assert(c3_sched_engine_cancel_step(&f.base.x.e,&f.base.x.driver)==C3_ENGINE_CANCELED);
 assert(!f.base.x.e.fault&&!f.service.uncertain&&!f.base.x.e.bridge.calendar.dispatch_open);
 assert(f.base.x.e.bridge.calendar.count==2&&f.service.retry.reinserted==1u&&c3_sched_engine_valid(&f.base.x.e));
 insert_init(&f);insert_victim(&f,0);
 {c3_sched_key_t active;uint8_t raw[36];memcpy(raw,f.base.x.raw,36);
  assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ACL,1,raw,36,0,0,2,&active));}
 f.base.x.c=14;f.base.x.mode=2;f.base.x.nested_insert=insert_nested;f.base.x.nested_context=&f;
 assert(c3_sched_engine_event_step(&f.base.x.e,&f.base.x.driver,2)==C3_ENGINE_STARTED);
 assert(f.sw==1&&f.base.x.e.programmer.slots[0].used&&c3_sched_engine_valid(&f.base.x.e));
 insert_init(&f);insert_victim(&f,0);
 {uint32_t alarm;bool rearm;assert(c3_sched_alarm_set(&f.base.x.e.alarms,1,8,0x40001000,0,0,&alarm,&rearm));}
 f.base.x.c=8;f.base.x.nested_insert=insert_nested;f.base.x.nested_context=&f;
 assert(c3_sched_engine_alarm_step(&f.base.x.e,&f.base.x.driver)==C3_ENGINE_ALARM_CALLED);
 assert(f.sw==1&&f.base.x.e.alarm_calls==1&&c3_sched_engine_valid(&f.base.x.e));
 insert_init(&f);insert_victim(&f,0);
 {c3_sched_key_t active;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ACL,1,f.base.x.raw,36,0,0,2,&active));}
 f.base.x.c=14;f.base.x.mode=2;
 assert(c3_sched_engine_event_step(&f.base.x.e,&f.base.x.driver,2)==C3_ENGINE_STARTED);
 {c3_sched_program_lease_t held=f.base.x.e.programmer.slots[0];c3_sched_frame_ticket_t ticket;c3_sched_remove_result_t removed;
  assert(c3_sched_engine_frame_begin(&f.base.x.e,0,held,4,&f.base.x.hardware,true,&ticket));
  assert(c3_sched_engine_remove(&f.base.x.e,1,1,&removed));f.cookie=1;
  assert(insert_nested(&f)&&f.sw==1&&f.base.x.e.frame.successor&&!memcmp(&held,&f.base.x.e.programmer.slots[0],sizeof held));
  assert(!c3_sched_engine_admission_identity(&f.base.x.e,C3_SCHED_ACL,1));
  assert(c3_sched_engine_frame_end(&f.base.x.e,ticket,&f.base.x.hardware,true));}
 insert_init(&f);
 {c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ACL,f.cookie,f.base.x.raw,36,0,0,2,&k));}
 put(f.candidate+4,0);f.candidate[21]=0x80;put(f.candidate+12,0);out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_REFUSED&&out==99&&!f.writes&&!f.base.guards);
 insert_init(&f);
 for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++) {uint8_t raw[36];memcpy(raw,f.base.x.raw,36);put(raw+4,32+16*i);raw[22]=1;c3_sched_key_t k;
  assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_SCAN,100+i,raw,36,0,0,2,&k));}
 put(f.candidate+4,32);f.candidate[22]=10;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_FAULT&&out==99);
 assert(f.base.x.e.bridge.calendar.count==C3_ISO_SCHED_CAPACITY&&f.base.x.e.bridge.calendar.cancel_count==0);
 insert_init(&f);out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,(void *)&f.service)==C3_INSERT_SERVICE_REFUSED);
 assert(c3_sched_insert_service_run(&f.service,(c3_sched_family_t)0,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_REFUSED&&!f.base.guards);
}

static void insert_service_scan_policy_tests(void)
{
 insert_fixture_t f;uint32_t out=99;
 /* 1. Scan admitted cleanly in free airtime */
 insert_init(&f);put(f.candidate+4,32);f.candidate[22]=1;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_SCAN,0x8100,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.service.admitted.id&&f.base.x.e.bridge.calendar.count==1&&!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e));

 /* 2. Higher-priority NO_ASAP scan overlapping pending ADV refuses cleanly (out==1);
  * ASAP scan slides cleanly past ADV without displacing it (out==0). */
 insert_init(&f);
 {uint8_t adv[36];memcpy(adv,f.candidate,36);put(adv+4,32);adv[22]=1;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_ADV,0x7000,adv,36,0,0,2,&k));}
 put(f.candidate+4,32);put(f.candidate+12,100);f.candidate[21]=0x00;f.candidate[22]=255;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_SCAN,0x8101,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==1);
 assert(!f.base.x.e.fault&&f.base.x.e.bridge.calendar.count==1&&f.base.x.e.records[0].admission.producer_cookie==0x7000);
 assert(get(f.candidate+4)==32&&!f.writes&&!strcmp(f.trace,"P"));

 put(f.candidate+4,32);put(f.candidate+12,100);f.candidate[21]=0x40;f.candidate[22]=255;out=99;
 f.cookie=0x8101;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_SCAN,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(!f.base.x.e.fault&&f.base.x.e.bridge.calendar.count==2&&f.service.translated.policy.displaced_mask==0);
 assert(f.base.x.e.records[0].admission.producer_cookie==0x7000&&get(f.candidate+4)>32);

 /* 3. Deadline ACL event reclaims conflicting higher-priority pending scan */
 insert_init(&f);
 {uint8_t scan[36];memcpy(scan,f.candidate,36);put(scan+4,32);scan[22]=255;scan[21]=0;scan[20]=0x21;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_SCAN,0x8102,scan,36,0,0,2,&k));}
 put(f.candidate+4,32);f.candidate[22]=5;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.service.translated.policy.displaced_mask==1u&&f.service.retry.count==1u&&f.sw==1u);
 assert(f.base.x.e.bridge.calendar.count==1&&f.base.x.e.bridge.calendar.cancel_count==1);
 assert(!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e));

 /* 4. Deadline ACL event overlapping active (event_live) scan refuses cleanly without faulting */
 insert_init(&f);
 {uint8_t scan[36];memcpy(scan,f.candidate,36);put(scan+4,16);scan[22]=1;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_SCAN,0x8103,scan,36,0,0,2,&k));}
 f.base.x.c=14;f.base.x.mode=2;
 assert(c3_sched_engine_event_step(&f.base.x.e,&f.base.x.driver,2)==C3_ENGINE_STARTED);
 assert(f.base.x.e.bridge.calendar.event_live);
 put(f.candidate+4,16);put(f.candidate+12,100);f.candidate[22]=255;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==1);
 assert(!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e)&&!f.writes);
}

static void insert_service_bis_coex_tests(void)
{
 insert_fixture_t f;uint32_t out=99;
 /* 1. Concurrent ACL + BIS + BIG_CONTROL in non-overlapping windows all admit cleanly */
 insert_init(&f);
 put(f.candidate+4,16);f.candidate[22]=5;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_ACL,0x9100,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 put(f.candidate+4,32);f.candidate[22]=8;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_BIS,0x9101,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 put(f.candidate+4,48);f.candidate[22]=9;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_BIG_CONTROL,0x9102,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.base.x.e.bridge.calendar.count==3&&!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e));

 /* 2. Incoming BIS reclaims conflicting higher-priority pending scan */
 insert_init(&f);
 {uint8_t scan[36];memcpy(scan,f.candidate,36);put(scan+4,32);scan[22]=255;scan[21]=0;scan[20]=0x21;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_SCAN,0x9103,scan,36,0,0,2,&k));}
 put(f.candidate+4,32);f.candidate[22]=4;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_BIS,0x9104,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.service.translated.policy.displaced_mask==1u&&f.service.retry.count==1u&&f.sw==1u);
 assert(f.base.x.e.bridge.calendar.count==1&&f.base.x.e.bridge.calendar.cancel_count==1);
 assert(!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e));

 /* 3. Incoming BIG_CONTROL reclaims conflicting higher-priority pending scan */
 insert_init(&f);
 {uint8_t scan[36];memcpy(scan,f.candidate,36);put(scan+4,32);scan[22]=255;scan[21]=0;scan[20]=0x21;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_SCAN,0x9105,scan,36,0,0,2,&k));}
 put(f.candidate+4,32);f.candidate[22]=4;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_BIG_CONTROL,0x9106,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(f.service.translated.policy.displaced_mask==1u&&f.service.retry.count==1u&&f.sw==1u);
 assert(f.base.x.e.bridge.calendar.count==1&&f.base.x.e.bridge.calendar.cancel_count==1);
 assert(!f.base.x.e.fault&&c3_sched_engine_valid(&f.base.x.e));

 /* 4. Higher-priority NO_ASAP scan overlapping pending BIS refuses cleanly without faulting;
  * ASAP scan slides cleanly past pending BIS without displacing it. */
 insert_init(&f);
 {uint8_t bis[36];memcpy(bis,f.candidate,36);put(bis+4,32);bis[22]=1;
  c3_sched_key_t k;assert(c3_sched_engine_admit(&f.base.x.e,C3_SCHED_BIS,0x9107,bis,36,0,0,2,&k));}
 put(f.candidate+4,32);put(f.candidate+12,100);f.candidate[21]=0x00;f.candidate[22]=255;out=99;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_SCAN,0x9108,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==1);
 assert(!f.base.x.e.fault&&f.base.x.e.bridge.calendar.count==1&&f.base.x.e.records[0].admission.producer_cookie==0x9107);
 assert(get(f.candidate+4)==32&&!f.writes&&!strcmp(f.trace,"P"));

 put(f.candidate+4,32);put(f.candidate+12,100);f.candidate[21]=0x40;f.candidate[22]=255;out=99;
 f.cookie=0x9108;
 assert(c3_sched_insert_service_run(&f.service,C3_SCHED_SCAN,f.cookie,f.candidate,36,&f.hook,&out)==C3_INSERT_SERVICE_DONE&&out==0);
 assert(!f.base.x.e.fault&&f.base.x.e.bridge.calendar.count==2&&f.service.translated.policy.displaced_mask==0);
 assert(f.base.x.e.records[0].admission.producer_cookie==0x9107&&get(f.candidate+4)>32);
}

int main(void)
{
 insert_service_tests();
 insert_service_scan_policy_tests();
 insert_service_bis_coex_tests();
 remove_service_tests();
 frame_successor();
 frame_driver_tests();
 finish_tests();
 publication_tests();
 program_guard_tests();
 aux_tests();

 {
  fixture_t x;init(&x,C3_SCHED_ACL);c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,0x3000,x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_cancel(&x.e,k));
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
 }

 for(unsigned family=C3_SCHED_ADV;family<=C3_SCHED_PRIVACY;family++) {
  fixture_t x;init(&x,(c3_sched_family_t)family);c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,0x3000,x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(x.calls==1&&x.e.starts==1&&!x.e.bridge.calendar.event_live&&c3_sched_engine_valid(&x.e));
 }
 for(unsigned mode=1;mode<=2;mode++) {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=mode;c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(!c3_sched_programmer_empty(&x.e.programmer));
  c3_sched_program_snapshot_t before=x.hardware,after=x.hardware;
  after.raw[12]=0;after.raw[256]=1;after.raw[258]=0;
  assert(c3_sched_engine_pop_observed(&x.e,&before,&after,true));x.hardware=after;
  if(mode==2){assert(x.e.bridge.calendar.event_live);c3_sched_remove_result_t r;assert(c3_sched_engine_remove(&x.e,1,1,&r));}
  assert(c3_sched_programmer_empty(&x.e.programmer)&&!x.e.bridge.calendar.event_live&&c3_sched_engine_valid(&x.e));
 }
 for(unsigned step=0;step<4;step++) {
  unsigned mode=step==3?8:step+3;
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=mode;c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_FAULT);
  assert(x.e.fault&&x.e.hus_owner.uncertain&&x.e.hs_owner.uncertain&&x.e.bridge.calendar.event_live);
  assert(!c3_sched_engine_admit(&x.e,x.family,2,x.raw,36,0,0,2,&k));
  unsigned calls=x.calls;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_FAULT&&x.calls==calls);
 }
 {
  fixture_t x;init(&x,C3_SCHED_PRIVACY);x.mode=6;c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&k));assert(c3_sched_engine_cancel(&x.e,k));
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(x.successor.id!=k.id&&x.e.bridge.calendar.count==1&&c3_sched_engine_valid(&x.e));
 }
 {
  fixture_t x;init(&x,C3_SCHED_PRIVACY);x.mode=7;x.c=100;uint32_t id;bool rearm;
  assert(c3_sched_alarm_set(&x.e.alarms,32,100,0x40001234,0,0,&id,&rearm));
  assert(c3_sched_engine_alarm_step(&x.e,&x.driver)==C3_ENGINE_ALARM_CALLED);
  assert(x.e.alarms.count==1&&x.e.alarms.pending[0].id!=id&&!x.e.alarms.callback_live);
 }
 {
  fixture_t x;init(&x,C3_SCHED_SCAN);c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&k));
  x.c=0;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_WAIT);
  x.c=20;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_LATE);
  x.mode=0;assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_IDLE);
 }
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t k;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&k));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  /* Native end skips invalid holes. Synthetic remapping models an independently
   * observed sparse queue; it does not claim native invalidation is installed. */
  x.e.programmer.slots[2]=x.e.programmer.slots[0];
  x.e.programmer.slots[0]=(c3_sched_program_lease_t){0};
  c3_sched_program_snapshot_t before={0},after;
  memcpy(before.raw+32,x.hardware.raw,16);before.raw[256]=2;before.raw[257]=5;before.raw[258]=1;
  after=before;after.raw[44]=0;after.raw[256]=5;after.raw[258]=0;
  assert(!c3_sched_engine_pop_observed(&x.e,&before,&after,false));
  before.raw[32]++;assert(!c3_sched_engine_pop_observed(&x.e,&before,&after,true));before.raw[32]--;
  assert(x.e.programmer.slots[2].used);
  assert(c3_sched_engine_pop_observed(&x.e,&before,&after,true));
  assert(c3_sched_programmer_empty(&x.e.programmer));
  c3_sched_remove_result_t r;assert(c3_sched_engine_remove(&x.e,1,1,&r));
  assert(c3_sched_engine_valid(&x.e));
 }
 {
  fixture_t x;init(&x,C3_SCHED_ACL);c3_sched_key_t deferred,inserted;
  put(x.raw+4,32);x.raw[20]=0x31;x.raw[21]=0x40;
  assert(c3_sched_engine_admit(&x.e,x.family,0x3000,x.raw,36,0,0,2,&deferred));
  assert(c3_sched_engine_cancel(&x.e,deferred));
  c3_sched_native_admission_t original=x.e.records[0].admission;
  x.raw[20]=x.raw[21]=0;x.raw[22]=9;
  assert(c3_sched_engine_admit(&x.e,x.family,0x4000,x.raw,36,0,0,2,&inserted));
  c3_sched_retry_result_t retried;
  assert(c3_sched_engine_retry(&x.e,inserted,C3_SCHED_RETRY_PASS_UNKNOWN,&retried)==C3_SCHED_RETRY_UNSUPPORTED);
  assert(c3_sched_engine_retry(&x.e,inserted,C3_SCHED_RETRY_PASS_ROM_REV3,&retried)==C3_SCHED_RETRY_OK);
  assert(retried.count==1&&retried.reinserted==1&&retried.updates[0].options==0x4021);
  assert(!memcmp(&original,&x.e.records[0].admission,sizeof original));
  assert(x.e.records[0].current.priority==6&&x.e.records[0].current.start_hus!=original.effective.start_hus);
  c3_sched_remove_result_t r;assert(c3_sched_engine_remove(&x.e,0x4000,0,&r)&&r.place==C3_SCHED_REMOVE_PENDING);
  x.c=(uint32_t)(x.e.records[0].current.start_hus/625u)-2;x.f=(uint32_t)(x.e.records[0].current.start_hus%625u);
  put(x.raw+4,(uint32_t)(original.effective.start_hus/625u));
  put(x.raw+8,(uint32_t)(original.effective.start_hus%625u));
  x.raw[22]=original.effective.priority;x.stale_geometry=true;
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_engine_valid(&x.e));
 }
 /* Native tail skip: retain the head lease and normalize producer to head+1. */
 for(unsigned c=0;c<16;c++) {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t first,second;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&first));
  put(x.raw+4,32);assert(c3_sched_engine_admit(&x.e,x.family,2,x.raw,36,0,0,2,&second));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  x.c=30;assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  c3_sched_program_lease_t head=x.e.programmer.slots[0],tail=x.e.programmer.slots[1];
  memset(&x.e.programmer,0,sizeof x.e.programmer);
  unsigned selected=(c+1)&15u;x.e.programmer.slots[c]=head;x.e.programmer.slots[selected]=tail;
  c3_sched_program_snapshot_t before={0},after;
  memcpy(before.raw+c*16u,x.hardware.raw,16);memcpy(before.raw+selected*16u,x.hardware.raw+16,16);
  before.raw[256]=c;before.raw[257]=(c+2)&15u;before.raw[258]=2;
  after=before;after.raw[selected*16u+12]=0;after.raw[257]=(c+1)&15u;after.raw[258]=1;
  assert(!c3_sched_engine_skip_observed(&x.e,&before,&after,selected,0x30,false));
  assert(!c3_sched_engine_skip_observed(&x.e,&before,&after,selected,0x10,true));
  assert(c3_sched_engine_skip_observed(&x.e,&before,&after,selected,0x30,true));
  assert(x.e.programmer.slots[c].used&&!x.e.programmer.slots[selected].used);
  assert(!memcmp(&head,&x.e.programmer.slots[c],sizeof head));
  c3_sched_program_snapshot_t drained=after;drained.raw[c*16u+12]=0;
  drained.raw[256]=(c+1)&15u;drained.raw[258]=0;
  assert(c3_sched_engine_pop_observed(&x.e,&after,&drained,true));
  assert(c3_sched_programmer_empty(&x.e.programmer));
  c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&x.e,2,1,&removed));
  assert(c3_sched_engine_valid(&x.e));
 }
 /* Successive preparations overwrite only the arbiter active reference.
  * Programmer records from earlier callbacks remain independently held. */
 for(unsigned mode_index=0;mode_index<2;mode_index++) {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=mode_index?10:2;c3_sched_key_t keys[3];
  for(unsigned i=0;i<3;i++) {
   put(x.raw+4,16+16*i);
   assert(c3_sched_engine_admit(&x.e,x.family,i+1,x.raw,36,0,0,2,&keys[i]));
  }
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_WAIT);
  assert(x.e.bridge.calendar.active.id==keys[0].id&&!x.e.bridge.retained_count);
  for(unsigned i=1;i<3;i++) {
   x.c=14+16*i;
   assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
   assert(x.e.bridge.calendar.active.id==keys[i].id&&x.e.bridge.retained_count==(mode_index?0:i));
   assert(c3_sched_engine_valid(&x.e));
  }
  c3_sched_remove_result_t r;
  assert(c3_sched_engine_remove(&x.e,3,1,&r)&&r.place==C3_SCHED_REMOVE_ACTIVE);
  if(!mode_index) {
   c3_sched_program_snapshot_t pre=x.hardware,post=x.hardware;
   post.raw[28]=0;post.raw[258]--;
   assert(!c3_sched_engine_pop_observed(&x.e,&pre,&post,true));
   assert(!c3_sched_engine_skip_observed(&x.e,&pre,&post,1,0x28,true));
   assert(!c3_sched_engine_skip_observed(&x.e,&pre,&post,1,0x30,false));
   assert(c3_sched_engine_skip_observed(&x.e,&pre,&post,1,0x30,true));x.hardware=post;
   assert(!x.e.programmer.slots[1].used&&x.e.programmer.slots[0].used&&x.e.programmer.slots[2].used);
   for(unsigned i=0;i<3;i++) {
    if(i==1)continue;
    c3_sched_program_snapshot_t before=x.hardware,after=x.hardware;
    after.raw[16*i+12]=0;after.raw[256]=(uint8_t)(i==0?2:3);after.raw[258]--;
    assert(c3_sched_engine_pop_observed(&x.e,&before,&after,true));x.hardware=after;
    assert(c3_sched_engine_valid(&x.e));
   }
  }
  assert(c3_sched_programmer_empty(&x.e.programmer)&&!x.e.bridge.retained_count);
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)assert(!x.e.records[i].used);
 }
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t keys[3];
  for(unsigned i=0;i<3;i++) {
   put(x.raw+4,16+16*i);
   assert(c3_sched_engine_admit(&x.e,x.family,i+1,x.raw,36,0,0,2,&keys[i]));
  }
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_engine_cancel(&x.e,keys[1]));
  /* Deferred notifications do not block the next native preparation. */
  x.c=46;
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(x.e.bridge.calendar.active.id==keys[2].id&&x.e.bridge.retained_count==1);
  assert(x.e.bridge.calendar.cancel_count==1);
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(x.e.bridge.calendar.active.id==keys[2].id&&x.e.bridge.calendar.programmer_owned);
  assert(x.e.programmer.slots[0].used&&x.e.programmer.slots[1].used&&c3_sched_engine_valid(&x.e));
  c3_sched_remove_result_t removed;assert(c3_sched_engine_remove(&x.e,3,1,&removed));
  for(unsigned i=0;i<2;i++) {
   c3_sched_program_snapshot_t before=x.hardware,after=x.hardware;
   after.raw[16*i+12]=0;after.raw[256]=(uint8_t)(i+1);after.raw[258]--;
   assert(c3_sched_engine_pop_observed(&x.e,&before,&after,true));x.hardware=after;
  }
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)assert(!x.e.records[i].used);
 }
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t active,deferred;
  assert(c3_sched_engine_admit(&x.e,x.family,10,x.raw,36,0,0,2,&active));
  put(x.raw+4,32);
  assert(c3_sched_engine_admit(&x.e,x.family,20,x.raw,36,0,0,2,&deferred));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_engine_cancel(&x.e,deferred));x.mode=6;
  c3_sched_engine_record_t held=x.e.records[0];c3_sched_program_lease_t lease=x.e.programmer.slots[0];
  /* A deferred callback may create its same-cookie successor while another
   * event retains both arbiter and programmer ownership. */
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(x.successor.id!=deferred.id&&x.e.bridge.calendar.active.id==active.id);
  assert(x.e.bridge.calendar.arbiter_owned&&x.e.bridge.calendar.programmer_owned);
  assert(x.e.bridge.calendar.count==1&&!x.e.bridge.calendar.cancel_count&&c3_sched_engine_valid(&x.e));
  assert(!memcmp(&held,&x.e.records[0],sizeof held)&&!memcmp(&lease,&x.e.programmer.slots[0],sizeof lease));
  c3_sched_remove_result_t removed;
  assert(c3_sched_engine_remove(&x.e,20,0,&removed)&&removed.place==C3_SCHED_REMOVE_PENDING);
  assert(c3_sched_engine_remove(&x.e,10,1,&removed)&&removed.place==C3_SCHED_REMOVE_ACTIVE);
  c3_sched_program_snapshot_t before=x.hardware,after=x.hardware;after.raw[12]=0;after.raw[256]=1;after.raw[258]=0;
  assert(c3_sched_engine_pop_observed(&x.e,&before,&after,true));
  for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)assert(!x.e.records[i].used);
 }
 {
  fixture_t x;init(&x,C3_SCHED_ACL);x.mode=2;c3_sched_key_t a,b;
  assert(c3_sched_engine_admit(&x.e,x.family,1,x.raw,36,0,0,2,&a));
  put(x.raw+4,32);assert(c3_sched_engine_admit(&x.e,x.family,2,x.raw,36,0,0,2,&b));
  assert(c3_sched_engine_event_step(&x.e,&x.driver,2)==C3_ENGINE_STARTED);
  assert(c3_sched_engine_cancel(&x.e,b));x.mode=12;
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(!x.e.bridge.calendar.dispatch_open&&x.e.bridge.calendar.cancel_count==1);
  assert(x.e.bridge.calendar.active.id==a.id&&x.e.programmer.slots[0].used);
  x.mode=0;
  assert(c3_sched_engine_cancel_step(&x.e,&x.driver)==C3_ENGINE_CANCELED);
  assert(!x.e.bridge.calendar.cancel_count&&!x.e.bridge.calendar.dispatch_open&&c3_sched_engine_valid(&x.e));
 }
 puts("scheduler engine: PASS (all families, dispatch/reentry, independent pop, cancel/alarm successor, fail-stop receipts)");
}
