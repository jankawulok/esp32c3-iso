#pragma once
#include "c3_bis_playout_model.h"
#include "c3_bis_rate_center.h"
#include "c3_bis_pcm_tracking.h"
/* Pure bounded feedback policy. Caller must establish uninterrupted DMA sample
 * counting and a valid source timeline. No driver/MMIO calls or allocation. */
typedef struct {
    c3_playout_shadow_t control;
    c3_bis_rate_center_t center;
    uint64_t window_start_us,last_sample_us;
    int64_t error_sum;
    uint32_t generation,count,max_uncertainty,windows,rejected,fault_reason;
    int32_t baseline_us,command_ppm;
    bool baseline_valid,faulted;
} c3_bis_rate_feedback_t;
bool c3_bis_rate_feedback_init(c3_bis_rate_feedback_t *,uint32_t generation);
/* One-second means, >=20 samples; initial mean establishes a constant DMA/IRQ
 * offset, not acoustic phase. +/-100ppm, <=1ppm/window via existing PI model.
 * Optional slow-center mode learns over15s; at most15ppm per completed window.
 * False leaves command output unchanged. Faulted state retains last command. */
bool c3_bis_rate_feedback_sample(c3_bis_rate_feedback_t *,uint32_t generation,
    uint64_t local_us,int32_t error_us,uint32_t uncertainty_us,bool valid,int32_t *command_ppm);
/* Continuous physical I2S sample count vs a nearby source frame reference.
 * Does not infer which PCM bytes DMA read. Fixed48k profile, +/-100ms horizon. */
bool c3_bis_rate_physical_target(const c3_bis_pcm_tag_t *,uint32_t generation,
    uint64_t origin_sample,uint32_t eof_ordinal,uint64_t *target_hus);
