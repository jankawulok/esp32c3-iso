#include "c3_sched_plan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void interval_offset(void)
{
 c3_sched_plan_t s,w,before;c3_sched_plan_init(&s,1);uint32_t id,out=777;
 c3_sched_plan_prefix_t n={.period=20,.offset=0,.opaque12=4,.opaque16=2,.tag_raw=1};
 assert(c3_sched_plan_append(&s,1,&n,&id));
 c3_sched_plan_interval_t interval={10,70,99,0};
 assert(c3_sched_plan_interval_select(&s,&interval,100,&out)&&out==60);
 interval.maximum=18;interval.minimum=8;
 assert(c3_sched_plan_interval_select(&s,&interval,100,&out)&&out==10);
 interval.maximum=17;assert(c3_sched_plan_interval_select(&s,&interval,100,&out)&&out==17);
 out=777;assert(!c3_sched_plan_interval_select(&s,&interval,0,&out)&&out==777);
 interval.exclude_tag=1;interval.quantum=4;interval.maximum=18;
 assert(c3_sched_plan_interval_select(&s,&interval,100,&out)&&out==16);
 c3_sched_plan_offset_t q={.period=20,.width=2,.exclude_tag=99};c3_sched_plan_offset_result_t r;
 assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&r.status==0&&r.offset==4&&r.offset_max==18);
 q.parity_raw=1;assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&r.offset==5);
 q.parity_raw=0;q.use_alternate_width=true;
 assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&r.offset==2);
 q.check_only=true;q.offset=1;
 assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&r.status==3&&r.conflict_id==id&&r.conflict_cookie==1);
 q.offset=4;assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&r.status==0);
 q.check_only=false;q.use_alternate_width=false;before=s;
 assert(!c3_sched_plan_offset_request(&s,&q,0,0,&r,&w)&&!memcmp(&s,&before,sizeof s));
 s.nodes[0].value.period=7;s.nodes[0].value.offset=3;s.time_msb=true;q.exclude_tag=1;
 assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w)&&s.nodes[0].value.offset==1&&!s.time_msb);
}
static void differential_checks(void)
{
 uint32_t rng=0x12345678;
 for(unsigned iteration=0;iteration<10000;iteration++) {
  rng=rng*1664525u+1013904223u;uint32_t period=1+(rng%20);
  rng=rng*1664525u+1013904223u;uint32_t peer=1+(rng%20);
  rng=rng*1664525u+1013904223u;uint32_t width=1+(rng%10);
  rng=rng*1664525u+1013904223u;uint32_t peer_width=1+(rng%10);
  rng=rng*1664525u+1013904223u;uint32_t offset=rng%period;
  rng=rng*1664525u+1013904223u;uint32_t phase=rng%peer;
  c3_sched_plan_t s,w;c3_sched_plan_init(&s,1);uint32_t id;
  c3_sched_plan_prefix_t n={.period=peer,.offset=phase,.opaque12=peer_width,.tag_raw=1};
  assert(c3_sched_plan_append(&s,1,&n,&id));
  c3_sched_plan_offset_t q={.period=period,.width=width,.offset=offset,.exclude_tag=99,.check_only=true};
  c3_sched_plan_offset_result_t r;
  assert(c3_sched_plan_offset_request(&s,&q,0,100,&r,&w));
  uint32_t base=period<peer?period:peer;bool conflict=base<width+peer_width;
  if(!conflict&&period%base==0&&peer%base==0)
   for(unsigned a=0;a<width;a++)for(unsigned b=0;b<peer_width;b++)
    if((offset+a)%base==(phase+b)%base)conflict=true;
  assert(r.status==(conflict?3u:0u));
 }
}

static void position_range(void)
{
 c3_sched_plan_t s;c3_sched_plan_init(&s,1);uint32_t id;
 c3_sched_plan_range_t q={.period=20,.width=2,.scan_mode=255,.exclude_tag=99,.low=0,.high=20};
 c3_sched_plan_range_result_t r;
 assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.status==0&&r.wrote&&r.low==0&&r.high==18);
 c3_sched_plan_prefix_t n={.period=20,.offset=0,.opaque12=4,.tag_raw=1};
 assert(c3_sched_plan_append(&s,1,&n,&id));
 assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.status==0&&r.low==4&&r.high==18);
 s.nodes[0].value.offset=8;
 assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.low==0&&r.high==6);
 q.low=8;assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.low==12&&r.high==20);
 q.low=0;q.exclude_tag=1;s.nodes[0].value.tag_raw=0x81;
 assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.low==0&&r.high==18);
 q.exclude_tag=99;s.nodes[0].value.opaque12=19;
 assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.status==3&&r.wrote&&r.low==0&&r.high==18);
 c3_sched_plan_range_result_t before=r;
 assert(!c3_sched_plan_position_range(&s,&q,0,&r)&&!memcmp(&r,&before,sizeof r));
 q.scan_mode=0;assert(c3_sched_plan_position_range(&s,&q,0,&r)&&r.status==0&&r.high==18);
 q.high=0;assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.status==3&&!r.wrote);
 q.period=0;q.width=0;assert(c3_sched_plan_position_range(&s,&q,100,&r)&&r.status==1&&!r.wrote);
}

static void request_composition(void)
{
 c3_sched_plan_t s,w,stage,before;c3_sched_plan_init(&s,1);uint32_t id;
 c3_sched_plan_prefix_t n={.period=20,.offset=0,.opaque12=4,.opaque16=19,.tag_raw=1};
 assert(c3_sched_plan_append(&s,1,&n,&id));
 c3_sched_plan_request_t q={.interval={20,20,99,0},.minimum_width=2,.maximum_width=4};
 c3_sched_plan_request_result_t r;
 assert(c3_sched_plan_request(&s,&q,0,100,&r,&stage,&w));
 assert(r.interval==20&&r.used_shorter_width&&r.offset.status==0&&r.offset.offset==4);
 before=s;c3_sched_plan_request_result_t old=r;
 assert(!c3_sched_plan_request(&s,&q,0,0,&r,&stage,&w));
 assert(!memcmp(&s,&before,sizeof s)&&!memcmp(&r,&old,sizeof r));
 assert(!c3_sched_plan_request(&s,&q,0,100,&r,&s,&w));
}
int main(void)
{
 c3_sched_plan_t s,before;assert(c3_sched_plan_init(&s,7));
 c3_sched_plan_prefix_t v={.period=7,.offset=3,.opaque12=0,.opaque16=0xdeadbeef,.tag_raw=0x1234,.priority_raw=9,.callback_raw=0x40001234};
 uint32_t id,a;bool removed;
 assert(c3_sched_plan_append(&s,1,&v,&a));
 v.period=10;v.offset=9;assert(c3_sched_plan_append(&s,2,&v,&id));
 v.period=UINT32_MAX;v.offset=UINT32_MAX-1;
 assert(c3_sched_plan_append(&s,3,&v,&id));
 assert(c3_sched_plan_wrap(&s));
 assert(s.nodes[0].value.offset==1); /*2^28 modulo7 =2*/
 assert(s.nodes[1].value.offset==3); /*2^28 modulo10 =6*/
 assert(s.nodes[2].value.offset==0xeffffffdu); /* RV32 overflow before remu */
 assert(s.nodes[0].value.opaque16==0xdeadbeef&&s.nodes[0].value.tag_raw==0x1234);
 before=s;assert(!c3_sched_plan_append(&s,1,&v,&id));assert(!memcmp(&before,&s,sizeof s));
 assert(!c3_sched_plan_remove(&s,6,1,&removed));assert(c3_sched_plan_remove(&s,7,2,&removed)&&removed);
 assert(s.nodes[0].id==a&&s.nodes[1].cookie==3);
 assert(c3_sched_plan_remove(&s,7,2,&removed)&&!removed);
 assert(c3_sched_plan_remove(&s,7,1,&removed)&&removed);
 assert(c3_sched_plan_remove(&s,7,3,&removed)&&removed);
 assert(c3_sched_plan_wrap(&s));
 for(unsigned i=0;i<8;i++)assert(c3_sched_plan_append(&s,i+1,&v,&id));
 before=s;assert(!c3_sched_plan_append(&s,9,&v,&id));assert(!memcmp(&before,&s,sizeof s));
 s.nodes[7].value.period=0;before=s;assert(!c3_sched_plan_wrap(&s));assert(!memcmp(&before,&s,sizeof s));
 uint8_t raw[29]={0};raw[5]=7;raw[9]=3;raw[21]=0x34;raw[22]=0x12;raw[23]=9;raw[25]=0x78;
 c3_sched_plan_prefix_t decoded={0},saved=decoded;
 for(unsigned n=0;n<28;n++){assert(!c3_sched_plan_decode(raw+1,n,&decoded));assert(!memcmp(&decoded,&saved,sizeof saved));}
 assert(c3_sched_plan_decode(raw+1,28,&decoded));assert(decoded.period==7&&decoded.offset==3&&decoded.tag_raw==0x1234&&decoded.callback_raw==0x78);
 c3_sched_plan_prefix_t candidate={.callback_raw=0x40001234,.priority_raw=10,.tag_raw=0xabcd};
 c3_sched_plan_prefix_t other={.callback_raw=0x40005678,.priority_raw=11,.tag_raw=0x1234};
 c3_sched_plan_notify_t notify;
 assert(c3_sched_plan_conflict_select(&candidate,&other,3,&notify));
 assert(notify.source==C3_PLAN_NOTIFY_OTHER&&notify.argument_raw==0x1234&&notify.target_raw==other.callback_raw);
 other.priority_raw=10;assert(c3_sched_plan_conflict_select(&candidate,&other,3,&notify));
 assert(notify.source==C3_PLAN_NOTIFY_CANDIDATE&&notify.argument_raw==0xabcd);
 other.priority_raw=9;assert(c3_sched_plan_conflict_select(&candidate,&other,3,&notify));assert(notify.source==C3_PLAN_NOTIFY_CANDIDATE);
 candidate.callback_raw=0;assert(c3_sched_plan_conflict_select(&candidate,&other,3,&notify));assert(notify.source==C3_PLAN_NOTIFY_OTHER);
 other.callback_raw=0;assert(c3_sched_plan_conflict_select(&candidate,&other,3,&notify));assert(notify.source==C3_PLAN_NOTIFY_NONE);
 assert(c3_sched_plan_conflict_select(&candidate,NULL,3,&notify)&&notify.source==C3_PLAN_NOTIFY_NONE);
 assert(c3_sched_plan_conflict_select(&candidate,&other,0,&notify)&&notify.source==C3_PLAN_NOTIFY_NONE);
 interval_offset();differential_checks();position_range();request_composition();
 puts("planner registry: PASS (append/remove, raw prefix, wrap phase, RV32 overflow, capacity and atomic refusal)");
}
