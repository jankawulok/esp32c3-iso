#include "c3_sched_alarm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 uint32_t out=99;
 for(unsigned f=0;f<625;f++)for(unsigned p=0;p<2;p++) {
  assert(c3_sched_alarm_clamp(0,0,f,p,&out));
  assert(out==(f<(p?224u:124u)?1u:2u));
  assert(c3_sched_alarm_clamp(0x0fffffff,0x0fffffff,f,p,&out));
  assert(out==(f<(p?224u:124u)?0u:1u));
 }
 assert(!c3_sched_alarm_clamp(0,0,625,false,&out));
 c3_sched_alarm_t s,before;uint32_t id,a,b,c;bool rearm;uint8_t status;
 assert(c3_sched_alarm_init(&s,1));
 assert(c3_sched_alarm_set(&s,1,20,0x40001234,0,0,&a,&rearm)&&rearm);
 assert(c3_sched_alarm_set(&s,2,30,0x40005678,0,0,&b,&rearm)&&!rearm);
 assert(c3_sched_alarm_set(&s,3,20,0x40009998,0,0,&c,&rearm)&&rearm);
 assert(s.pending[0].id==c&&s.pending[1].id==a&&s.pending[2].id==b);
 before=s;assert(!c3_sched_alarm_set(&s,2,40,1,0,0,&id,&rearm));assert(!memcmp(&s,&before,sizeof s));
 c3_sched_alarm_node_t node={0};assert(!c3_sched_alarm_take(&s,19,&node));
 assert(c3_sched_alarm_take(&s,20,&node)&&node.id==c);
 assert(!c3_sched_alarm_take(&s,20,&node));
 assert(c3_sched_alarm_set(&s,3,40,0x40007776,20,0,&id,&rearm));
 assert(!c3_sched_alarm_complete(&s,1,id));assert(!c3_sched_alarm_complete(&s,2,c));
 assert(c3_sched_alarm_complete(&s,1,c));assert(s.pending[2].id==id);
 assert(c3_sched_alarm_clear(&s,3,&status,&rearm)&&status==0&&!rearm);
 assert(c3_sched_alarm_clear(&s,1,&status,&rearm)&&status==0&&rearm);
 assert(c3_sched_alarm_clear(&s,2,&status,&rearm)&&status==0&&!rearm);
 assert(c3_sched_alarm_clear(&s,2,&status,&rearm)&&status==2&&!rearm);
 assert(c3_sched_alarm_program(&s,100,0,&out)&&out==UINT32_MAX);
 assert(c3_sched_alarm_set(&s,1,10,1,0,0,&id,&rearm));
 assert(c3_sched_alarm_program(&s,20,224,&out)&&out==22&&s.pending[0].coarse==22);
 assert(c3_sched_alarm_take(&s,22,&node));assert(c3_sched_alarm_complete(&s,1,id));
 assert(c3_sched_alarm_init(&s,2));
 for(unsigned i=0;i<8;i++)assert(c3_sched_alarm_set(&s,i+1,100+i,1,0,0,&id,&rearm));
 before=s;assert(!c3_sched_alarm_set(&s,9,110,1,0,0,&id,&rearm));assert(!memcmp(&s,&before,sizeof s));
 assert(c3_sched_alarm_take(&s,100,&node));before=s;
 assert(!c3_sched_alarm_set(&s,1,120,1,100,0,&id,&rearm));assert(!memcmp(&s,&before,sizeof s));
 assert(c3_sched_alarm_clear(&s,8,&status,&rearm));
 assert(c3_sched_alarm_set(&s,1,120,1,100,0,&id,&rearm));
 assert(c3_sched_alarm_complete(&s,2,node.id));
 uint8_t raw[13]={0};raw[5]=12;raw[9]=0x34; c3_sched_alarm_prefix_t prefix;
 assert(c3_sched_alarm_decode(raw+1,12,&prefix)&&prefix.coarse==12&&prefix.callback_raw==0x34);
 assert(!c3_sched_alarm_decode(raw+1,11,&prefix));
 before=s;s.revision=UINT32_MAX;before=s;
 assert(!c3_sched_alarm_clear(&s,2,&status,&rearm));assert(!memcmp(&s,&before,sizeof s));
 puts("alarm core: PASS (coarse wrap/clamps, newest-first ties, callback successor, capacity, clear/program intents)");
}
