#include "c3_sched_slice.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put32(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static void put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
int main(void)
{
 c3_sched_slice_t s,before;c3_sched_slice_result_t r,unchanged;
 assert(c3_sched_slice_init(&s,1,10,22500));assert(c3_sched_slice_compute(&s,&r));
 assert(r.deadline_raw==UINT32_MAX&&r.max_hus==22500&&!r.scan_restart);
 assert(c3_sched_slice_background(&s,7,true,&r)&&s.background_mask==0x80&&r.max_hus==22500);
 assert(c3_sched_slice_background(&s,7,false,&r)&&!s.background_mask);
 before=s;unchanged=r;assert(!c3_sched_slice_background(&s,8,true,&r));
 assert(!memcmp(&before,&s,sizeof s)&&!memcmp(&r,&unchanged,sizeof r));
 assert(c3_sched_slice_periodic_add(&s,3,9,10,1250,&r));assert(r.max_hus==3750);
 assert(c3_sched_slice_periodic_add(&s,4,0,3,625,&r));assert(r.max_hus==1250);
 assert(c3_sched_slice_periodic_add(&s,3,0,2,625,&r));assert(r.max_hus==625);
 assert(c3_sched_slice_periodic_add(&s,3,0,1,625,&r));assert(r.max_hus==0);
 assert(c3_sched_slice_periodic_remove(&s,4,0,&r));assert(s.rows[0].duration_hus==625&&r.max_hus==3750);
 assert(c3_sched_slice_periodic_add(&s,4,0,0,65535,&r));assert(r.max_hus==3750); /*zero period ignored*/
 assert(c3_sched_slice_periodic_add(&s,4,0,1,1250,&r));assert(r.max_hus==3750); /*u16 underflow, then minus2*/
 assert(c3_sched_slice_periodic_add(&s,4,0,65536,0,&r));assert(r.max_hus==0); /*u16 truncation*/
 assert(c3_sched_slice_periodic_add(&s,4,0,3,65536+625,&r));assert(s.rows[0].duration_hus==625&&r.max_hus==1250);
 assert(c3_sched_slice_foreground_add(&s,2,0x0fffffff,&r));assert(r.deadline_raw==0x0fffffff&&(s.background_mask&4));
 assert(c3_sched_slice_foreground_remove(&s,2,&r));assert(r.deadline_raw==UINT32_MAX&&r.scan_restart&&!(s.background_mask&4));
 assert(c3_sched_slice_compute(&s,&r)&&!r.scan_restart);
 before=s;unchanged=r;
 assert(!c3_sched_slice_foreground_add(&s,1,0,&r));assert(!c3_sched_slice_foreground_remove(&s,1,&r));
 assert(!c3_sched_slice_periodic_add(&s,2,0,10,0,&r));assert(!c3_sched_slice_periodic_remove(&s,5,0,&r));
 assert(!c3_sched_slice_periodic_add(&s,3,10,10,0,&r));assert(!c3_sched_slice_periodic_remove(&s,4,255,&r));
 assert(!memcmp(&before,&s,sizeof s)&&!memcmp(&r,&unchanged,sizeof r));
 s.revision=UINT32_MAX;before=s;assert(!c3_sched_slice_background(&s,0,true,&r));assert(!memcmp(&before,&s,sizeof s));
 assert(!c3_sched_slice_compute(&s,(c3_sched_slice_result_t *)&s));
 uint8_t raw[97]={0},*p=raw+1;p[0]=5;p[1]=0x12;put32(p+4,77);put32(p+8,1u<<9);
 put32(p+84,10);put16(p+88,1250);put16(p+90,0x9876);put16(p+92,22500);put16(p+94,0xabcd);
 assert(c3_sched_slice_import(p,96,5,10,&s));assert(s.generation==5&&s.opaque1[0]==0x12&&s.opaque94==0xabcd);
 assert(s.rows[9].opaque16==0x9876&&s.background_mask==5);
 assert(c3_sched_slice_compute(&s,&r)&&r.deadline_raw==77&&r.max_hus==3750);
 before=s;
 for(unsigned n=0;n<96;n++){assert(!c3_sched_slice_import(p,n,1,10,&s));assert(!memcmp(&before,&s,sizeof s));}
 assert(!c3_sched_slice_import(p,96,1,9,&s));assert(!memcmp(&before,&s,sizeof s));
 assert(!c3_sched_slice_init(&s,0,10,0));assert(!c3_sched_slice_init(&s,1,11,0));
 assert(c3_sched_slice_init(&s,1,0,17));assert(c3_sched_slice_compute(&s,&r)&&r.max_hus==17);
 assert(!c3_sched_slice_periodic_add(&s,3,0,1,1,&r));
 puts("slice core: PASS (ten-row backing, raw arithmetic/truncation, masks, foreground, restart intent, import and atomic refusal)");
}
