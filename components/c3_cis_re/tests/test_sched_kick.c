#include "c3_sched_kick.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static c3_sched_engine_t engine,saved_engine;
int main(void)
{
 for(unsigned a=0;a<256;a++)for(unsigned b=0;b<256;b++) {
  c3_sched_kick_result_t expected=a!=b?C3_SCHED_KICK_UNCERTAIN:a?C3_SCHED_KICK_SKIP_PENDING:C3_SCHED_KICK_COMPLETED;
  assert(c3_sched_kick_observation(a,b)==expected);
 }
 assert(c3_sched_kick_observation(256,256)==C3_SCHED_KICK_UNCERTAIN);
 assert(c3_sched_kick_observation(UINT32_MAX,0)==C3_SCHED_KICK_UNCERTAIN);
 assert(c3_sched_kick_observation(0,UINT32_MAX)==C3_SCHED_KICK_UNCERTAIN);
 c3_sched_dispatch_t dispatch={0},saved=dispatch;
 saved_engine=engine;
 assert(c3_sched_kick_native_poll(&dispatch,&engine,(c3_sched_dispatch_ticket_t){1,2,3},1,NULL)==C3_SCHED_KICK_REFUSED);
 assert(!memcmp(&dispatch,&saved,sizeof dispatch)&&!memcmp(&engine,&saved_engine,sizeof engine));
 assert(c3_sched_kick_native_poll(NULL,NULL,(c3_sched_dispatch_ticket_t){0},0,NULL)==C3_SCHED_KICK_REFUSED);
 puts("kick observation/OFF: PASS (65536 byte pairs; no native getter, clear, skip or state mutation)");
}
