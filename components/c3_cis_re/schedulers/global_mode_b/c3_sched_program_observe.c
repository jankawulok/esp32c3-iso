#include "c3_sched_rt.h"
#include "c3_sched_program_observe.h"
#include <string.h>
static C3_SCHED_RT bool  overlap(const void *a,size_t an,const void *b,size_t bn)
{uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
static C3_SCHED_RT uint32_t  get(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static C3_SCHED_RT c3_sched_program_slot_t  slot(const c3_sched_program_snapshot_t *s,unsigned i)
{
 const uint8_t *p=s->raw+16u*i;
 return (c3_sched_program_slot_t){get(p),get(p+4),get(p+8),p[12],p[13],p[14],p[15]};
}
static C3_SCHED_RT c3_queue_retirement_t  header(const c3_sched_program_snapshot_t *s,unsigned i)
{return (c3_queue_retirement_t){s->raw[256],s->raw[257],s->raw[258],s->raw[16u*i+12]};}
/* Native end can skip holes. Require count to match all live validity bits,
 * and those bits to lie in the consumer..producer ring span. Raw valid values
 * other than0/1 remain undecoded/UNKNOWN instead of inventing semantics. */
static C3_SCHED_RT bool  geometry(const c3_sched_program_snapshot_t *s)
{
 unsigned c=s->raw[256],p=s->raw[257],n=s->raw[258],live=0;
 if(c>=16||p>=16||n>16)return false;
 unsigned span=(p-c)&15u;
 if(!n&&c!=p)return false;
 if(n==16&&c!=p)return false;
 if(n&&n<16&&(!span||n>span||s->raw[c*16u+12]!=1))return false;
 for(unsigned i=0;i<16;i++) {
  unsigned v=s->raw[i*16u+12];
  if(v>1)return false;
  if(v&&n<16&&((i-c)&15u)>=span)return false;
  live+=v;
 }
 return live==n;
}
static C3_SCHED_RT bool  contiguous(const c3_sched_program_snapshot_t *s)
{return s->raw[257]==((s->raw[256]+s->raw[258])&15u);}
C3_SCHED_RT bool  c3_sched_program_snapshot_decode(const void *raw,size_t n,c3_sched_program_snapshot_t *out)
{
 if(!raw||!out||n<C3_SCHED_PROGRAM_OBSERVE_BYTES||overlap(raw,n,out,sizeof *out))return false;
 memcpy(out->raw,raw,sizeof out->raw);return true;
}
C3_SCHED_RT bool  c3_sched_program_snapshot_slot(const c3_sched_program_snapshot_t *s,unsigned i,c3_sched_program_slot_t *out)
{
 if(!s||!out||i>=16||overlap(s,sizeof *s,out,sizeof *out))return false;
 *out=slot(s,i);return true;
}
static C3_SCHED_RT bool  observe(const c3_sched_program_snapshot_t *a,const c3_sched_program_snapshot_t *b,
 c3_sched_program_observation_t *out,bool publish)
{
 if(!a||!b||!out||overlap(a,sizeof *a,out,sizeof *out)||overlap(b,sizeof *b,out,sizeof *out))return false;
 c3_sched_program_observation_t r={.change=C3_PROGRAM_OBS_UNKNOWN};
 if(!geometry(a)||!geometry(b))goto done;
 unsigned i=publish?a->raw[257]:a->raw[256];
 if(!memcmp(a->raw,b->raw,sizeof a->raw)) {
  r.change=C3_PROGRAM_OBS_NONE;r.slot=(uint8_t)i;
  r.before=header(a,i);r.after=header(b,i);r.contiguous=contiguous(a)&&contiguous(b);goto done;
 }
 if(publish) {
  if(a->raw[258]>=16||b->raw[258]!=a->raw[258]+1||b->raw[256]!=a->raw[256]||
     b->raw[257]!=((a->raw[257]+1)&15)||a->raw[16u*i+12]!=0||b->raw[16u*i+12]!=1)goto done;
 } else {
  if(!a->raw[258]||b->raw[258]!=a->raw[258]-1||b->raw[257]!=a->raw[257]||
     a->raw[16u*i+12]!=1||b->raw[16u*i+12]!=0)goto done;
  unsigned next=i;
  while(next!=a->raw[257]) {
   next=(next+1)&15u;
   if(b->raw[next*16u+12])break;
  }
  if(b->raw[256]!=next)goto done;
 }
 /* Native push changes selected +0..12 and header producer/count; pop changes
  * only selected validity and header consumer/count. Every other byte must agree. */
 for(unsigned byte=0;byte<C3_SCHED_PROGRAM_OBSERVE_BYTES;byte++) {
  bool allowed=publish?((byte>=16u*i&&byte<=16u*i+12)||byte==257||byte==258):
                       (byte==16u*i+12||byte==256||byte==258);
  if(!allowed&&a->raw[byte]!=b->raw[byte])goto done;
 }
 r.change=C3_PROGRAM_OBS_ONE;r.slot=(uint8_t)i;r.entry=slot(publish?b:a,i);
 r.before=header(a,i);r.after=header(b,i);r.contiguous=contiguous(a)&&contiguous(b);
done:
 *out=r;return true;
}
C3_SCHED_RT bool  c3_sched_program_observe_publish(const c3_sched_program_snapshot_t *a,
 const c3_sched_program_snapshot_t *b,c3_sched_program_observation_t *out)
{return observe(a,b,out,true);}
C3_SCHED_RT bool  c3_sched_program_observe_pop(const c3_sched_program_snapshot_t *a,
 const c3_sched_program_snapshot_t *b,c3_sched_program_observation_t *out)
{return observe(a,b,out,false);}

C3_SCHED_RT bool  c3_sched_program_observe_skip(const c3_sched_program_snapshot_t *a,
 const c3_sched_program_snapshot_t *b,unsigned selected,uint16_t hardware_word,
 c3_sched_program_observation_t *out)
{
 if(!a||!b||!out||selected>=16||overlap(a,sizeof *a,out,sizeof *out)||
    overlap(b,sizeof *b,out,sizeof *out))return false;
 c3_sched_program_observation_t r={.change=C3_PROGRAM_OBS_UNKNOWN};
 if(!geometry(a)||!geometry(b))goto done;
 if(!memcmp(a->raw,b->raw,sizeof a->raw)) {
  r.change=C3_PROGRAM_OBS_NONE;r.slot=(uint8_t)selected;
  r.before=header(a,selected);r.after=header(b,selected);
  r.contiguous=contiguous(a)&&contiguous(b);goto done;
 }
 /* Original skip body +a4..ac tests state6, then +d2..de clears validity
  * and decrements count. Its +58..6a scan-end branch can normalize producer
  * to consumer+1 when exactly one descriptor remains. No RF meaning inferred. */
 bool trimmed=a->raw[258]==2u&&b->raw[258]==1u&&b->raw[257]==((b->raw[256]+1u)&15u);
 if(((hardware_word>>3)&7u)!=6u||!a->raw[258]||a->raw[selected*16u+12]!=1||
    b->raw[selected*16u+12]!=0||b->raw[258]!=a->raw[258]-1||
    (a->raw[257]!=b->raw[257]&&!trimmed)||b->raw[256]!=(selected==a->raw[256]?((selected+1)&15):a->raw[256]))goto done;
 for(unsigned i=0;i<C3_SCHED_PROGRAM_OBSERVE_BYTES;i++)
  if(i!=selected*16u+12&&i!=256&&i!=258&&!(trimmed&&i==257)&&a->raw[i]!=b->raw[i])goto done;
 r.change=C3_PROGRAM_OBS_ONE;r.slot=(uint8_t)selected;r.entry=slot(a,selected);
 r.before=header(a,selected);r.after=header(b,selected);
 r.contiguous=contiguous(a)&&contiguous(b);
 done:
 *out=r;return true;
}
