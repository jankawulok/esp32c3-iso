#include "c3_sched_program_observe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t x)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static void queue(c3_sched_program_snapshot_t *s,unsigned c,unsigned n)
{
 memset(s,0,sizeof *s);s->raw[256]=(uint8_t)c;s->raw[257]=(uint8_t)((c+n)&15);s->raw[258]=(uint8_t)n;
 for(unsigned i=0;i<16;i++) {
  uint8_t *p=s->raw+i*16;put(p,100+i);put(p+4,0x40380000+i*2);put(p+8,200+i);
  p[13]=0x51;p[14]=0x72;p[15]=0x93;
 }
 for(unsigned i=0;i<n;i++)s->raw[((c+i)&15)*16+12]=1;
}
static void pushed(c3_sched_program_snapshot_t *s)
{
 unsigned p=s->raw[257];put(s->raw+p*16,0x12345);put(s->raw+p*16+4,0x40380020);
 put(s->raw+p*16+8,0x531101);s->raw[p*16+12]=1;
 s->raw[257]=(uint8_t)((p+1)&15);s->raw[258]++;
}
static void popped(c3_sched_program_snapshot_t *s)
{
 unsigned c=s->raw[256],p=s->raw[257];s->raw[c*16+12]=0;s->raw[258]--;
 while(c!=p) {c=(c+1)&15;if(s->raw[c*16+12])break;}
 s->raw[256]=(uint8_t)c;
}
static void unknown(c3_sched_program_observation_t r)
{
 assert(r.change==C3_PROGRAM_OBS_UNKNOWN&&!r.slot&&!r.contiguous);
 assert(!r.entry.coarse_raw&&!r.entry.callback_raw&&!r.entry.token_raw&&!r.entry.valid_raw);
 assert(!r.before.consumer&&!r.before.producer&&!r.before.count&&!r.before.valid);
 assert(!r.after.consumer&&!r.after.producer&&!r.after.count&&!r.after.valid);
}
static void ring(void)
{
 for(unsigned c=0;c<16;c++)for(unsigned n=0;n<16;n++) {
  c3_sched_program_snapshot_t a,b;queue(&a,c,n);b=a;c3_sched_program_observation_t r;
  assert(c3_sched_program_observe_publish(&a,&b,&r)&&r.change==C3_PROGRAM_OBS_NONE&&r.contiguous);
  unsigned selected=a.raw[257];pushed(&b);
  assert(c3_sched_program_observe_publish(&a,&b,&r));assert(r.change==C3_PROGRAM_OBS_ONE&&r.slot==selected&&r.contiguous);
  assert(r.entry.coarse_raw==0x12345&&r.entry.callback_raw==0x40380020&&r.entry.token_raw==0x531101);
  assert(r.before.valid==0&&r.after.valid==1&&r.before.count==n&&r.after.count==n+1);
  /* Callback0 remains a raw observed publication; lease admission is separate. */
  put(b.raw+selected*16+4,0);assert(c3_sched_program_observe_publish(&a,&b,&r)&&r.change==C3_PROGRAM_OBS_ONE&&!r.entry.callback_raw);
  b=a;pushed(&b);b.raw[selected*16+13]^=1;
  assert(c3_sched_program_observe_publish(&a,&b,&r));unknown(r);
  if(n) {
   b=a;popped(&b);assert(c3_sched_program_observe_pop(&a,&b,&r));
   assert(r.change==C3_PROGRAM_OBS_ONE&&r.slot==c&&r.contiguous&&c3_queue_retirement_matches(r.before,r.after));
   assert(r.entry.coarse_raw==100+c&&r.entry.token_raw==200+c);
   b.raw[c*16+4]^=1;assert(c3_sched_program_observe_pop(&a,&b,&r));unknown(r);
  }
 }
}
static void sparse(void)
{
 c3_sched_program_snapshot_t a,b;queue(&a,2,4);
 a.raw[3*16+12]=a.raw[4*16+12]=0;a.raw[258]=2;
 c3_sched_program_observation_t r;b=a;
 assert(c3_sched_program_observe_publish(&a,&b,&r)&&r.change==C3_PROGRAM_OBS_NONE&&!r.contiguous);
 pushed(&b);assert(c3_sched_program_observe_publish(&a,&b,&r)&&r.change==C3_PROGRAM_OBS_ONE&&!r.contiguous);
 b=a;popped(&b);assert(b.raw[256]==5);
 assert(c3_sched_program_observe_pop(&a,&b,&r)&&r.change==C3_PROGRAM_OBS_ONE&&!r.contiguous);
 assert(!c3_queue_retirement_matches(r.before,r.after)); /* strict existing lease refuses skip */
 b.raw[256]=3;assert(c3_sched_program_observe_pop(&a,&b,&r));unknown(r);
 b=a;b.raw[258]=3;assert(c3_sched_program_observe_publish(&a,&b,&r));unknown(r);
 a.raw[2*16+12]=2;assert(c3_sched_program_observe_pop(&a,&b,&r));unknown(r);
}
static void skip(void)
{
 for(unsigned c=0;c<16;c++)for(unsigned n=2;n<=14;n++)for(unsigned offset=0;offset<n;offset++) {
  c3_sched_program_snapshot_t a,b;queue(&a,c,n);b=a;unsigned selected=(c+offset)&15;
  b.raw[selected*16+12]=0;b.raw[258]--;if(!offset)b.raw[256]=(uint8_t)((c+1)&15);
  c3_sched_program_observation_t r;
  for(unsigned phase=0;phase<8;phase++) {
   assert(c3_sched_program_observe_skip(&a,&b,selected,(uint16_t)(phase<<3),&r));
   if(phase==6) {
    assert(r.change==C3_PROGRAM_OBS_ONE&&r.slot==selected&&r.entry.coarse_raw==100+selected);
    assert(r.entry.token_raw==200+selected&&r.before.count==n&&r.after.count==n-1);
   } else unknown(r);
  }
  b.raw[selected*16+4]^=1;
  assert(c3_sched_program_observe_skip(&a,&b,selected,0x30,&r));unknown(r);
 }
 c3_sched_program_snapshot_t a,b;queue(&a,0,3);b=a;b.raw[28]=0;b.raw[258]--;
 c3_sched_program_observation_t r;
 assert(c3_sched_program_observe_pop(&a,&b,&r));unknown(r);
 assert(c3_sched_program_observe_skip(&a,&b,1,0x30,&r)&&r.change==C3_PROGRAM_OBS_ONE);
 assert(!c3_sched_program_observe_skip(&a,&b,16,0x30,&r));
}
static void skip_trim(void)
{
 for(unsigned c=0;c<16;c++)for(unsigned span=2;span<16;span++)for(unsigned offset=1;offset<span;offset++) {
  c3_sched_program_snapshot_t a,b;queue(&a,c,span);
  unsigned selected=(c+offset)&15u;
  for(unsigned j=0;j<16;j++)a.raw[j*16u+12]=(j==c||j==selected)?1:0;
  a.raw[258]=2;b=a;b.raw[selected*16u+12]=0;b.raw[258]=1;b.raw[257]=(uint8_t)((c+1)&15u);
  c3_sched_program_observation_t r;
  assert(c3_sched_program_observe_skip(&a,&b,selected,0x30,&r)&&r.change==C3_PROGRAM_OBS_ONE);
  assert(r.after.producer==((c+1)&15u)&&r.after.consumer==c);
  b.raw[257]=(uint8_t)((c+2)&15u);
  if(b.raw[257]!=a.raw[257]) {assert(c3_sched_program_observe_skip(&a,&b,selected,0x30,&r));unknown(r);}
  b.raw[257]=(uint8_t)((c+1)&15u);b.raw[c*16u+4]^=1;
  assert(c3_sched_program_observe_skip(&a,&b,selected,0x30,&r));unknown(r);
 }
 /* Head removal with one adjacent survivor can also trim trailing holes. */
 for(unsigned c=0;c<16;c++)for(unsigned span=2;span<16;span++) {
  c3_sched_program_snapshot_t a,b;queue(&a,c,span);unsigned next=(c+1)&15;
  for(unsigned j=0;j<16;j++)a.raw[j*16u+12]=(j==c||j==next)?1:0;
  a.raw[258]=2;b=a;b.raw[c*16u+12]=0;b.raw[256]=next;b.raw[257]=(next+1)&15;b.raw[258]=1;
  c3_sched_program_observation_t r;
  assert(c3_sched_program_observe_skip(&a,&b,c,0x30,&r)&&r.change==C3_PROGRAM_OBS_ONE);
 }
}
static void decode(void)
{
 c3_sched_program_snapshot_t s,before;memset(&s,0x5a,sizeof s);before=s;
 uint8_t raw[260]={0};raw[5]=0x78;raw[9]=0x9a;raw[13]=1;raw[258]=1;raw[259]=1;
 for(unsigned n=0;n<259;n++){assert(!c3_sched_program_snapshot_decode(raw+1,n,&s));assert(!memcmp(&s,&before,sizeof s));}
 assert(c3_sched_program_snapshot_decode(raw+1,259,&s));
 c3_sched_program_slot_t slot;
 assert(c3_sched_program_snapshot_slot(&s,0,&slot));assert(slot.callback_raw==0x78&&slot.token_raw==0x9a&&slot.valid_raw==1);
 assert(!c3_sched_program_snapshot_slot(&s,16,&slot));
 assert(!c3_sched_program_snapshot_slot(&s,0,(c3_sched_program_slot_t *)&s));
 assert(!c3_sched_program_snapshot_decode(&s,sizeof s,&s));
 c3_sched_program_observation_t r;
 assert(!c3_sched_program_observe_publish(&s,&s,(c3_sched_program_observation_t *)&s));
 queue(&s,0,0);s.raw[257]=16;
 assert(c3_sched_program_observe_publish(&s,&s,&r));unknown(r);
 queue(&s,0,16);assert(c3_sched_program_observe_publish(&s,&s,&r)&&r.change==C3_PROGRAM_OBS_NONE);
}
int main(void)
{
 ring();sparse();skip();skip_trim();decode();
 puts("program observation: PASS (256 ring/depth cases, exact pub/pop, sparse skips, whole-image/alias guards)");
}
