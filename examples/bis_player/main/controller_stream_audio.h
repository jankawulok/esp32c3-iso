#pragma once
#include "c3_bis_timing.h"
#include <stdbool.h>
#include <stdint.h>
/* Experimental controller stereo stream: two BISes, 48kHz, BASE frame_bytes (20..128B), 10ms. */
bool controller_stream_audio_begin(unsigned frame_bytes, const c3_bis_timing_t *timing);
void controller_stream_audio_allow_start(void);
void controller_stream_audio_get_stats(uint32_t *frames, uint32_t valid[2],
    uint32_t plc[2], uint32_t *dropped, uint32_t *avg_dec_us, uint32_t *max_dec_us);
#if C3_SAMPLE_CONTROLLER_AUDIO
bool controller_stream_audio_is_stopped(void);
void controller_stream_audio_poll_health(void);
#else
static inline bool controller_stream_audio_is_stopped(void) { return true; }
static inline void controller_stream_audio_poll_health(void) {}
#endif
