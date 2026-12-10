#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "c3_bis_pcm_tracking.h"
/* Single producer normal decode task; fixed ring, borrowed PCM copied on push.
 * Driver allocation only at first begin. Optional timestamped startup and
 * guarded experimental rate feedback are controlled by build options. */
esp_err_t c3_bis_pcm_output_begin(unsigned rate,unsigned channels);
bool c3_bis_pcm_output_push(const int16_t *pcm,size_t bytes);
/* Task-only, same PCM ownership as push. Estimated presentation in controller
 * HUS. Optional presentation-start mode schedules initial TX enable; optional
 * rate feedback uses the sample timeline. This is not a calibrated DAC timestamp. */
bool c3_bis_pcm_output_push_timed(const int16_t *pcm,size_t bytes,
    uint16_t counter,uint64_t presentation_hus,bool plc);
esp_err_t c3_bis_pcm_output_end(void);
/* Explicit recovery primitive, NOT called automatically by shadow timing.
 * Call only from the sole PCM producer, with owner/end calls serialized.
 * Discards queued PCM, waits for the writer to park, then disables TX.
 * An in-flight write may finish before parking; this is not instant DAC mute.
 * On success call begin() to clear DMA to silence/start a new generation,
 * then push fresh reanchored frames. Timed startup applies only when enabled.
 * On timeout/error stop and inspect; do not restart or reuse the output. */
esp_err_t c3_bis_pcm_output_abort_for_reanchor(void);

/* Owner-task runtime log; advisory atomic snapshots, cumulative since begin.
 * underruns counts10ms silence writes when the PCM queue was empty, not proven
 * DMA starvation. No log in writer/ISR; call at a low cadence from normal task. */
void c3_bis_pcm_output_log_progress(void);
void c3_bis_pcm_output_log_summary(void);
void c3_bis_pcm_output_check_health(void);

/* Single-producer task advisory; enables bounded backpressure before push.
 * Not an ISR API and not a DMA presentation timestamp. */
bool c3_bis_pcm_output_can_push(void);

#if C3_CIS_RE_I2S_STREAM_FRACTIONAL
bool c3_bis_pcm_output_set_rate_ppm(int32_t ppm);
#endif
void c3_bis_pcm_output_get_health(uint32_t *out_underruns,uint32_t *out_drops,
                                  int32_t *out_ppm,uint32_t *out_frac_writes);
uint32_t c3_bis_pcm_output_get_hw_underruns(void);
void c3_bis_pcm_output_get_hw_diag(uint32_t *out_eof_min_us,uint32_t *out_eof_max_us,
                                   uint32_t *out_eof_late,uint32_t out_zero_drop[2]);
void c3_bis_pcm_output_get_phase(int32_t *out_last_us,int32_t *out_min_us,
                                 int32_t *out_max_us,uint32_t *out_phase_drops);
