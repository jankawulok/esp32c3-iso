#include "c3_bis_receiver_owner.h"
#include <stddef.h>
static void prepare(uint32_t session,void *context)
{
    c3_bis_receiver_owner_t *o=context;
    o->ready=o->ops.prepare(session,o->context);
    c3_bis_receiver_bind(o->ready ? o->frame : NULL,o->ready ? o->context : NULL);
}
static bool run(void *context)
{
    c3_bis_receiver_owner_t *o=context;
    return o->ready && o->ops.run(o->context);
}
static bool rearm(void *context)
{
    c3_bis_receiver_owner_t *o=context;
    return o->ops.rearm(o->context);
}
static void complete(uint32_t session,bool clean,void *context)
{
    c3_bis_receiver_owner_t *o=context;
    c3_bis_receiver_bind(NULL,NULL);
    bool receipt=o->ops.complete(session,clean,o->context);
    o->ready=false;
    if(!receipt) c3_bis_receiver_finish(false);
}
static void disable(void *context)
{
    c3_bis_receiver_owner_t *o=context;
    o->ops.disable(o->context);
}
bool c3_bis_receiver_owner_init(c3_bis_receiver_owner_t *o,
    const c3_bis_receiver_owner_ops_t *ops,c3_bis_receiver_frame_cb_t frame,void *context)
{
    if(!o || !ops || !ops->prepare || !ops->run || !ops->rearm ||
       !ops->complete || !ops->disable || !frame) return false;
    c3_bis_receiver_owner_t value={.ops=*ops,.frame=frame,.context=context,
        .backend={.prepare=prepare,.run=run,.rearm=rearm,.complete=complete,.disable=disable}};
    *o=value;
    return true;
}

static bool wait_for_start(void *context)
{
    c3_bis_receiver_owner_t *o=context;
    return o->wait_start && o->wait_start(o->context);
}
bool c3_bis_receiver_owner_run(c3_bis_receiver_owner_t *o,
    c3_bis_owner_mode_t mode,uint32_t max_sessions,bool (*wait_start)(void *))
{
    if(!o || o->backend.prepare!=prepare || o->backend.run!=run ||
        o->backend.rearm!=rearm || o->backend.complete!=complete ||
        o->backend.disable!=disable) return false;
    switch(mode) {
    case C3_BIS_OWNER_AUTOMATIC:
        return !wait_start && c3_bis_receiver_service_run(&o->backend,o,max_sessions);
    case C3_BIS_OWNER_UNTIL_STOP:
        return !wait_start && c3_bis_receiver_service_run_until_stop(&o->backend,o,max_sessions);
    case C3_BIS_OWNER_CONTROLLED:
        o->wait_start=wait_start;
        return wait_start && c3_bis_receiver_service_run_controlled(&o->backend,o,max_sessions,wait_for_start);
    default:return false;
    }
}

bool c3_bis_receiver_start(const c3_bis_receiver_start_t *s,
    c3_bis_receiver_start_stage_t *stage)
{
    if(!stage) return false;
    *stage=C3_BIS_START_ARGUMENT;
    if(!s || s->mode>C3_BIS_OWNER_CONTROLLED || s->mode<C3_BIS_OWNER_AUTOMATIC ||
        ((s->mode==C3_BIS_OWNER_CONTROLLED)!=!!s->wait_start)) return false;
    c3_bis_receiver_owner_t owner;
    if(!c3_bis_receiver_owner_init(&owner,s->ops,s->frame,s->context)) return false;
    *stage=C3_BIS_START_STATE;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    if(status.state!=C3_BIS_RECEIVER_IDLE) return false;
    *stage=C3_BIS_START_INITIALIZE;
    if(s->initialize && !s->initialize(s->context)) return false;
    *stage=C3_BIS_START_REQUEST;
    if(!c3_bis_receiver_request_start()) return false;
    c3_bis_receiver_bind_lifecycle(s->lifecycle,s->context);
    *stage=C3_BIS_START_SERVICE;
    bool clean=c3_bis_receiver_owner_run(&owner,s->mode,s->max_sessions,s->wait_start);
    /* Terminal transition has already been delivered. Do not retain a borrowed
     * lifecycle context after this blocking entry returns. Backend ownership
     * itself is never reset here, including on failed cleanup. */
    c3_bis_receiver_bind_lifecycle(NULL,NULL);
    if(clean) *stage=C3_BIS_START_CLEAN;
    return clean;
}
