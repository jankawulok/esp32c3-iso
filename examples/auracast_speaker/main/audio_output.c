#include "audio_output.h"

#include <string.h>

#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
#include "c3_bis_pcm_output.h"
#include "c3_lc3_decoder.h"
#include "c3_lc3_stereo.h"
#endif

static uint8_t s_volume = 200u;
static bool s_muted = false;
static uint32_t s_valid_frames = 0u;
static uint32_t s_plc_frames = 0u;
static uint32_t s_decode_errors = 0u;

#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
static union {
    c3_lc3_decoder_t mono;
    c3_lc3_stereo_t stereo;
} s_dec;
static int16_t s_pcm_scaled[C3_LC3_PCM_SAMPLES * 2u];
static bool s_mono_open = false;
static bool s_stereo_open = false;
static bool s_i2s_open = false;

static void scale_and_push_pcm(const int16_t *src, size_t sample_count)
{
    if (!src || sample_count == 0u || sample_count > (C3_LC3_PCM_SAMPLES * 2u)) {
        return;
    }
    uint8_t vol = __atomic_load_n(&s_volume, __ATOMIC_RELAXED);
    bool muted = __atomic_load_n(&s_muted, __ATOMIC_RELAXED);

    if (muted || vol == 0u) {
        memset(s_pcm_scaled, 0, sample_count * sizeof(int16_t));
    } else if (vol == 255u) {
        memcpy(s_pcm_scaled, src, sample_count * sizeof(int16_t));
    } else {
        int32_t gain = (int32_t)vol;
        for (size_t i = 0; i < sample_count; i++) {
            s_pcm_scaled[i] = (int16_t)(((int32_t)src[i] * gain) / 255);
        }
    }
    (void)c3_bis_pcm_output_push(s_pcm_scaled, sample_count * sizeof(int16_t));
}
#endif

void audio_output_set_volume(uint8_t volume, bool muted)
{
    __atomic_store_n(&s_volume, volume, __ATOMIC_RELAXED);
    __atomic_store_n(&s_muted, muted, __ATOMIC_RELAXED);
}

void audio_output_get_stats(uint32_t *valid, uint32_t *plc, uint32_t *errors)
{
    if (valid) {
        *valid = __atomic_load_n(&s_valid_frames, __ATOMIC_RELAXED);
    }
    if (plc) {
        *plc = __atomic_load_n(&s_plc_frames, __ATOMIC_RELAXED);
    }
    if (errors) {
        *errors = __atomic_load_n(&s_decode_errors, __ATOMIC_RELAXED);
    }
}

void audio_output_check_health(void)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    if (s_i2s_open) {
        c3_bis_pcm_output_check_health();
    }
#endif
}

void audio_output_set_rate_ppm(int32_t ppm)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY && C3_CIS_RE_I2S_STREAM_FRACTIONAL
    if (s_i2s_open) {
        (void)c3_bis_pcm_output_set_rate_ppm(ppm);
    }
#else
    (void)ppm;
#endif
}

void audio_output_get_i2s_health(uint32_t *underruns, uint32_t *drops, int32_t *ppm, uint32_t *frac_writes)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    c3_bis_pcm_output_get_health(underruns, drops, ppm, frac_writes);
#else
    if (underruns) {
        *underruns = 0u;
    }
    if (drops) {
        *drops = 0u;
    }
    if (ppm) {
        *ppm = 0;
    }
    if (frac_writes) {
        *frac_writes = 0u;
    }
#endif
}

esp_err_t audio_output_prepare(const c3_bis_profile_t *profile, uint8_t stream_channels)
{
    __atomic_store_n(&s_valid_frames, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&s_plc_frames, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&s_decode_errors, 0u, __ATOMIC_RELAXED);

    if (!profile || stream_channels == 0u || stream_channels > 2u) {
        return ESP_ERR_INVALID_ARG;
    }

#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    audio_output_finish();
    memset(&s_dec, 0, sizeof(s_dec));

    bool use_stereo = (stream_channels == 2u) || (profile->channels == 2u);
    uint8_t out_channels = use_stereo ? 2u : 1u;

    if (use_stereo) {
        if (c3_lc3_stereo_open(&s_dec.stereo, profile->sample_rate_hz,
                               profile->frame_bytes) != ESP_AUDIO_ERR_OK) {
            return ESP_FAIL;
        }
        s_stereo_open = true;
    } else {
        if (c3_lc3_decoder_open_profile(&s_dec.mono, profile->sample_rate_hz,
                                        profile->frame_bytes) != ESP_AUDIO_ERR_OK) {
            return ESP_FAIL;
        }
        s_mono_open = true;
    }

    if (c3_bis_pcm_output_begin(profile->sample_rate_hz, out_channels) != ESP_OK) {
        audio_output_finish();
        return ESP_FAIL;
    }
    s_i2s_open = true;
#else
    (void)stream_channels;
#endif
    return ESP_OK;
}

void audio_output_finish(void)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    if (s_i2s_open) {
        (void)c3_bis_pcm_output_end();
        s_i2s_open = false;
    }
    if (s_mono_open) {
        (void)c3_lc3_decoder_close(&s_dec.mono);
        s_mono_open = false;
    }
    if (s_stereo_open) {
        (void)c3_lc3_stereo_close(&s_dec.stereo);
        s_stereo_open = false;
    }
#endif
}

bool audio_output_can_deliver(void)
{
#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    return c3_bis_pcm_output_can_push();
#else
    return true;
#endif
}

void audio_output_deliver(const c3_bis_receiver_frame_t *frames, uint8_t channels)
{
    if (!frames || channels == 0u || channels > 2u) {
        return;
    }

    for (uint8_t c = 0; c < channels; c++) {
        if (frames[c].valid) {
            __atomic_add_fetch(&s_valid_frames, 1u, __ATOMIC_RELAXED);
        } else {
            __atomic_add_fetch(&s_plc_frames, 1u, __ATOMIC_RELAXED);
        }
    }

#if !C3_CIS_RE_NATIVE_PAYLOAD_ONLY
    if (s_stereo_open) {
        const uint8_t *left = NULL;
        size_t left_len = 0u;
        const uint8_t *right = NULL;
        size_t right_len = 0u;

        if (channels == 2u) {
            if (frames[0].valid) {
                left = frames[0].payload;
                left_len = frames[0].length;
            }
            if (frames[1].valid) {
                right = frames[1].payload;
                right_len = frames[1].length;
            }
        } else {
            uint16_t fb = s_dec.stereo.channel[0].frame_bytes;
            if (frames[0].valid && frames[0].payload && frames[0].length == (2u * fb)) {
                left = frames[0].payload;
                left_len = fb;
                right = frames[0].payload + fb;
                right_len = fb;
            }
        }

        uint8_t res = c3_lc3_stereo_decode(&s_dec.stereo, left, left_len, right, right_len);
        if (res == 0xffu) {
            __atomic_add_fetch(&s_decode_errors, 1u, __ATOMIC_RELAXED);
        } else if (s_dec.stereo.samples_per_channel > 0u) {
            scale_and_push_pcm(s_dec.stereo.pcm,
                               (size_t)s_dec.stereo.samples_per_channel * 2u);
        }
        return;
    }

    if (s_mono_open) {
        const int16_t *pcm = NULL;
        size_t pcm_bytes = 0u;
        const uint8_t *enc = frames[0].valid ? frames[0].payload : NULL;
        size_t enc_len = frames[0].valid ? frames[0].length : 0u;
        c3_lc3_decode_result_t res = c3_lc3_decoder_decode(
            &s_dec.mono, enc, enc_len, !frames[0].valid, &pcm, &pcm_bytes);
        if (res == C3_LC3_DECODE_OK && pcm && pcm_bytes > 0u) {
            scale_and_push_pcm(pcm, pcm_bytes / sizeof(int16_t));
        } else {
            __atomic_add_fetch(&s_decode_errors, 1u, __ATOMIC_RELAXED);
        }
    }
#endif
}
