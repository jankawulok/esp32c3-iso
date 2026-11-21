#pragma once
#include "c3_bis_sdu_view.h"
#include <stdbool.h>
#include <stdint.h>
/* Share a time slice with the receive owner, below the I2S task. */
#define SAMPLE_DECODE_TASK_PRIORITY 5u

/* Task-only, single producer; copies borrowed frames into fixed storage.
 * Decode receives borrowed views valid only until it returns.
 * finish must succeed before codec/I2S close or storage reuse. */
typedef void (*sample_decode_fn)(const c3_bis_receiver_frame_t *,uint8_t);
bool sample_decode_begin(sample_decode_fn decode);
/* Single producer only. A free slot remains available until its next offer. */
bool sample_decode_can_accept(void);
bool sample_decode_offer(const c3_bis_receiver_frame_t *frames,uint8_t channels);
bool sample_decode_finish(void);
