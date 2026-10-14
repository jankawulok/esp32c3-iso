#ifndef C3_LC3_DECODER_H
#define C3_LC3_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_audio_types.h"

/* Initial profile: mono 48 kHz, 16-bit PCM, 10 ms frames, 40-byte CBR LC3. */
#define C3_LC3_FRAME_BYTES 40u
#define C3_LC3_PCM_SAMPLES 480u
#define C3_LC3_PCM_BYTES (C3_LC3_PCM_SAMPLES * sizeof(int16_t))
#define C3_LC3_DECODER_INITIALIZER {0}

typedef enum {
    C3_LC3_DECODE_OK = 0,
    C3_LC3_DECODE_BAD_ARGUMENT,
    C3_LC3_DECODE_NOT_OPEN,
    C3_LC3_DECODE_BAD_FRAME_SIZE,
    C3_LC3_DECODE_CODEC_ERROR,
    C3_LC3_DECODE_BAD_OUTPUT_SIZE,
} c3_lc3_decode_result_t;

/*
 * Own this object in static storage and call init/decode/close from one normal
 * task. Initialize with C3_LC3_DECODER_INITIALIZER. Decoder open happens once outside the packet path. The encoded frame
 * is borrowed only for the duration of decode; PCM is written into this fixed
 * buffer. This adapter makes no per-frame allocation itself; whether the
 * vendor decoder allocates internally during decode is not established here.
 */
typedef struct {
    void *handle;
    int16_t pcm[C3_LC3_PCM_SAMPLES];
    uint32_t decoded_frames;
    uint32_t concealed_frames;
    uint32_t decode_errors;
    uint16_t frame_bytes, pcm_samples;
} c3_lc3_decoder_t;

esp_audio_err_t c3_lc3_decoder_open(c3_lc3_decoder_t *decoder);
/* Public codec configuration; mono10ms, fixed PCM capacity, frame<=155bytes. */
esp_audio_err_t c3_lc3_decoder_open_profile(c3_lc3_decoder_t *decoder,
                                          unsigned sample_rate, unsigned frame_bytes);

/* With plc=true, encoded may be NULL and encoded_length must be zero. */
c3_lc3_decode_result_t c3_lc3_decoder_decode(
    c3_lc3_decoder_t *decoder, const uint8_t *encoded, size_t encoded_length,
    bool plc, const int16_t **pcm, size_t *pcm_bytes);

esp_audio_err_t c3_lc3_decoder_close(c3_lc3_decoder_t *decoder);

#endif
