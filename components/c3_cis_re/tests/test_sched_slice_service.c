#include "c3_sched_slice_entry_native.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
typedef struct {c3_sched_slice_service_t service;c3_sched_slice_t slice;unsigned guard,pub,restart,fail_guard,fail_pub;bool fail_restart,mutate,reenter,mutate_restart;} fixture;
static bool guard(void *p){fixture *f=p;return ++f->guard!=f->fail_guard;}
static bool publish(void *p)
{fixture *f=p;f->pub++;if(f->mutate&&f->pub==2)f->slice.revision++;return f->pub!=f->fail_pub;}
static bool restart(void *p)
{
 fixture *f=p;f->restart++;if(f->mutate_restart)f->slice.revision++;
 if(f->reenter){uintptr_t r[4]={0};assert(c3_sched_slice_service_run(&f->service,C3_SLICE_ENTRY_COMPUTE,r)==C3_SLICE_SERVICE_FAULT);}
 return !f->fail_restart;
}
static void init(fixture *f)
{
 memset(f,0,sizeof *f);assert(c3_sched_slice_init(&f->slice,4,10,22500));
 c3_sched_slice_service_driver_t d={f,guard,publish,restart};assert(c3_sched_slice_service_init(&f->service,&f->slice,&d));
}
int main(void)
{
 fixture f;uintptr_t r[4]={2,100,0,0};init(&f);
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_DONE);
 assert(f.pub==2&&!f.restart&&f.slice.foreground_raw==100&&f.service.completed==1);
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_DONE);
 assert(f.pub==5&&f.restart==1&&f.service.completed==2&&!f.service.busy);
 init(&f);c3_sched_slice_t before=f.slice;r[0]=258;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_REFUSED);
 assert(!f.guard&&!f.pub&&!memcmp(&f.slice,&before,sizeof before));r[0]=2;
 for(unsigned i=1;i<=2;i++) {
  init(&f);f.fail_pub=i;
  assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_FAULT);
  assert(f.service.uncertain&&!f.service.busy&&!f.service.completed);
  assert(f.slice.foreground_raw==(i==1?UINT32_MAX:100));
  assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_REFUSED);
 }
 for(unsigned i=1;i<=3;i++) {
  init(&f);f.fail_guard=i;
  assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_FAULT);
  assert(f.service.uncertain);
 }
 init(&f);f.fail_restart=true;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_FAULT);
 assert(f.restart==1&&f.pub==2&&f.slice.foreground_raw==UINT32_MAX);
 init(&f);f.fail_pub=3;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_FAULT);
 assert(f.restart==1&&f.pub==3);
 init(&f);f.mutate=true;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_ADD,r)==C3_SLICE_SERVICE_FAULT);
 init(&f);f.reenter=true;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_FAULT);
 assert(f.service.uncertain&&!f.service.completed);
 init(&f);f.mutate_restart=true;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_FAULT);
 for(unsigned i=4;i<=5;i++) {
  init(&f);f.fail_guard=i;
  assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_FG_REMOVE,r)==C3_SLICE_SERVICE_FAULT);
 }
 for(unsigned op=C3_SLICE_ENTRY_COMPUTE;op<=C3_SLICE_ENTRY_PER_REMOVE;op++) {
  init(&f);r[0]=(op==C3_SLICE_ENTRY_FG_ADD||op==C3_SLICE_ENTRY_FG_REMOVE)?2:3;r[1]=1;r[2]=32;r[3]=1250;
  assert(c3_sched_slice_service_run(&f.service,(c3_sched_slice_entry_operation_t)op,r)==C3_SLICE_SERVICE_DONE);
  assert(f.pub==((op==C3_SLICE_ENTRY_FG_REMOVE)?3:2)&&f.service.completed==1);
 }
 init(&f);f.slice.generation++;assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_COMPUTE,r)==C3_SLICE_SERVICE_REFUSED);
 assert(!f.pub&&!f.guard);
 init(&f);f.service.completed=UINT32_MAX;
 assert(c3_sched_slice_service_run(&f.service,C3_SLICE_ENTRY_COMPUTE,r)==C3_SLICE_SERVICE_REFUSED);
 assert(!f.pub&&!f.guard);
 assert(!c3_sched_slice_service_init(&f.service,(void *)&f.service,&f.service.driver));
 c3_sched_slice_entry_native_t native={0},oldnative=native;
 c3_sched_slice_entry_targets_t targets,oldtargets;memset(&targets,0xa5,sizeof targets);oldtargets=targets;
 assert(!c3_sched_slice_entry_native_targets(&targets));assert(!memcmp(&targets,&oldtargets,sizeof targets));
 assert(!c3_sched_slice_entry_native_bind(&native,&targets));assert(!memcmp(&targets,&oldtargets,sizeof targets));
 assert(!memcmp(&native,&oldnative,sizeof native));
 puts("slice service: PASS (publication order, restart, retained failures, reentry)");return 0;
}
