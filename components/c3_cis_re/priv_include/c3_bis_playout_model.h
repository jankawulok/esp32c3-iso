#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Pure task-side models. No driver/controller calls, MMIO or live callers. */
#define C3_PLAYOUT_DMA_MAX 8u
typedef struct {
    uint32_t epoch, filled;
    uint64_t first_sample;
    bool leased, known;
} c3_playout_dma_slot_t;
typedef struct {
    c3_playout_dma_slot_t slot[C3_PLAYOUT_DMA_MAX];
    uint32_t generation, block_samples;
    unsigned slots;
} c3_playout_dma_model_t;
bool c3_playout_dma_init(c3_playout_dma_model_t *,uint32_t generation,unsigned slots,unsigned block_samples);
/* Explicit commit evidence required. A token is invalidated by every EOF.
 * This models observed writes, never infers private driver buffer selection. */
bool c3_playout_dma_lease(const c3_playout_dma_model_t *,unsigned slot,uint32_t *token);
bool c3_playout_dma_commit(c3_playout_dma_model_t *,unsigned slot,uint32_t generation,uint32_t token,
    unsigned offset,unsigned samples,uint64_t first_sample);
/* Always retires/invalidates previous contents; false means unknown completion.
 * Output unchanged for unknown data, invalid generation or malformed input. */
bool c3_playout_dma_eof(c3_playout_dma_model_t *,uint32_t generation,unsigned slot,uint64_t *first_sample);

typedef struct {
    uint64_t wrap_hus, raw_hus, extended_hus, local_us, span_hus, span_us;
    uint32_t generation, uncertainty_us;
    bool initialized, ready;
} c3_playout_clock_map_t;
bool c3_playout_clock_init(c3_playout_clock_map_t *,uint32_t generation,uint64_t wrap_hus);
/* Bracketed read times are monotonic ESP microseconds. Reject wide brackets,
 * backwards/ambiguous controller time, implausible drift and short baselines.
 * Rejected samples do not modify the fitted map. */
bool c3_playout_clock_observe(c3_playout_clock_map_t *,uint64_t raw_hus,uint64_t before_us,uint64_t after_us);
/* At most2seconds extrapolation; uncertainty includes bracket + drift allowance.
 * This is an estimated local time, never a calibrated DAC timestamp. */
bool c3_playout_clock_project(const c3_playout_clock_map_t *,uint64_t raw_hus,
    uint64_t *local_us,uint32_t *uncertainty_us);

typedef struct {
    uint32_t generation;
    int32_t integral_ppm, command_ppm;
    int64_t integral_millippm;
    uint64_t last_us;
    bool initialized;
    /* Latched on phase/time discontinuity; only a new PCM generation clears it.
     * Owner must rebuffer/reanchor before changing generation, never merely
     * relabel the same DMA timeline. This model performs no mute or reset. */
    bool reacquire_required;
} c3_playout_shadow_t;
/* Fixed-point shadow PI; +/-100ppm and1ppm/update are conservative simulation
 * parameters, not C3 hardware qualification. Positive error means output late.
 * Invalid/uncertain samples and discontinuities freeze/reset learning. */
bool c3_playout_shadow_observe(c3_playout_shadow_t *,uint32_t generation,uint64_t now_us,
    int32_t phase_error_us,uint32_t uncertainty_us,bool chronology_valid,int32_t *command_ppm);

/* Candidate completion error relative to a mapped estimated target. No DAC
 * delay/read-start guard is implied. Outputs unchanged on failed admission. */
bool c3_playout_candidate_error(const c3_playout_clock_map_t *,uint32_t generation,
    uint64_t target_hus,uint32_t eof_local_us,uint64_t now_us,
    int32_t *error_us,uint32_t *uncertainty_us);

/* Initial presentation target from one bracketed controller-clock read.
 * No drift estimate or DAC calibration. Admit only 4.0ms..35ms future lead,
 * <=50us read bracket, one half-wrap horizon. Output unchanged on rejection. */
bool c3_playout_start_target(uint64_t target_hus,uint64_t now_hus,uint64_t wrap_hus,
    uint64_t before_us,uint64_t after_us,uint64_t *local_target_us);

/* Only after a complete consecutive lookahead PCM frame is retained: smaller
 *2ms startup lead is admitted; clock bracket and maximum horizon unchanged. */
bool c3_playout_start_target_buffered(uint64_t target_hus,uint64_t now_hus,uint64_t wrap_hus,
 uint64_t before_us,uint64_t after_us,uint64_t *local_target_us);

/* Stream-fractional PI + feedforward phase servo (200 ms / 20-frame cadence).
 * Pulls residual startup offset and crystal drift smoothly to 0 us within
 * [-100, +100] ppm with bounded slew and bumpless feedforward handoff. */
typedef struct {
    int32_t ff_ppm;
    int32_t integral_milli;
    int32_t command_ppm;
    int64_t err_sum_us;
    uint32_t err_count;
    bool initialized;
} c3_playout_phase_servo_t;
void c3_playout_phase_servo_init(c3_playout_phase_servo_t *);
void c3_playout_phase_servo_set_ff(c3_playout_phase_servo_t *,int32_t ff_ppm);
bool c3_playout_phase_servo_observe(c3_playout_phase_servo_t *,int32_t err_us,int32_t *command_ppm);
