#include "c3_sched_native_event.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static void put(uint8_t *p,uint32_t x)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
int main(void)
{
 uint8_t storage[38]={0},*p=storage+1;
 put(p+4,0x0fffffff);put(p+8,624);put(p+12,0xffffffff);put(p+16,400000);
 p[20]=1;p[21]=0x60;p[22]=255;p[23]=0xaa;
 put(p+24,0x40001234);put(p+28,0xdeadbeef);put(p+32,0x40005678);
 c3_sched_native_event_t r={0},saved;
 assert(c3_sched_native_event_decode(p,36,&r));
 assert(r.timing.start_hus==C3_ISO_SCHED_WRAP-1&&r.timing.priority==255);
 assert(r.options_raw==0x6001&&r.latest_coarse_raw==0xffffffff);
 assert(r.start_callback_raw==0x40001234&&r.cancel_callback_raw==0x40005678);
 assert(r.opaque28_raw==0xdeadbeef&&r.opaque23_raw==0xaa);
 assert(!r.timing.token&&!r.timing.bis&&!r.timing.copy&&!r.timing.payload_count);
 saved=r;
 for(unsigned i=0;i<36;i++){assert(!c3_sched_native_event_decode(p,i,&r));assert(!memcmp(&r,&saved,sizeof r));}
 put(p+8,625);assert(!c3_sched_native_event_decode(p,36,&r));assert(!memcmp(&r,&saved,sizeof r));
 put(p+8,0);put(p+4,0x10000000);assert(!c3_sched_native_event_decode(p,36,&r));
 put(p+4,0);put(p+16,624);assert(!c3_sched_native_event_decode(p,36,&r));
 puts("native event prefix: PASS (unaligned, wrap, malformed snapshots and opaque preservation)");
}
