#include "c3_sched_writeback.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_bridge_t b,w;
 c3_sched_timer_owner_t owner;
 c3_sched_native_admission_t a;
 c3_sched_writeback_plan_t plan;
 _Alignas(4) uint8_t node[132];
} fixture_t;
static void put(uint8_t *p,uint32_t x)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static uint32_t get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void init(fixture_t *f,bool shift)
{
 memset(f,0,sizeof *f);memset(f->node,0xa7,sizeof f->node);
 uint8_t *p=f->node;
 put(p,0x12345678);put(p+4,16);put(p+8,17);put(p+12,1000);put(p+16,1000);
 p[20]=0;p[21]=0x40;p[22]=1;p[23]=0x89;
 put(p+24,0x40001234);put(p+28,0xdeadbeef);put(p+32,0x40005678);
 assert(c3_sched_bridge_init(&f->b,4));
 if(shift) {
  c3_sched_key_t k;c3_iso_sched_request_t blocker={.start_hus=10000,.duration_hus=2000,.priority=10};
  assert(c3_sched_bridge_admit(&f->b,C3_SCHED_ADV,0x9999,&blocker,0,0,0,0,2,&k,&f->w));
 }
 assert(c3_sched_bridge_admit_native(&f->b,C3_SCHED_ACL,(uintptr_t)p,p,36,
    (c3_sched_key_t){0},0,0,2,&f->a,&f->w));
 assert(c3_sched_timer_owner_init(&f->owner,2,C3_TIMER_COMPONENT));
 assert(c3_sched_writeback_plan(&f->b,&f->a,2,&f->plan));
 assert((f->a.effective.start_hus!=f->a.submitted.timing.start_hus)==shift);
}
static bool commit(fixture_t *f,uint32_t nc,uint32_t nf)
{return c3_sched_writeback_commit(&f->b,&f->a,&f->owner,&f->plan,f->node,sizeof f->node,nc,nf,2);}
static void successful(void)
{
 for(unsigned shift=0;shift<2;shift++) {
  fixture_t f;init(&f,shift);uint8_t before[132];memcpy(before,f.node,132);
  c3_sched_bridge_t b=f.b;c3_sched_native_admission_t a=f.a;
  assert(commit(&f,0,0));
  assert(get(f.node+4)==f.plan.replacement_coarse);
  for(unsigned i=0;i<132;i++)if(i<4||i>=8)assert(f.node[i]==before[i]);
  assert(!memcmp(&b,&f.b,sizeof b)&&!memcmp(&a,&f.a,sizeof a));
  if(shift)assert(!commit(&f,0,0)); /* stale original snapshot after the write */
  else assert(commit(&f,0,0)); /* verified no-change plan needs no stores */
 }
}
static void guarded(void)
{
 fixture_t f;init(&f,true);uint8_t original[132];memcpy(original,f.node,132);
 for(unsigned i=0;i<36;i++) {
  f.node[i]^=1;uint8_t altered[132];memcpy(altered,f.node,132);
  assert(!commit(&f,0,0));assert(!memcmp(f.node,altered,132));f.node[i]^=1;
 }
 c3_sched_timer_owner_t saved=f.owner;
 f.owner.owner=C3_TIMER_NATIVE;assert(!commit(&f,0,0));f.owner=saved;
 f.owner.epoch++;assert(!commit(&f,0,0));f.owner=saved;
 f.owner.transferring=true;assert(!commit(&f,0,0));f.owner=saved;
 f.owner.uncertain=true;assert(!commit(&f,0,0));f.owner=saved;
 assert(!commit(&f,(uint32_t)(f.a.effective.start_hus/625)-2,17));
 assert(!commit(&f,1000,0));assert(!commit(&f,0,625));
 c3_sched_writeback_plan_t plan=f.plan;
 f.plan.key.id++;assert(!commit(&f,0,0));f.plan=plan;
 f.plan.revision++;assert(!commit(&f,0,0));f.plan=plan;
 f.plan.replacement_coarse++;assert(!commit(&f,0,0));f.plan=plan;
 f.plan.expected[24]^=1;assert(!commit(&f,0,0));f.plan=plan;
 assert(!c3_sched_writeback_commit(&f.b,&f.a,&f.owner,&f.plan,f.node,35,0,0,2));
 assert(!c3_sched_writeback_commit(&f.b,&f.a,&f.owner,&f.plan,f.node+1,36,0,0,2));
 assert(!memcmp(f.node,original,132));
 assert(!c3_sched_writeback_plan(&f.b,&f.a,2,(c3_sched_writeback_plan_t *)f.node));
 assert(!memcmp(f.node,original,132));
 c3_sched_native_admission_t bad=f.a;bad.effective.start_hus++;
 c3_sched_writeback_plan_t out=f.plan,unchanged=out;
 assert(!c3_sched_writeback_plan(&f.b,&bad,2,&out));assert(!memcmp(&out,&unchanged,sizeof out));
}
static void revision_and_removal(void)
{
 fixture_t f;init(&f,true);uint8_t before[132];memcpy(before,f.node,132);
 c3_iso_sched_request_t q={.start_hus=30000,.duration_hus=1000};c3_sched_key_t key;
 assert(c3_sched_bridge_admit(&f.b,C3_SCHED_TEST,0x7777,&q,0,0,0,0,2,&key,&f.w));
 assert(!commit(&f,0,0));assert(!memcmp(before,f.node,132));
 assert(c3_sched_writeback_plan(&f.b,&f.a,2,&f.plan));
 assert(c3_sched_bridge_cancel(&f.b,f.a.key,&f.w));
 assert(!c3_sched_writeback_plan(&f.b,&f.a,2,&f.plan));
 assert(!commit(&f,0,0));assert(!memcmp(before,f.node,132));
}

static void owned_removal(void)
{
 fixture_t f;init(&f,true);c3_sched_bridge_t before=f.b;
 c3_sched_remove_result_t r={0},unchanged=r;uint8_t node[132];memcpy(node,f.node,132);
 uint32_t rev=f.b.calendar.revision;
 assert(!c3_sched_owned_remove(&f.b,&f.owner,1,4,rev,(uintptr_t)f.node,0,&r,&f.w));
 assert(!c3_sched_owned_remove(&f.b,&f.owner,2,4,rev+1,(uintptr_t)f.node,0,&r,&f.w));
 assert(!c3_sched_owned_remove(&f.b,&f.owner,2,3,rev,(uintptr_t)f.node,0,&r,&f.w));
 f.owner.transferring=true;
 assert(!c3_sched_owned_remove(&f.b,&f.owner,2,4,rev,(uintptr_t)f.node,0,&r,&f.w));
 f.owner.transferring=false;
 assert(!memcmp(&before,&f.b,sizeof before)&&!memcmp(&r,&unchanged,sizeof r));
 assert(c3_sched_owned_remove(&f.b,&f.owner,2,4,rev,(uintptr_t)f.node,0,&r,&f.w));
 assert(r.raw_status==0&&r.place==C3_SCHED_REMOVE_PENDING&&r.key.id==f.a.key.id);
 assert(!memcmp(node,f.node,132)); /* native node/list bytes are NOT unlinked here */
 assert(!commit(&f,0,0));
}
int main(void)
{
 successful();guarded();revision_and_removal();owned_removal();
 puts("native coarse writeback: PASS (only +4 changed, full-prefix guards, ownership/time/revision refusal)");
 return 0;
}
