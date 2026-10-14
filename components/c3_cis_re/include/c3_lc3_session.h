#pragma once
#include "c3_lc3_stereo.h"
/* Fixed task-owned session. Zero-initialize, keep alive until close succeeds.
 * Open/close vendor allocation is outside reception callbacks. Decode adds no
 * allocation; vendor decoder internals remain separately qualified. Packed
 * stereo SDU is L frame followed by R frame. Borrowed PCM until next decode.
 * Missing SDU conceals BOTH channels; duplicate filtering belongs upstream. */
typedef struct {
    c3_lc3_stereo_t decoder;
    uint8_t channels;
    uint16_t sdu_bytes;
} c3_lc3_session_t;
esp_audio_err_t c3_lc3_session_open(c3_lc3_session_t *,unsigned rate,
    unsigned channels,unsigned sdu_bytes);
c3_lc3_decode_result_t c3_lc3_session_decode(c3_lc3_session_t *,
    const uint8_t *payload,size_t length,bool valid,const int16_t **pcm,size_t *pcm_bytes);
esp_audio_err_t c3_lc3_session_close(c3_lc3_session_t *);
