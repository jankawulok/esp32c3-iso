#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "c3_bis_profile.h"
#include "c3_bis_sdu_view.h"

esp_err_t audio_output_prepare(const c3_bis_profile_t *profile, uint8_t stream_channels);
void audio_output_finish(void);
bool audio_output_can_deliver(void);
void audio_output_deliver(const c3_bis_receiver_frame_t *frames, uint8_t channels);
bool audio_output_deliver_timed(const c3_bis_receiver_frame_t *frames,
                                uint8_t channels,
                                uint16_t counter,
                                uint64_t presentation_hus,
                                bool is_initial_frame,
                                bool *out_late);
void audio_output_set_volume(uint8_t volume, bool muted);
void audio_output_get_stats(uint32_t *valid, uint32_t *plc, uint32_t *errors);
void audio_output_check_health(void);
void audio_output_set_rate_ppm(int32_t ppm);
void audio_output_get_i2s_health(uint32_t *underruns, uint32_t *drops, int32_t *ppm, uint32_t *frac_writes);
void audio_output_get_i2s_phase(int32_t *last_us, int32_t *min_us, int32_t *max_us,
                                uint32_t *phase_drops, uint32_t *hw_underruns);
