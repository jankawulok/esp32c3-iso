#include "c3_lc3_stereo.h"
#include <string.h>
esp_audio_err_t c3_lc3_stereo_open(c3_lc3_stereo_t *s,
    unsigned rate, unsigned bytes)
{
    if (!s || s->channel[0].handle || s->channel[1].handle)
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    esp_audio_err_t rc=c3_lc3_decoder_open_profile(&s->channel[0],rate,bytes);
    if (rc!=ESP_AUDIO_ERR_OK) return rc;
    rc=c3_lc3_decoder_open_profile(&s->channel[1],rate,bytes);
    if (rc!=ESP_AUDIO_ERR_OK) {
        (void)c3_lc3_decoder_close(&s->channel[0]);
        return rc;
    }
    s->samples_per_channel=(uint16_t)(rate/100u);
    memset(s->pcm,0,sizeof s->pcm);
    return ESP_AUDIO_ERR_OK;
}
esp_audio_err_t c3_lc3_stereo_close(c3_lc3_stereo_t *s)
{
    if (!s) return ESP_AUDIO_ERR_INVALID_PARAMETER;
    esp_audio_err_t result=ESP_AUDIO_ERR_OK;
    for (unsigned c=0;c<2;c++) {
        if (!s->channel[c].handle) continue;
        esp_audio_err_t rc=c3_lc3_decoder_close(&s->channel[c]);
        if (rc!=ESP_AUDIO_ERR_OK) result=rc;
    }
    s->samples_per_channel=0;
    return result;
}
uint8_t c3_lc3_stereo_decode(c3_lc3_stereo_t *s,
    const uint8_t *left, size_t left_bytes, const uint8_t *right, size_t right_bytes)
{
    if (!s || !s->samples_per_channel || s->samples_per_channel>C3_LC3_PCM_SAMPLES)
        return 0xff;
    const uint8_t *input[2]={left,right};
    size_t length[2]={left_bytes,right_bytes};
    for (unsigned c=0;c<2;c++) {
        if (!s->channel[c].handle ||
            s->channel[c].pcm_samples!=s->samples_per_channel ||
            (!input[c] && length[c]) ||
            (input[c] && length[c]!=s->channel[c].frame_bytes)) return 0xff;
    }
    uint8_t result=0;
    for (unsigned c=0;c<2;c++) {
        const int16_t *pcm=NULL; size_t bytes=0;
        bool ok=c3_lc3_decoder_decode(&s->channel[c],input[c],length[c],
            input[c]==NULL,&pcm,&bytes)==C3_LC3_DECODE_OK;
        if (ok) result |= (uint8_t)(1u<<c);
        for (unsigned i=0;i<s->samples_per_channel;i++)
            s->pcm[2*i+c]=ok?pcm[i]:0;
    }
    return result;
}
