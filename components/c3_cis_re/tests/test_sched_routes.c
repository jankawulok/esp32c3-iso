#include "c3_sched_routes.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 uint32_t ip[0x924/4],m[0x2e0/4];c3_sched_routes_t r={0},before;
 for(unsigned i=0;i<sizeof ip/sizeof ip[0];i++)ip[i]=0x40000000+i*4;
 for(unsigned i=0;i<sizeof m/sizeof m[0];i++)m[i]=0x40380000+i*4;
 assert(c3_sched_routes_decode(ip,0x924/4,m,0x2e0/4,&r));
 for(unsigned i=0;i<46;i++)assert(r.targets[i]==0x40000000+c3_sched_route_offsets[i]);
 assert(r.timer_setter==0x403802dc);before=r;
 assert(!c3_sched_routes_decode(ip,0x924/4-1,m,0x2e0/4,&r));assert(!memcmp(&r,&before,sizeof r));
 assert(!c3_sched_routes_decode(ip,0x924/4,m,0x2e0/4-1,&r));
 assert(!c3_sched_routes_decode(ip,0x924/4,m,0x2e0/4,(c3_sched_routes_t *)ip));
 assert(!c3_sched_routes_capture(&r));assert(!memcmp(&r,&before,sizeof r));
 c3_sched_route_capture_t full,full_before;
 memset(&full,0xa5,sizeof full);full_before=full;
 assert(!c3_sched_route_table_capture(&full));assert(!memcmp(&full,&full_before,sizeof full));
 puts("scheduler routes: PASS (46 slots, module timer setter, bounds/alias/disabled capture)");
}
