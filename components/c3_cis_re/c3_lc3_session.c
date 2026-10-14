#include "c3_lc3_session.h"
esp_audio_err_t c3_lc3_session_open(c3_lc3_session_t *s,unsigned rate,
    unsigned channels,unsigned bytes)
{
    if (!s || s->channels || s->decoder.channel[0].handle ||
        s->decoder.channel[1].handle || (channels!=1u && channels!=2u) ||
        !bytes || bytes>310u || bytes%channels) return ESP_AUDIO_ERR_INVALID_PARAMETER;
    esp_audio_err_t rc=channels==2u ? c3_lc3_stereo_open(&s->decoder,rate,bytes/2u) :
        c3_lc3_decoder_open_profile(&s->decoder.channel[0],rate,bytes);
    if (rc==ESP_AUDIO_ERR_OK) { s->channels=channels;s->sdu_bytes=bytes; }
    return rc;
}
c3_lc3_decode_result_t c3_lc3_session_decode(c3_lc3_session_t *s,
    const uint8_t *payload,size_t length,bool valid,const int16_t **pcm,size_t *bytes)
{
    if (!pcm || !bytes) return C3_LC3_DECODE_BAD_ARGUMENT;
    *pcm=NULL;*bytes=0;
    if (!s || (s->channels!=1u && s->channels!=2u)) return C3_LC3_DECODE_NOT_OPEN;
    if (valid ? (!payload || length!=s->sdu_bytes) : (payload || length))
        return C3_LC3_DECODE_BAD_FRAME_SIZE;
    if (s->channels==1u) return c3_lc3_decoder_decode(&s->decoder.channel[0],
        payload,length,!valid,pcm,bytes);
    unsigned n=s->sdu_bytes/2u;
    uint8_t mask=c3_lc3_stereo_decode(&s->decoder,payload,valid?n:0,
        valid?payload+n:NULL,valid?n:0);
    if (mask!=3u) return mask==0xffu ? C3_LC3_DECODE_BAD_ARGUMENT : C3_LC3_DECODE_CODEC_ERROR;
    *pcm=s->decoder.pcm;*bytes=s->decoder.samples_per_channel*4u;
    return C3_LC3_DECODE_OK;
}
esp_audio_err_t c3_lc3_session_close(c3_lc3_session_t *s)
{
    if (!s) return ESP_AUDIO_ERR_INVALID_PARAMETER;
    esp_audio_err_t rc=c3_lc3_stereo_close(&s->decoder);
    if (rc==ESP_AUDIO_ERR_OK) { s->channels=0;s->sdu_bytes=0; }
    return rc;
}
