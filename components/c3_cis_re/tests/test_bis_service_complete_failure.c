#include "c3_bis_receiver_service.h"
#include <assert.h>
static unsigned disabled,rearmed;
static void prepare(uint32_t session,void *context) { (void)context;assert(session==1); }
static bool run(void *context) { (void)context;return true; }
static bool rearm(void *context) { (void)context;++rearmed;return true; }
static void complete(uint32_t session,bool clean,void *context)
{ (void)context;assert(session==1 && clean);c3_bis_receiver_finish(false); }
static void disable(void *context) { (void)context;++disabled; }
int main(void)
{
    c3_bis_receiver_backend_t backend={prepare,run,rearm,complete,disable};
    assert(c3_bis_receiver_request_start());
    assert(!c3_bis_receiver_service_run(&backend,0,0));
    assert(disabled==1 && rearmed==0);
    c3_bis_receiver_status_t s;c3_bis_receiver_get_status(&s);
    assert(s.state==C3_BIS_RECEIVER_FAILED && !c3_bis_receiver_request_start());
}
