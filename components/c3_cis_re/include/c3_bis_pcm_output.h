#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
/* Single producer normal decode task; fixed ring, borrowed PCM copied on push.
 * Driver allocation only at first begin. Clock drift/presentation sync pending. */
esp_err_t c3_bis_pcm_output_begin(unsigned rate,unsigned channels);
bool c3_bis_pcm_output_push(const int16_t *pcm,size_t bytes);
esp_err_t c3_bis_pcm_output_end(void);

/* Owner-task runtime log; advisory atomic snapshots, cumulative since begin.
 * underruns counts10ms silence writes when the PCM queue was empty, not proven
 * DMA starvation. No log in writer/ISR; call at a low cadence from normal task. */
void c3_bis_pcm_output_log_progress(void);

/* Single-producer task advisory; enables bounded backpressure before push.
 * Not an ISR API and not a DMA presentation timestamp. */
bool c3_bis_pcm_output_can_push(void);
