#include "c3_sched_plan_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8*i));}
static uint32_t get(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static const c3_sched_plan_native_hook_t hook={0x42001234,0x42001234,{1,0x45,0x82,0x80}};
int main(void)
{
 c3_sched_plan_t s,w,stage,before;assert(c3_sched_plan_init(&s,1));uint32_t id;
 c3_sched_plan_prefix_t n={.period=20,.opaque12=4,.opaque16=19,.tag_raw=1};
 assert(c3_sched_plan_append(&s,1,&n,&id));
 uint8_t input[32]={0},copy[32];put(input,20);put(input+4,20);put(input+8,2);put(input+12,4);input[16]=99;
 put(input+20,0xaaaaaaaa);put(input+24,0xbbbbbbbb);put(input+28,0xcccccccc);
 uintptr_t regs[6]={0x3fc90000,0,0,0,0,0};uint32_t origins[2]={0x3fc90000,0};
 c3_sched_plan_native_proposal_t p;
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,&hook,0,100,&p,&stage,&w));
 assert(p.status==0&&p.used_shorter_width&&p.selected_interval==20&&p.offset==4);
 assert(p.write_mask==0xfff00000u);memcpy(copy,input,32);
 assert(c3_sched_plan_native_apply_copy(&s,&p,copy,32));assert(get(copy+20)==20&&get(copy+24)==4);
 for(unsigned i=0;i<20;i++)assert(copy[i]==input[i]);
 assert(!c3_sched_plan_native_apply_copy(&s,&p,copy,32)); /* expected bytes changed */
 assert(!c3_sched_plan_native_apply_copy(&s,&p,(void *)(uintptr_t)origins[0],32)); /* refuses before dereference */
 memcpy(copy,input,32);c3_sched_plan_native_proposal_t bad_mask=p;bad_mask.write_mask|=1;
 assert(!c3_sched_plan_native_apply_copy(&s,&bad_mask,copy,32)&&!memcmp(copy,input,32));
 bad_mask=p;bad_mask.proposed[0]^=1;
 assert(!c3_sched_plan_native_apply_copy(&s,&bad_mask,copy,32)&&!memcmp(copy,input,32));
 assert(get(input+20)==0xaaaaaaaa); /* supplied snapshot remains untouched */
 before=s;uint8_t unchanged[32];memcpy(unchanged,input,32);c3_sched_plan_native_proposal_t saved=p;
 c3_sched_plan_native_hook_t bad=hook;bad.body[0]=5;
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,&bad,0,100,&p,&stage,&w));
 assert(!memcmp(&s,&before,sizeof s)&&!memcmp(&p,&saved,sizeof p)&&!memcmp(input,unchanged,32));
 bad=hook;bad.installed_target+=4;
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,&bad,0,100,&p,&stage,&w));
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,NULL,0,100,&p,&stage,&w));
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,31,&hook,0,100,&p,&stage,&w));
#if UINTPTR_MAX>UINT32_MAX
 regs[0]=(uintptr_t)UINT32_MAX+1;
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,&hook,0,100,&p,&stage,&w));
 regs[0]=origins[0];
#endif
 /* Failed request still writes interval20, leaving24/28 untouched. */
 put(input+4,0);
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_REQUEST,regs,origins,input,32,&hook,0,100,&p,&stage,&w));
 assert(p.status==1&&p.write_mask==0x00f00000u);
 memcpy(copy,input,32);assert(c3_sched_plan_native_apply_copy(&s,&p,copy,32));
 assert(get(copy+20)==0&&get(copy+24)==0xbbbbbbbb&&get(copy+28)==0xcccccccc);
 /* Interval-only stage does not require an offset-hook witness. */
 put(input+4,70);put(input,10);
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_INTERVAL,regs,origins,input,24,NULL,0,100,&p,&stage,&w));
 assert(p.selected_interval==60&&p.length==24&&p.write_mask==0x00f00000u);
 /* Check mode uses14-byte check query, not the search-query layout. */
 memset(input,0,32);put(input,20);put(input+4,2);put(input+8,1);input[12]=99;
 regs[0]=1;regs[2]=0;regs[3]=origins[0];
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_OFFSET,regs,origins,input,14,&hook,0,100,&p,&stage,&w));
 assert(p.status==3&&p.conflict_id==id&&p.conflict_cookie==1&&p.write_mask==0);
 memcpy(copy,input,32);assert(c3_sched_plan_native_apply_copy(&s,&p,copy,14));assert(!memcmp(copy,input,14));
 regs[0]=0x101;
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_OFFSET,regs,origins,input,14,&hook,0,100,&p,&stage,&w));
 /* Search accepts full nonzero32-bit secondary flag, not a narrowed byte. */
 memset(input,0,32);put(input+8,2);put(input+12,2);input[16]=99;put(input+20,20);
 regs[0]=0;regs[1]=256;regs[2]=origins[0];regs[3]=0;
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_OFFSET,regs,origins,input,32,&hook,0,100,&p,&stage,&w));
 assert(p.status==3); /* alternate peer width19 leaves no room for width2 */
 regs[1]=0;
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_OFFSET,regs,origins,input,32,&hook,0,100,&p,&stage,&w));
 assert(p.status==0&&p.offset==4);
 /* Position-range endpoints are independently captured16-bit sources. */
 memset(input,0,32);input[2]=20;
 regs[0]=99;regs[1]=255;regs[2]=20;regs[3]=2;regs[4]=0x3fc90000;regs[5]=0x3fc90004;
 origins[1]=0x3fc90004;
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_POSITION,regs,origins,input,4,NULL,0,100,&p,&stage,&w));
 assert(p.status==0&&p.range_wrote&&p.low==4&&p.high==18&&p.write_mask==15);
 memcpy(copy,input,32);assert(c3_sched_plan_native_apply_copy(&s,&p,copy,4));assert(copy[0]==4&&copy[2]==18);
 /* Unrelated planner revision invalidates an otherwise unchanged copy. */
 c3_sched_plan_native_proposal_t stale=p;
 c3_sched_plan_prefix_t another={.period=20,.opaque12=1,.tag_raw=2};
 assert(c3_sched_plan_append(&s,2,&another,&id));memcpy(copy,input,32);
 assert(!c3_sched_plan_native_apply_copy(&s,&stale,copy,4)&&!memcmp(copy,input,4));
 /* Full raw scan word is preserved:0x100ff must NOT become255. */
 regs[1]=0x100ff;
 assert(c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_POSITION,regs,origins,input,4,NULL,0,100,&p,&stage,&w));
 assert(p.status==0&&p.low==0&&p.high==18);
 regs[1]=255;regs[2]=0x10014;
 assert(!c3_sched_plan_native_stage(&s,C3_PLAN_NATIVE_POSITION,regs,origins,input,4,NULL,0,100,&p,&stage,&w));
 puts("native planner staging: PASS (query codecs, raw registers/hooks, byte masks, caller-owned copies and failure retention)");
}
