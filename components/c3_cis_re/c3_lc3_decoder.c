#include "c3_lc3_decoder.h"

#include <string.h>

#include "decoder/esp_audio_dec.h"
#include "decoder/impl/esp_lc3_dec.h"

esp_audio_err_t c3_lc3_decoder_open(c3_lc3_decoder_t *decoder)
{
    return c3_lc3_decoder_open_profile(decoder, 48000, C3_LC3_FRAME_BYTES);
}

esp_audio_err_t c3_lc3_decoder_open_profile(c3_lc3_decoder_t *decoder,
                                          unsigned sample_rate, unsigned frame_bytes)
{
    esp_lc3_dec_cfg_t config = ESP_LC3_DEC_CONFIG_DEFAULT();

    if (decoder == NULL || decoder->handle != NULL ||
        (sample_rate != 16000 && sample_rate != 24000 && sample_rate != 48000) ||
        frame_bytes < 20 || frame_bytes > 155) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }

    config.sample_rate = sample_rate;
    config.channel = ESP_AUDIO_MONO;
    config.bits_per_sample = ESP_AUDIO_BIT16;
    config.frame_dms = 100u;
    config.nbyte = frame_bytes;
    config.is_cbr = true;
    config.len_prefixed = false;
    config.enable_plc = true;

    memset(decoder->pcm, 0, sizeof(decoder->pcm));
    decoder->decoded_frames = 0u;
    decoder->concealed_frames = 0u;
    decoder->decode_errors = 0u;
    decoder->frame_bytes = frame_bytes;
    decoder->pcm_samples = sample_rate / 100u;
    return esp_lc3_dec_open(&config, sizeof(config), &decoder->handle);
}

c3_lc3_decode_result_t c3_lc3_decoder_decode(
    c3_lc3_decoder_t *decoder, const uint8_t *encoded, size_t encoded_length,
    bool plc, const int16_t **pcm, size_t *pcm_bytes)
{
    esp_audio_dec_in_raw_t input = {0};
    esp_audio_dec_out_frame_t output = {0};
    esp_audio_dec_info_t info = {0};
    esp_audio_err_t result;

    if (decoder == NULL || pcm == NULL || pcm_bytes == NULL) {
        return C3_LC3_DECODE_BAD_ARGUMENT;
    }
    if (decoder->handle == NULL) {
        return C3_LC3_DECODE_NOT_OPEN;
    }
    if (plc) {
        if (encoded != NULL || encoded_length != 0u) {
            return C3_LC3_DECODE_BAD_ARGUMENT;
        }
    } else if (encoded == NULL) {
        return C3_LC3_DECODE_BAD_ARGUMENT;
    } else if (encoded_length != decoder->frame_bytes) {
        return C3_LC3_DECODE_BAD_FRAME_SIZE;
    }

    input.buffer = (uint8_t *)encoded;
    input.len = (uint32_t)encoded_length;
    input.frame_recover = plc ? ESP_AUDIO_DEC_RECOVERY_PLC : ESP_AUDIO_DEC_RECOVERY_NONE;
    output.buffer = (uint8_t *)decoder->pcm;
    output.len = sizeof(decoder->pcm);

    result = esp_lc3_dec_decode(decoder->handle, &input, &output, &info);
    if (result != ESP_AUDIO_ERR_OK) {
        decoder->decode_errors++;
        return C3_LC3_DECODE_CODEC_ERROR;
    }
    if (output.decoded_size != decoder->pcm_samples * sizeof(int16_t)) {
        decoder->decode_errors++;
        return C3_LC3_DECODE_BAD_OUTPUT_SIZE;
    }

    if (plc) {
        decoder->concealed_frames++;
    } else {
        decoder->decoded_frames++;
    }
    *pcm = decoder->pcm;
    *pcm_bytes = output.decoded_size;
    return C3_LC3_DECODE_OK;
}

esp_audio_err_t c3_lc3_decoder_close(c3_lc3_decoder_t *decoder)
{
    esp_audio_err_t result;

    if (decoder == NULL || decoder->handle == NULL) {
        return ESP_AUDIO_ERR_INVALID_PARAMETER;
    }
    result = esp_lc3_dec_close(decoder->handle);
    decoder->handle = NULL;
    return result;
}
