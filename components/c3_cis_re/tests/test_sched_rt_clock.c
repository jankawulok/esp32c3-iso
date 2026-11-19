#include "c3_sched_rt_clock.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
int main(void)
{
 uint8_t bytes[64]={0},*raw=bytes+1;
 put(raw,0xfadebead);put(raw+4,0x1000b);put(raw+20,0x40380020);put(raw+24,0x40380040);
 c3_sched_clock_routes_t r,saved;memset(&r,0x5a,sizeof r);saved=r;
 for(unsigned n=0;n<28;n++) {
  assert(!c3_sched_clock_routes_decode(0x400014b4,raw,n,&r));assert(!memcmp(&r,&saved,sizeof r));
 }
 assert(c3_sched_clock_routes_decode(0x400014b4,raw,28,&r));
 assert(r.getter==0x400014b4&&r.disable==0x40380020&&r.restore==0x40380040);saved=r;
 for(unsigned at=0;at<=4;at+=4) {
  raw[at]^=1;assert(!c3_sched_clock_routes_decode(0x400014b4,raw,28,&r));
  assert(!memcmp(&r,&saved,sizeof r));raw[at]^=1;
 }
 for(unsigned at=20;at<=24;at+=4) {
  uint8_t copy[4];memcpy(copy,raw+at,4);
  put(raw+at,0);assert(!c3_sched_clock_routes_decode(0x400014b4,raw,28,&r));
  put(raw+at,0x40380001);assert(!c3_sched_clock_routes_decode(0x400014b4,raw,28,&r));
  memcpy(raw+at,copy,4);assert(!memcmp(&r,&saved,sizeof r));
 }
 assert(!c3_sched_clock_routes_decode(0,raw,28,&r));
 assert(!c3_sched_clock_routes_decode(0x400014b5,raw,28,&r));
 assert(!c3_sched_clock_routes_decode(0x400014b4,bytes,40,(c3_sched_clock_routes_t *)bytes));
 c3_sched_rt_clock_t s,prior;memset(&s,0x5a,sizeof s);prior=s;
 assert(!c3_sched_rt_clock_native_prepare(&s,NULL,1,NULL,1,saved));assert(!memcmp(&s,&prior,sizeof s));
 c3_sched_clock_binding_t binding={0},old=binding;
 assert(!c3_sched_rt_clock_native_bind(&s,&binding));assert(!memcmp(&binding,&old,sizeof old));
 uint32_t c=17,f=23;
 assert(!c3_sched_rt_clock_irq_ready(&s));
 assert(!c3_sched_rt_clock_excluded_ready(&s));
 assert(!c3_sched_rt_clock_excluded_now(&s,&c,&f)&&c==17&&f==23);
 assert(!c3_sched_rt_clock_native_now(&s,&c,&f)&&c==17&&f==23);
 puts("RT clock: PASS (raw OSI magic/version/slots, unaligned/truncated/alias guards, native OFF)");
}
