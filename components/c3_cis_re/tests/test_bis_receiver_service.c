#include "c3_bis_receiver_service.h"
#include <assert.h>
static unsigned prepares,runs,rearms,completes,disables,notifications;
static bool rearm_ok=true,queue_restart,request_stop,request_retire;
static void prepare(uint32_t session,void *context)
{ assert(context==&runs);assert(session==++prepares);assert(!c3_bis_receiver_select(7,NULL)); }
static bool run(void *context)
{ assert(context==&runs);++runs;c3_bis_receiver_receiving();
  if(request_stop) assert(c3_bis_receiver_request_stop());
  if(request_retire) assert(c3_bis_receiver_request_retire());
  c3_bis_receiver_stopping();return true; }
static bool rearm(void *context)
{ assert(context==&runs);++rearms;return rearm_ok; }
static void complete(uint32_t session,bool clean,void *context)
{ assert(context==&runs);assert(clean);assert(session==++completes); }
static void disable(void *context)
{ assert(context==&runs);++disables; }
static void lifecycle(const c3_bis_receiver_status_t *s,void *context)
{
 assert(context==&runs);
 const c3_bis_receiver_state_t order[]={C3_BIS_RECEIVER_ACQUIRING,C3_BIS_RECEIVER_RECEIVING,
 C3_BIS_RECEIVER_STOPPING,C3_BIS_RECEIVER_IDLE};
 if(s->state!=C3_BIS_RECEIVER_FAILED) assert(s->state==order[notifications%4]);
 ++notifications;
 if(s->state==C3_BIS_RECEIVER_IDLE && queue_restart) {
  queue_restart=false;assert(c3_bis_receiver_request_start());
 }
}
static unsigned waits;
static bool wait_start(void *context)
{
 assert(context==&runs);++waits;
 c3_bis_receiver_status_t s;c3_bis_receiver_get_status(&s);
 assert(s.state==C3_BIS_RECEIVER_IDLE && s.stop_requested);
 request_stop=false;
 return c3_bis_receiver_request_start();
}
int main(void)
{
 c3_broadcast_source_t source={.address={1,2,3,4,5,6},.address_type=0,.sid=3};
 c3_bis_receiver_selection_t selected={.broadcast_id=42};
 assert(!c3_bis_receiver_get_selection(&selected) && selected.broadcast_id==42);
 assert(c3_bis_receiver_select(0x123456,&source));
 source.address[0]=99; /* Caller storage is not retained. */
 assert(c3_bis_receiver_get_selection(&selected) && selected.source.address[0]==1);
 assert(!c3_bis_receiver_select(0x1000000,NULL));
 assert(c3_bis_receiver_get_selection(&selected) && selected.broadcast_id==0x123456);
 assert(c3_bis_receiver_source_matches(0x123456,&selected.source));
 assert(!c3_bis_receiver_source_matches(0x654321,&selected.source));
 assert(c3_bis_receiver_select(0x123456,NULL));
 assert(c3_bis_receiver_source_matches(0x123456,&source));

 c3_bis_receiver_backend_t b={prepare,run,rearm,complete,disable};
 assert(!c3_bis_receiver_service_run(NULL,&runs,2));
 c3_bis_receiver_bind_lifecycle(lifecycle,&runs);
 assert(c3_bis_receiver_request_start());
 assert(!c3_bis_receiver_select(0x654321,NULL));
 assert(c3_bis_receiver_service_run(&b,&runs,2));
 assert(runs==2 && rearms==1 && disables==1 && notifications==8);
 prepares=runs=completes=rearms=disables=0;queue_restart=true;
 assert(c3_bis_receiver_request_start());
 assert(!c3_bis_receiver_select(0x654321,NULL));
 assert(c3_bis_receiver_service_run(&b,&runs,2));
 assert(runs==2 && rearms==1 && disables==1 && !queue_restart);
 prepares=runs=completes=rearms=disables=0;request_stop=true;
 assert(c3_bis_receiver_request_start());
 assert(c3_bis_receiver_service_run_until_stop(&b,&runs,0));
 assert(runs==1 && rearms==0 && completes==1 && disables==1);
 c3_bis_receiver_status_t stopped;c3_bis_receiver_get_status(&stopped);
 assert(stopped.state==C3_BIS_RECEIVER_IDLE && stopped.stop_requested);
 prepares=runs=completes=rearms=disables=0;request_stop=false;
 assert(c3_bis_receiver_request_start());
 assert(c3_bis_receiver_service_run_until_stop(&b,&runs,2));
 assert(runs==2 && rearms==1 && disables==1);
 prepares=runs=completes=rearms=disables=0;request_stop=true;
 assert(c3_bis_receiver_request_start());
 assert(c3_bis_receiver_service_run_controlled(&b,&runs,2,wait_start));
 assert(waits==1 && runs==2 && rearms==1 && disables==2);
 prepares=runs=completes=rearms=disables=0;request_retire=true;
 assert(c3_bis_receiver_request_start());
 assert(c3_bis_receiver_service_run_controlled(&b,&runs,2,wait_start));
 assert(waits==1 && runs==2 && rearms==1 && disables==1);
 assert(!c3_bis_receiver_application_stop_requested());
 request_retire=false;
 prepares=runs=completes=rearms=disables=0;rearm_ok=false;
 assert(c3_bis_receiver_request_start());
 assert(!c3_bis_receiver_service_run(&b,&runs,0));
 assert(runs==1 && rearms==1 && disables==1);
 c3_bis_receiver_status_t s;c3_bis_receiver_get_status(&s);
 assert(s.state==C3_BIS_RECEIVER_FAILED && !c3_bis_receiver_request_start());
}
