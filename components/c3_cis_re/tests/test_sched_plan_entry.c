#include "c3_sched_plan_entry_native.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
 c3_sched_plan_t plan;c3_sched_plan_entry_t entry;
 c3_sched_plan_entry_driver_t driver;c3_sched_plan_native_hook_t hook;
 uint8_t node[28],other[28],query[32];uintptr_t regs[6];uint32_t origins[2],coarse;
 uintptr_t conflict;unsigned guard,pubs,writes,notifies,refreshes,fail_pub;
 bool fail_write,fail_notify,reenter,modify_node;uint32_t target,tag;
} fixture;
static void put(uint8_t *p,uint32_t x){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(x>>(8*i));}
static uint32_t get(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static bool guard(void *p){((fixture *)p)->guard++;return true;}
static bool now(void *p,uint32_t *n){*n=((fixture *)p)->coarse;return true;}
static bool publish(void *p,uintptr_t conflict){fixture *f=p;f->conflict=conflict;return ++f->pubs!=f->fail_pub;}
static bool write_query(void *p,const c3_sched_plan_native_proposal_t *v,const uint8_t after[32])
{fixture *f=p;f->writes++;assert(!memcmp(v->expected,f->query,v->length));memcpy(f->query,after,v->length);return !f->fail_write;}
static bool refresh(void *p,uintptr_t cookie,uint8_t out[28])
{fixture *f=p;assert(cookie==0x1000);f->refreshes++;memcpy(out,f->node,28);return true;}
static bool notify(void *p,uintptr_t cookie,uint32_t target,uint32_t tag)
{
 fixture *f=p;assert(cookie==0x1000||cookie==0x2000);f->notifies++;f->target=target;f->tag=tag;
 if(f->modify_node&&cookie==0x1000)put(f->node+8,10);
 if(f->reenter)assert(c3_sched_plan_entry_run(&f->entry,C3_PLAN_ENTRY_WRAP,f->regs,f->origins,NULL,0,NULL)==C3_PLAN_ENTRY_FAULT);
 return !f->fail_notify;
}
static void init(fixture *f,c3_sched_plan_set_profile_t profile)
{
 memset(f,0,sizeof *f);assert(c3_sched_plan_init(&f->plan,7));
 f->driver=(c3_sched_plan_entry_driver_t){f,guard,now,publish,write_query,refresh,notify};
 f->hook=(c3_sched_plan_native_hook_t){.installed_target=0x40380000,.body_target=0x40380000,.body={0x01,0x45,0x82,0x80}};
 assert(c3_sched_plan_entry_init(&f->entry,&f->plan,&f->driver,4096,profile));
 put(f->node+4,16);put(f->node+8,2);put(f->node+12,4);put(f->node+16,4);f->node[20]=1;f->node[22]=5;put(f->node+24,0x40380002);
 f->regs[0]=f->origins[0]=0x1000;
}
static void peer(fixture *f)
{
 memcpy(f->other,f->node,28);f->other[20]=2;f->other[22]=4;put(f->other+24,0x40380004);
 c3_sched_plan_prefix_t v;assert(c3_sched_plan_decode(f->other,28,&v));uint32_t id;assert(c3_sched_plan_append(&f->plan,0x2000,&v,&id));
}
static c3_sched_plan_entry_result_t run(fixture *f,c3_sched_plan_entry_operation_t op,unsigned n)
{return c3_sched_plan_entry_run(&f->entry,op,f->regs,f->origins,n?(op==C3_PLAN_ENTRY_SET||op==C3_PLAN_ENTRY_CONFLICT?f->node:f->query):NULL,n,&f->hook);}
int main(void)
{
 fixture f;
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);assert(run(&f,C3_PLAN_ENTRY_SET,28)==C3_PLAN_ENTRY_DONE&&f.plan.count==1&&f.notifies==0&&f.refreshes==1);
 f.regs[0]=0;assert(run(&f,C3_PLAN_ENTRY_REMOVE,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==0&&f.plan.count==1);
 f.regs[0]=0x1000;assert(run(&f,C3_PLAN_ENTRY_REMOVE,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==1&&!f.plan.count);
 assert(run(&f,C3_PLAN_ENTRY_REMOVE,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==0);
 f.regs[0]=0;assert(run(&f,C3_PLAN_ENTRY_REMOVE,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==0&&!f.plan.count);
 init(&f,C3_PLAN_SET_ROM_COMBINED);peer(&f);
 assert(run(&f,C3_PLAN_ENTRY_CONFLICT,28)==C3_PLAN_ENTRY_DONE&&f.entry.status==3&&f.conflict==0x2000&&f.notifies==1&&f.target==0x40380002&&f.tag==1&&f.plan.count==1);
 assert(run(&f,C3_PLAN_ENTRY_SET,28)==C3_PLAN_ENTRY_DONE&&f.plan.count==2&&f.notifies==2);
 f.regs[0]=0x2000;assert(run(&f,C3_PLAN_ENTRY_REMOVE,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==1&&f.conflict==0x2000); /* opaque stale pointer */
 init(&f,C3_PLAN_SET_ROM_COMBINED);peer(&f);f.modify_node=true;
 assert(run(&f,C3_PLAN_ENTRY_SET,28)==C3_PLAN_ENTRY_DONE&&f.plan.nodes[1].value.offset==10);
 init(&f,C3_PLAN_SET_ROM_COMBINED);peer(&f);f.node[22]=1;
 assert(run(&f,C3_PLAN_ENTRY_CONFLICT,28)==C3_PLAN_ENTRY_DONE&&f.target==0x40380004&&f.tag==2);
 init(&f,C3_PLAN_SET_ROM_COMBINED);peer(&f);f.fail_notify=true;
 assert(run(&f,C3_PLAN_ENTRY_CONFLICT,28)==C3_PLAN_ENTRY_FAULT&&f.entry.uncertain&&f.plan.count==1);
 init(&f,C3_PLAN_SET_ROM_COMBINED);peer(&f);f.reenter=true;
 assert(run(&f,C3_PLAN_ENTRY_CONFLICT,28)==C3_PLAN_ENTRY_FAULT&&f.entry.uncertain);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);peer(&f);uint32_t old=f.plan.nodes[0].value.offset;
 assert(run(&f,C3_PLAN_ENTRY_WRAP,0)==C3_PLAN_ENTRY_DONE&&f.plan.nodes[0].value.offset==((old+16u)-(0x10000000u%16u))%16u);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);f.regs[0]=16;f.regs[1]=4;f.regs[2]=2;f.regs[3]=1;
 assert(run(&f,C3_PLAN_ENTRY_OFFSET_MAX,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==1);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);put(f.query,8);put(f.query+4,16);f.query[18]=3;
 assert(run(&f,C3_PLAN_ENTRY_INTERVAL,24)==C3_PLAN_ENTRY_DONE&&get(f.query+20)==15);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);put(f.query,16);put(f.query+4,16);put(f.query+8,4);put(f.query+12,4);
 assert(run(&f,C3_PLAN_ENTRY_REQUEST,32)==C3_PLAN_ENTRY_DONE&&f.entry.status==0&&get(f.query+20)==16&&f.writes==1);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);put(f.query+20,16);put(f.query+8,4);f.regs[0]=0;f.regs[2]=0x1000;
 assert(run(&f,C3_PLAN_ENTRY_OFFSET,32)==C3_PLAN_ENTRY_DONE&&f.entry.status==0);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);peer(&f);put(f.query,16);put(f.query+4,4);put(f.query+8,2);f.query[12]=1;
 assert(run(&f,C3_PLAN_ENTRY_CHK,14)==C3_PLAN_ENTRY_DONE&&f.entry.status==3&&f.conflict==0x2000);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);f.regs[0]=1;f.regs[1]=0;f.regs[2]=16;f.regs[3]=4;f.regs[4]=f.origins[0]=0x1000;f.regs[5]=f.origins[1]=0x2000;f.query[2]=15;
 assert(run(&f,C3_PLAN_ENTRY_POSITION,4)==C3_PLAN_ENTRY_DONE&&f.entry.status==0);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);f.fail_pub=2;
 assert(run(&f,C3_PLAN_ENTRY_SET,28)==C3_PLAN_ENTRY_FAULT&&f.plan.count==1&&f.entry.uncertain);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);put(f.query,8);put(f.query+4,16);f.fail_write=true;
 assert(run(&f,C3_PLAN_ENTRY_INTERVAL,24)==C3_PLAN_ENTRY_FAULT&&f.entry.uncertain);
 init(&f,C3_PLAN_SET_ARCHIVE_APPEND);unsigned calls=f.guard;
 assert(run(&f,C3_PLAN_ENTRY_DEFAULT_HOOK,0)==C3_PLAN_ENTRY_DONE&&f.entry.status==0&&f.guard==calls+1&&!f.pubs);
 c3_sched_plan_entry_native_t native={0},old_native=native;c3_sched_plan_entry_native_targets_t targets,saved;memset(&targets,0xa5,sizeof targets);saved=targets;
 assert(!c3_sched_plan_entry_native_targets(&targets)&&!memcmp(&targets,&saved,sizeof targets));
 assert(!c3_sched_plan_entry_native_bind(&native,&targets)&&!memcmp(&native,&old_native,sizeof native)&&!memcmp(&targets,&saved,sizeof targets));
 puts("planner entry service: PASS (eleven routes, query masks, profiles, tag notification, retained faults)");return 0;
}
