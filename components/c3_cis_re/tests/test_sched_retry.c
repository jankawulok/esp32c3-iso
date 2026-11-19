#include "c3_sched_retry.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_sched_key_t add(c3_sched_bridge_t *b,uintptr_t cookie,uint64_t at,unsigned priority)
{
 c3_sched_bridge_t w;c3_sched_key_t k;
 c3_iso_sched_request_t q={.start_hus=at,.duration_hus=1000,.priority=(uint8_t)priority};
 assert(c3_sched_bridge_admit(b,C3_SCHED_ACL,cookie,&q,0,0,0,0,0,&k,&w));return k;
}
static c3_sched_event_t *lookup(c3_sched_bridge_t *b,c3_sched_key_t k)
{for(unsigned i=0;i<C3_ISO_SCHED_CAPACITY;i++)if(b->events.events[i].used&&b->events.events[i].key.id==k.id)return &b->events.events[i];assert(0);return NULL;}
static void setup(c3_sched_bridge_t *b,c3_sched_retry_metadata_t m[3],c3_sched_key_t *inserted)
{
 c3_sched_bridge_t w;assert(c3_sched_bridge_init(b,4));
 (void)add(b,1,10000,5);c3_sched_key_t a=add(b,2,20000,5),d=add(b,3,30000,5);
 assert(c3_sched_bridge_cancel(b,a,&w));assert(c3_sched_bridge_cancel(b,d,&w));
 *inserted=add(b,4,20000,9);
 m[0]=(c3_sched_retry_metadata_t){d,0x4031,0};
 m[1]=(c3_sched_retry_metadata_t){*inserted,0,0};
 m[2]=(c3_sched_retry_metadata_t){a,0x4031,0};
}
static void reinsertion(void)
{
 c3_sched_bridge_t b;c3_sched_retry_metadata_t m[3];c3_sched_key_t inserted;
 c3_sched_retry_workspace_t w;c3_sched_retry_result_t r;
 setup(&b,m,&inserted);c3_iso_shadow_node_t prefix=b.calendar.pending[0];
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_OK);
 assert(c3_sched_bridge_valid(&b));assert(b.calendar.count==4&&!b.calendar.cancel_count);
 assert(!memcmp(&prefix,&b.calendar.pending[0],sizeof prefix));
 assert(r.count==2&&r.reinserted==2&&!r.software_interrupt_needed);
 /* Metadata order is irrelevant; output follows original deferred FIFO. */
 assert(r.updates[0].key.id==m[2].key.id&&r.updates[1].key.id==m[0].key.id);
 for(unsigned i=0;i<2;i++) {
  assert(r.updates[i].options==0x4021&&r.updates[i].priority==6&&r.updates[i].reinserted);
  assert(lookup(&b,r.updates[i].key)->timing.priority==6);
  assert(lookup(&b,r.updates[i].key)->timing.start_hus/625u==r.updates[i].coarse);
 }
}
static void retention_and_active(void)
{
 c3_sched_bridge_t b;c3_sched_retry_metadata_t m[3];c3_sched_key_t inserted;
 c3_sched_retry_workspace_t w;c3_sched_retry_result_t r;
 setup(&b,m,&inserted);
 /* Keep the prefix as an independently active, programmer-owned record. */
 b.calendar.active=b.calendar.pending[0];b.calendar.event_live=true;
 b.calendar.arbiter_owned=true;b.calendar.programmer_owned=true;
 b.calendar.pending[0]=b.calendar.pending[1];b.calendar.count--;
 c3_sched_key_t active={b.events.generation,b.calendar.active.id};
 lookup(&b,active)->owners=C3_SCHED_OWNER_ARBITER|C3_SCHED_OWNER_PROGRAMMER;
 assert(c3_sched_bridge_valid(&b));c3_sched_event_t saved=*lookup(&b,active);
 m[2].options=0x803f;m[2].latest_coarse=32; /* shift exceeds original coarse */
 m[0].options=0; /* ineligible */
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_OK);
 assert(r.reinserted==0&&r.software_interrupt_needed&&b.calendar.cancel_count==2);
 assert(r.updates[0].options==0x802f&&r.updates[0].priority==20&&!r.updates[0].reinserted);
 assert(r.updates[0].coarse>32); /* failed retry still writes tentative time */
 assert(lookup(&b,r.updates[0].key)->timing.priority==20);
 assert(r.updates[1].options==0&&r.updates[1].priority==5);
 assert(!memcmp(&saved,lookup(&b,active),sizeof saved));
 assert(c3_sched_bridge_valid(&b));
 /* A second pass ages the still-deferred item again rather than restoring it. */
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<r.count;j++)if(m[i].key.id==r.updates[j].key.id)m[i].options=r.updates[j].options;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_OK);
 assert(r.updates[0].options==0x801f&&r.updates[0].priority==35);
}
static void refusal(void)
{
 c3_sched_bridge_t b,original;c3_sched_retry_metadata_t m[3];c3_sched_key_t inserted;
 c3_sched_retry_workspace_t w;c3_sched_retry_result_t r,rs;
 setup(&b,m,&inserted);original=b;memset(&r,0x5a,sizeof r);rs=r;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_UNKNOWN,&r,&w)==C3_SCHED_RETRY_UNSUPPORTED);
 assert(!memcmp(&b,&original,sizeof b)&&!memcmp(&r,&rs,sizeof r));
 m[0].key=m[2].key;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_INVALID);
 assert(!memcmp(&b,&original,sizeof b)&&!memcmp(&r,&rs,sizeof r));
 setup(&b,m,&inserted);original=b;
 assert(c3_sched_retry_apply(&b,inserted,m,2,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_INVALID);
 assert(!memcmp(&b,&original,sizeof b));
 m[0].latest_coarse=0x10000000;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_INVALID);
 assert(!memcmp(&b,&original,sizeof b));
 setup(&b,m,&inserted);b.calendar.dispatch_open=true;original=b;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_INVALID);
 assert(!memcmp(&b,&original,sizeof b));
 setup(&b,m,&inserted);lookup(&b,m[2].key)->owners|=C3_SCHED_OWNER_PROGRAMMER;original=b;
 assert(c3_sched_retry_apply(&b,inserted,m,3,C3_SCHED_RETRY_PASS_ROM_REV3,&r,&w)==C3_SCHED_RETRY_INVALID);
 assert(!memcmp(&b,&original,sizeof b));
}
int main(void){reinsertion();retention_and_active();refusal();puts("scheduler retry bridge: PASS");}
