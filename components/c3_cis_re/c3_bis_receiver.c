#include "c3_bis_receiver.h"
#include "c3_bis_frame_sink.h"
#include <stdatomic.h>
static atomic_uint state, valid_frames, missing_frames;
static atomic_bool stop_requested, application_stop;
/* Nonblocking normal-task guard: a higher priority reader never spins while a
 * preempted writer owns the lock. Contention simply refuses this attempt. */
static atomic_flag selection_guard=ATOMIC_FLAG_INIT;
static bool selection_ready;
static c3_bis_receiver_selection_t selection;
bool c3_bis_receiver_select(uint32_t id,const c3_broadcast_source_t *source)
{
    if (id>0xffffff || (source && (source->address_type>1 || source->sid>15))) return false;
    if (atomic_flag_test_and_set_explicit(&selection_guard,memory_order_acquire)) return false;
    bool allowed=atomic_load_explicit(&state,memory_order_acquire)==C3_BIS_RECEIVER_IDLE;
    if (allowed) {
        selection=(c3_bis_receiver_selection_t){.broadcast_id=id,.source_filtered=source!=NULL};
        if (source) selection.source=*source;
        selection_ready=true;
    }
    atomic_flag_clear_explicit(&selection_guard,memory_order_release);
    return allowed;
}
bool c3_bis_receiver_select_first(void)
{
    if(atomic_flag_test_and_set_explicit(&selection_guard,memory_order_acquire)) return false;
    bool allowed=atomic_load_explicit(&state,memory_order_acquire)==C3_BIS_RECEIVER_IDLE;
    if(allowed) { selection=(c3_bis_receiver_selection_t){.first_available=true};selection_ready=true; }
    atomic_flag_clear_explicit(&selection_guard,memory_order_release);
    return allowed;
}
bool c3_bis_receiver_get_selection(c3_bis_receiver_selection_t *out)
{
    if (!out || atomic_flag_test_and_set_explicit(&selection_guard,memory_order_acquire)) return false;
    bool ready=selection_ready;
    if (ready) *out=selection;
    atomic_flag_clear_explicit(&selection_guard,memory_order_release);
    return ready;
}
bool c3_bis_receiver_source_matches(uint32_t id,const c3_broadcast_source_t *source)
{
    c3_bis_receiver_selection_t snapshot;
    return c3_bis_receiver_get_selection(&snapshot) &&
        c3_broadcast_source_match(id,source,snapshot.first_available ? id : snapshot.broadcast_id,
            snapshot.source_filtered ? &snapshot.source : NULL);
}
static c3_bis_receiver_frame_cb_t frame_callback;
static void *frame_context;
static c3_bis_receiver_lifecycle_cb_t lifecycle_callback;
static void *lifecycle_context;
bool c3_bis_frame_sink_init(c3_bis_frame_sink_t *sink,uint16_t bytes,
                          c3_bis_receiver_frame_cb_t callback,void *context)
{
    if (!sink || !bytes) return false;
    *sink=(c3_bis_frame_sink_t){.frame_bytes=bytes,.callback=callback,.context=context};
    return true;
}
bool c3_bis_frame_sink_accept(c3_bis_frame_sink_t *sink,
                            const c3_bis_receiver_frame_t *frame)
{
    if (!sink || !sink->frame_bytes) return false;
    if (!frame || (frame->valid ? (!frame->payload || frame->length!=sink->frame_bytes) :
                   (frame->payload!=NULL || frame->length!=0))) {
        ++sink->rejected;return false;
    }
    if (frame->valid) ++sink->valid;
    else ++sink->missing;
    if (sink->callback) sink->callback(frame,sink->context);
    return true;
}
void c3_bis_receiver_bind_lifecycle(c3_bis_receiver_lifecycle_cb_t callback,void *context)
{
    lifecycle_context=context;
    lifecycle_callback=callback;
}
static void lifecycle_notify(void)
{
    if (!lifecycle_callback) return;
    c3_bis_receiver_status_t status;
    c3_bis_receiver_get_status(&status);
    lifecycle_callback(&status,lifecycle_context);
}
void c3_bis_receiver_bind(c3_bis_receiver_frame_cb_t callback, void *context)
{
    frame_context=context;
    frame_callback=callback;
}
void c3_bis_receiver_dispatch(const c3_bis_sdu_delivery_t *delivery)
{
    c3_bis_receiver_frame_t frame;
    if (!c3_bis_sdu_view(delivery,&frame)) return;
    atomic_fetch_add_explicit(frame.valid ? &valid_frames : &missing_frames,1u,memory_order_relaxed);
    if (!frame_callback) return;
    frame_callback(&frame,frame_context);
}


bool c3_bis_receiver_delivery(c3_bis_delivery_sequence_t *sequence,
    const c3_bis_sdu_delivery_t *delivery,c3_bis_sequence_result_t *admission,
    uint16_t *missing)
{
    c3_bis_receiver_frame_t view;
    if (!sequence || !admission || !missing ||
        !c3_bis_sdu_view(delivery,&view)) return false;
    *admission=c3_bis_delivery_sequence_accept(sequence,delivery->sdu.counter,missing);
    if (*admission==C3_BIS_SEQUENCE_FORWARD) c3_bis_receiver_dispatch(delivery);
    return true;
}

bool c3_bis_receiver_request_start(void)
{
    if (atomic_flag_test_and_set_explicit(&selection_guard,memory_order_acquire)) return false;
    unsigned expected=C3_BIS_RECEIVER_IDLE;
    bool accepted=atomic_compare_exchange_strong_explicit(&state,&expected,
        C3_BIS_RECEIVER_START_PENDING,memory_order_acq_rel,memory_order_acquire);
    atomic_flag_clear_explicit(&selection_guard,memory_order_release);
    return accepted;
}
bool c3_bis_receiver_begin(void)
{
    unsigned expected=C3_BIS_RECEIVER_START_PENDING;
    if (atomic_load_explicit(&state,memory_order_acquire)!=expected) return false;
    /* Owner-only: initialize before publishing ACQUIRING, so a foreign stop
     * accepted after publication cannot be erased by session initialization. */
    atomic_store(&valid_frames,0u);
    atomic_store(&missing_frames,0u);
    atomic_store(&stop_requested,false);
    atomic_store(&application_stop,false);
    if (!atomic_compare_exchange_strong_explicit(&state,&expected,
        C3_BIS_RECEIVER_ACQUIRING,memory_order_acq_rel,memory_order_acquire)) return false;
    lifecycle_notify();
    return true;
}
void c3_bis_receiver_receiving(void)
{
    atomic_store_explicit(&state,C3_BIS_RECEIVER_RECEIVING,memory_order_release);
    lifecycle_notify();
}
void c3_bis_receiver_finish(bool clean)
{
    atomic_store_explicit(&state,clean ? C3_BIS_RECEIVER_IDLE : C3_BIS_RECEIVER_FAILED,memory_order_release);
    lifecycle_notify();
}
bool c3_bis_receiver_request_stop(void)
{
    unsigned current=atomic_load_explicit(&state,memory_order_acquire);
    if (current!=C3_BIS_RECEIVER_RECEIVING && current!=C3_BIS_RECEIVER_ACQUIRING) return false;
    atomic_store_explicit(&application_stop,true,memory_order_release);
    atomic_store_explicit(&stop_requested,true,memory_order_release);
    return true;
}
bool c3_bis_receiver_request_retire(void)
{
    unsigned current=atomic_load_explicit(&state,memory_order_acquire);
    if (current!=C3_BIS_RECEIVER_RECEIVING && current!=C3_BIS_RECEIVER_ACQUIRING) return false;
    atomic_store_explicit(&stop_requested,true,memory_order_release);
    return true;
}
bool c3_bis_receiver_application_stop_requested(void)
{ return atomic_load_explicit(&application_stop,memory_order_acquire); }
void c3_bis_receiver_stopping(void)
{
    atomic_store_explicit(&state,C3_BIS_RECEIVER_STOPPING,memory_order_release);
    lifecycle_notify();
}
bool c3_bis_receiver_stop_requested(void)
{
    if (!atomic_load_explicit(&stop_requested,memory_order_acquire)) return false;
    return true;
}
void c3_bis_receiver_get_status(c3_bis_receiver_status_t *out)
{
    if (!out) return;
    /* Independent atomics: diagnostic sample, not a transactional snapshot. */
    out->state=(c3_bis_receiver_state_t)atomic_load_explicit(&state,memory_order_acquire);
    out->valid_frames=atomic_load(&valid_frames);
    out->missing_frames=atomic_load(&missing_frames);
    out->stop_requested=atomic_load(&stop_requested);
}
