#ifndef C3_LC3_STEREO_H
#define C3_LC3_STEREO_H
#include "c3_lc3_decoder.h"
/* Task-only component API. Caller pairs channels by SDU reference time first.
 * Open/close may allocate in vendor code; decode wrapper never allocates.
 * Static object, independent channel histories, interleaved16bitPCM L,R.
 * Output overwritten on next decode. No queue, clock, DMA or I2S ownership. */
#define C3_LC3_STEREO_INITIALIZER {0}
typedef struct {
    c3_lc3_decoder_t channel[2];
    int16_t pcm[2*C3_LC3_PCM_SAMPLES];
    uint16_t samples_per_channel;
} c3_lc3_stereo_t;
esp_audio_err_t c3_lc3_stereo_open(c3_lc3_stereo_t *state,
    unsigned rate, unsigned frame_bytes);
esp_audio_err_t c3_lc3_stereo_close(c3_lc3_stereo_t *state);
/* NULL channel means one lost frame -> independent PLC. Exact selected
 * frame_bytes required otherwise. Bit0/1 result = successful L/R decode/PLC;
 * failed channel rendered as zeros.0xff=bad arguments (no state advance).
 * Returned mask is decoder outcome, not RF validity. */
uint8_t c3_lc3_stereo_decode(c3_lc3_stereo_t *state,
    const uint8_t *left, size_t left_bytes, const uint8_t *right, size_t right_bytes);
#endif
