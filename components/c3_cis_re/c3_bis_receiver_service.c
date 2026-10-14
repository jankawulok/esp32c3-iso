#include "c3_bis_receiver_service.h"
#include <stddef.h>
static bool service_run(const c3_bis_receiver_backend_t *b,
                        void *context,uint32_t max_sessions,bool exit_on_stop,
                        bool (*wait_start)(void *))
{
    if (!b || !b->prepare || !b->run || !b->rearm || !b->complete || !b->disable) return false;
    for(uint32_t session=1u;;++session) {
        if (!c3_bis_receiver_begin()) { b->disable(context); return false; }
        b->prepare(session,context);
        bool clean=b->run(context);
        bool requested_stop=c3_bis_receiver_application_stop_requested();
        c3_bis_receiver_finish(clean);
        b->complete(session,clean,context);
        c3_bis_receiver_status_t completed;
        c3_bis_receiver_get_status(&completed);
        if (completed.state==C3_BIS_RECEIVER_FAILED) {
            b->disable(context);return false;
        }
        if (!clean || (exit_on_stop && requested_stop && !wait_start) ||
            (max_sessions && session==max_sessions)) {
            b->disable(context);
            return clean;
        }
        if (requested_stop && wait_start) {
            b->disable(context);
            /* Keep the owner alive, but do no discovery while stopped.
             * Application queues START_PENDING; no automatic restart here. */
            if (!wait_start(context)) return true;
        }
        bool queued=requested_stop && wait_start ? false : c3_bis_receiver_request_start();
        if (!queued) {
            c3_bis_receiver_status_t status;
            c3_bis_receiver_get_status(&status);
            /* A completion callback/application may have queued the next
             * session already. Only this service consumes that request. */
            queued=status.state==C3_BIS_RECEIVER_START_PENDING;
        }
        if (!queued || !b->rearm(context)) {
            b->disable(context);
            c3_bis_receiver_finish(false);
            return false;
        }
    }
}
bool c3_bis_receiver_service_run(const c3_bis_receiver_backend_t *b,
                                void *context,uint32_t max_sessions)
{ return service_run(b,context,max_sessions,false,NULL); }
bool c3_bis_receiver_service_run_until_stop(const c3_bis_receiver_backend_t *b,
                                           void *context,uint32_t max_sessions)
{ return service_run(b,context,max_sessions,true,NULL); }

bool c3_bis_receiver_service_run_controlled(const c3_bis_receiver_backend_t *b,
    void *context,uint32_t max_sessions,bool (*wait_start)(void *))
{
    if (!wait_start) return false;
    return service_run(b,context,max_sessions,true,wait_start);
}
