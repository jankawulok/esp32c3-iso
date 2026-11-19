#include "c3_sched_arb_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static uint32_t get(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void prefix(uint8_t *p,unsigned mode)
{
 memset(p,0,36);put(p,0x12345678);put(p+4,16);put(p+8,17);put(p+12,1000);put(p+16,1000);
 p[20]=0x21;p[21]=(uint8_t)(mode<<6);p[22]=5;p[23]=0xa9;
 put(p+24,0x40001234);put(p+28,0xdeadbeef);put(p+32,0x40005678);
}
static void retained(const uint8_t *raw,const c3_sched_arb_native_insert_t *r)
{for(unsigned i=0;i<36;i++)if(i<4||i>=8)assert(raw[i]==r->staged_prefix[i]);}
int main(void)
{
 uint8_t raw[36],copy[36];prefix(raw,0);memcpy(copy,raw,36);
 c3_sched_arb_hook_t hook={.profile=C3_ARB_PROFILE_ROM_REV3,.verified=true};
 c3_sched_arb_native_insert_t r={0},saved;
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK);
 assert(r.raw_status==0&&!r.coarse_changed&&!r.default_hook_elided);
 assert(r.blockers==C3_ARB_NATIVE_NEEDS_LIST_PUBLICATION);retained(raw,&r);assert(!memcmp(raw,copy,36));
 prefix(raw,0);put(raw+4,0);
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK);
 assert(r.raw_status==1&&!r.coarse_changed&&!r.blockers&&get(r.staged_prefix+4)==0);
 prefix(raw,2);put(raw+4,0);put(raw+12,0);
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK);
 assert(r.raw_status==1&&r.coarse_changed&&get(r.staged_prefix+4)==4);
 assert(r.blockers==C3_ARB_NATIVE_NEEDS_COARSE_WRITEBACK);retained(raw,&r);
 c3_iso_sched_request_t blocker={.start_hus=10017,.duration_hus=4000,.priority=10};
 prefix(raw,2);put(raw+12,18);
 assert(c3_sched_arb_native_insert(raw,36,NULL,&blocker,1,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK);
 assert(r.raw_status==1&&r.coarse_changed&&get(r.staged_prefix+4)==23&&r.policy.displaced_mask==0);retained(raw,&r);
 prefix(raw,0);blocker.duration_hus=1000;blocker.priority=1;
 assert(c3_sched_arb_native_insert(raw,36,NULL,&blocker,1,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK);
 assert(r.raw_status==0&&r.policy.displaced_mask==1);
 assert(r.blockers==(C3_ARB_NATIVE_NEEDS_LIST_PUBLICATION|C3_ARB_NATIVE_NEEDS_RETRY_ADAPTER));
 hook=(c3_sched_arb_hook_t){.profile=C3_ARB_PROFILE_ARCHIVE_DEFAULT_HOOK,.verified=true,.observed_hook=0x40380002,.verified_default_hook=0x40380002};
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_OK&&r.default_hook_elided);
 saved=r;hook.observed_hook+=2;
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_HOOK_UNSUPPORTED);assert(!memcmp(&r,&saved,sizeof r));
 hook.observed_hook=hook.verified_default_hook;hook.verified=false;
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_HOOK_UNSUPPORTED);
 hook.verified=true;hook.profile=C3_ARB_PROFILE_UNKNOWN;
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_HOOK_UNSUPPORTED);
 hook.profile=C3_ARB_PROFILE_ROM_REV3;
 for(unsigned n=0;n<36;n++) {
  assert(c3_sched_arb_native_insert(raw,n,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_INVALID);
  assert(!memcmp(&r,&saved,sizeof r));
 }
 put(raw+8,625);assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,&r)==C3_ARB_TRANSLATE_INVALID);assert(!memcmp(&r,&saved,sizeof r));
 prefix(raw,0);
 assert(c3_sched_arb_native_insert(raw,36,NULL,NULL,0,0,0,2,&hook,(c3_sched_arb_native_insert_t *)raw)==C3_ARB_TRANSLATE_INVALID);
 c3_sched_bridge_t b,w,before;c3_sched_key_t key;c3_sched_remove_result_t effect;
 c3_iso_sched_request_t q={.start_hus=10000,.duration_hus=1000};uint32_t status=99;
 assert(c3_sched_bridge_init(&b,4));assert(c3_sched_bridge_admit(&b,C3_SCHED_ACL,0x1000,&q,0,0,0,0,2,&key,&w));before=b;
 assert(c3_sched_arb_native_remove(&b,4,0x1000,1,&status,&effect,&w)&&status==0&&effect.place==C3_SCHED_REMOVE_NONE);
 assert(!memcmp(&b,&before,sizeof b));
 assert(c3_sched_arb_native_remove(&b,4,0x1000,0,&status,&effect,&w)&&status==0&&effect.place==C3_SCHED_REMOVE_PENDING);
 assert(c3_sched_arb_native_remove(&b,4,0x1000,0,&status,&effect,&w)&&status==2);
 assert(c3_sched_arb_native_remove(&b,4,0,0,&status,&effect,&w)&&status==0);
 before=b;status=99;
 assert(!c3_sched_arb_native_remove(&b,3,0,0,&status,&effect,&w)&&status==99);assert(!memcmp(&b,&before,sizeof b));
 {
  uint8_t a[36],b[36];prefix(a,0);prefix(b,0);put(a+16,2500);put(b+4,20);put(b+16,2500);
  for(unsigned coarse=12;coarse<=24;coarse++)for(unsigned duration=625;duration<=5000;duration+=625) {
   put(a+4,coarse);put(a+16,duration);uint32_t raw=99;c3_iso_native_relation_t relation;
   c3_iso_sched_request_t x={.start_hus=(uint64_t)coarse*625+17,.duration_hus=duration},y={.start_hus=20*625+17,.duration_hus=2500};
   assert(c3_iso_scheduler_native_conflict(&x,&y,&relation));
   assert(c3_sched_arb_native_conflict(a,36,b,36,&raw)&&raw==(uint32_t)relation);
  }
  const unsigned cases[][5]={{16,1250,20,1250,0},{16,1250,17,1250,1},{16,2500,17,625,2},{17,625,16,2500,3},{17,2500,16,1250,4},{20,1250,16,1250,5}};
  for(unsigned i=0;i<6;i++) {put(a+4,cases[i][0]);put(a+16,cases[i][1]);put(b+4,cases[i][2]);put(b+16,cases[i][3]);uint32_t raw=99;
   assert(c3_sched_arb_native_conflict(a,36,b,36,&raw)&&raw==cases[i][4]);}
  uint32_t raw=99;assert(c3_sched_arb_native_conflict(a,36,a,36,&raw)&&raw==3);
  for(unsigned n=0;n<36;n++){raw=99;assert(!c3_sched_arb_native_conflict(a,n,b,36,&raw)&&raw==99);}
  assert(!c3_sched_arb_native_conflict(a,36,b,36,(uint32_t *)a));
 }
 puts("native arbiter translation: PASS (raw0/1/2, refusal-time coarse staging, hook blocker, preserved flags, removal no-op)");
}
