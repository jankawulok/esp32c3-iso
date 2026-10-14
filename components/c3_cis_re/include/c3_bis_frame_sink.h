#pragma once
#include "c3_bis_receiver.h"
/* Application-owned fixed state; all operations serialized on receiver task.
 * Callback/frame/payload are borrowed for callback duration only. Callback
 * must not block or allocate. Missing frames have NULL payload and zero length. */
typedef struct {
    c3_bis_receiver_frame_cb_t callback;
    void *context;
    uint32_t valid, missing, rejected;
    uint16_t frame_bytes;
} c3_bis_frame_sink_t;
bool c3_bis_frame_sink_init(c3_bis_frame_sink_t *sink, uint16_t frame_bytes,
                          c3_bis_receiver_frame_cb_t callback, void *context);
/* False rejects malformed input without forwarding it. NULL callback permits
 * counts-only use. No queue, copy, decoder or diagnostic dependencies. */
bool c3_bis_frame_sink_accept(c3_bis_frame_sink_t *sink,
                            const c3_bis_receiver_frame_t *frame);
