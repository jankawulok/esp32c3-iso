#include "c3_sched_acl_source.h"
#include "c3_program_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t v)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
int main(void)
{
 for(unsigned id=0;id<10;id++)for(unsigned fine=0;fine<625;fine++) {
  c3_acl_timing_snapshot_t s={.lifecycle_epoch=256,.captured_coarse=0x12300,.captured_fine=0,
   .scheduled_coarse=0x12345,.scheduled_fine=fine,.duration_hus=2000,.priority=7,.state_raw=1,
   .start_callback=0x400010c0,.cancel_callback=0x40381000,.frame_callback=0x400010cc};
  s.identity=(c3_coex_identity_t){.count=10,.flags=7,.manager=0x3fcb0000,.link_env=0x3fcb1000,
   .record=0x3fcb2000,.link_mask=(uint16_t)(1u<<id),.link_id=id,.record_id=(uint16_t)(0x800u|id)};
  s.identity.states[id]=9;
  uint8_t bytes[157]={0},*node=bytes+1; /* deliberately unaligned copied bytes */
  put(node+4,s.scheduled_coarse);put(node+8,fine);put(node+16,s.duration_hus);node[22]=s.priority;
  put(node+24,s.start_callback);put(node+32,s.cancel_callback);node[142]=id;node[143]=1;
  c3_sched_callback_request_t r={.domain=C3_NATIVE_CALLBACK_START,.key={1,2},
   .target_raw=s.start_callback,.argument_raw=s.identity.link_env};
  assert(c3_sched_acl_source_matches(&s,256,&r,node,156));
  r.domain=C3_NATIVE_CALLBACK_CANCEL;r.target_raw=s.cancel_callback;
  assert(c3_sched_acl_source_matches(&s,256,&r,node,156));
  if(fine==0) {
   for(unsigned n=0;n<156;n++)assert(!c3_sched_acl_source_matches(&s,256,&r,node,n));
   const unsigned offsets[]={4,8,16,22,24,32,142,143};
   for(unsigned j=0;j<sizeof offsets/sizeof offsets[0];j++) {
    node[offsets[j]]^=1;assert(!c3_sched_acl_source_matches(&s,256,&r,node,156));node[offsets[j]]^=1;
   }
   r.domain=C3_NATIVE_CALLBACK_ALARM;assert(!c3_sched_acl_source_matches(&s,256,&r,node,156));
   r.domain=C3_NATIVE_CALLBACK_CANCEL;
   assert(!c3_sched_acl_source_matches(&s,512,&r,node,156));
   assert(!c3_sched_acl_source_matches(&s,0,&r,node,156));
   assert(!c3_sched_acl_source_matches(&s,257,&r,node,156));
   assert(!c3_sched_acl_source_matches(&s,256,&r,NULL,156));
   r.argument_raw+=4;assert(!c3_sched_acl_source_matches(&s,256,&r,node,156));r.argument_raw-=4;
  }
  uint8_t input[32]={0},prior[16]={0};
  put(input,s.frame_callback);put(input+4,s.scheduled_coarse);put(input+8,fine);
  put(input+12,s.duration_hus);put(input+16,id);input[20]=s.priority;input[24]=id;
  c3_program_re_push_t plan;
  assert(c3_program_re_push_plan(input,prior,prior,0,0,0,0,s.captured_coarse,0,&plan));
  c3_sched_program_slot_t slot={.coarse_raw=get(plan.software),.callback_raw=get(plan.software+4),
   .token_raw=get(plan.software+8),.valid_raw=plan.software[12]};
  assert(c3_sched_acl_publication_matches(&s,256,&slot,plan.ble.hardware,16));
  if(fine==0)for(unsigned index=0;index<16;index++) {
   c3_program_re_push_t selected;
   assert(c3_program_re_push_plan(input,prior,prior,index,index,0,0,s.captured_coarse,0,&selected));
   c3_sched_program_snapshot_t before={0},after;
   before.raw[256]=(uint8_t)index;before.raw[257]=(uint8_t)index;after=before;
   memcpy(after.raw+16u*index,selected.software,16);
   after.raw[257]=selected.producer_after;after.raw[258]=selected.outstanding_after;
   uint8_t storage[257]={0},*slots=storage+1; /* unaligned evidence, selected slot follows actual push */
   memcpy(slots+16u*index,selected.ble.hardware,16);
   c3_sched_program_observation_t observed;
   assert(c3_sched_acl_publication_observe(&s,256,&before,&after,slots,256,&observed));
   assert(observed.change==C3_PROGRAM_OBS_ONE&&observed.slot==index&&observed.entry.token_raw==id);
   c3_sched_program_observation_t saved=observed;
#define OBS_REFUSE() do {assert(!c3_sched_acl_publication_observe(&s,256,&before,&after,slots,256,&observed));assert(!memcmp(&observed,&saved,sizeof saved));} while(0)
   slots[16u*index+8]^=1;OBS_REFUSE();slots[16u*index+8]^=1;
   after.raw[16u*index+8]^=1;OBS_REFUSE();after.raw[16u*index+8]^=1;
   after.raw[258]++;OBS_REFUSE();after.raw[258]--;
   assert(!c3_sched_acl_publication_observe(&s,256,&before,&before,slots,256,&observed));
   assert(!memcmp(&observed,&saved,sizeof saved));
   for(unsigned n=0;n<256;n++) {
    assert(!c3_sched_acl_publication_observe(&s,256,&before,&after,slots,n,&observed));
    assert(!memcmp(&observed,&saved,sizeof saved));
   }
   assert(!c3_sched_acl_publication_observe(&s,512,&before,&after,slots,256,&observed));
   assert(!memcmp(&observed,&saved,sizeof saved));
   assert(!c3_sched_acl_publication_observe(&s,256,&before,&after,slots,256,NULL));
   /* Refuse aliased output before any native-prefix decoding or write. */
   assert(!c3_sched_acl_publication_observe(&s,256,&before,&after,slots,256,(void *)&before));
   assert(!c3_sched_acl_publication_observe(&s,256,&before,&after,slots,256,(void *)slots));
#undef OBS_REFUSE
  }

  if(fine==0) {
   for(unsigned n=0;n<16;n++)assert(!c3_sched_acl_publication_matches(&s,256,&slot,plan.ble.hardware,n));
   const unsigned offsets[]={2,3,4,5,6,7,8,9};
   for(unsigned j=0;j<sizeof offsets/sizeof offsets[0];j++) {
    plan.ble.hardware[offsets[j]]^=1;assert(!c3_sched_acl_publication_matches(&s,256,&slot,plan.ble.hardware,16));plan.ble.hardware[offsets[j]]^=1;
   }
   c3_sched_program_slot_t good=slot;
#define REFUSE(change) do {slot=good;change;assert(!c3_sched_acl_publication_matches(&s,256,&slot,plan.ble.hardware,16));} while(0)
   REFUSE(slot.valid_raw=0);REFUSE(slot.coarse_raw++);REFUSE(slot.callback_raw^=2);REFUSE(slot.token_raw++);
#undef REFUSE
   slot=good;
   assert(!c3_sched_acl_publication_matches(&s,512,&slot,plan.ble.hardware,16));
   assert(!c3_sched_acl_publication_matches(&s,256,&slot,NULL,16));
   s.lifecycle_epoch=0;assert(!c3_sched_acl_publication_matches(&s,256,&slot,plan.ble.hardware,16));
  }
 }
 puts("scheduler ACL source: PASS (6250 producer bindings; consistency only, no native lifetime permission)");
}
