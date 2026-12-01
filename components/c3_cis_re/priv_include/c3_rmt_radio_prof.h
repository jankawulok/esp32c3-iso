#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t bursts;
    uint32_t symbols;
    uint32_t high_count;
    uint32_t low_count;
    uint32_t high_min_ns;
    uint32_t high_max_ns;
    uint32_t low_min_ns;
    uint32_t low_max_ns;
    uint64_t high_sum_ns;
    uint64_t low_sum_ns;
    uint32_t recent_symbols[16];
    uint8_t recent_count;
} c3_rmt_radio_prof_stats_t;

typedef struct {
    uint32_t nominal_ticks;
    uint32_t tol_ticks;
    uint32_t window_intervals;
    uint32_t tick_ps;
    uint64_t accum_ticks;
    int64_t win_err_ticks;
    uint64_t win_nom_ticks;
    uint32_t win_count;
    uint32_t total_intervals;
    uint32_t rejected_gaps;
    int32_t last_ppm;
    bool ppm_valid;
} c3_rmt_drift_t;

typedef struct {
    int prof_gpio;
    int prof_sig_idx;
    int drift_gpio;
    int drift_sig_idx;
    uint32_t iso_interval_us;
    uint32_t drift_window_intervals;
} c3_rmt_radio_config_t;

c3_rmt_radio_config_t c3_rmt_radio_default_config(uint32_t iso_interval_us);

void c3_rmt_prof_stats_reset(c3_rmt_radio_prof_stats_t *st);
void c3_rmt_prof_ingest_symbols(c3_rmt_radio_prof_stats_t *st, const uint32_t *symbols,
                                unsigned count, uint32_t tick_ps);

bool c3_rmt_drift_init(c3_rmt_drift_t *d, uint32_t nominal_interval_us,
                       uint32_t tick_ps, uint32_t window_intervals);
bool c3_rmt_drift_observe_ticks(c3_rmt_drift_t *d, uint32_t dt_ticks);
bool c3_rmt_drift_get_ppm(const c3_rmt_drift_t *d, int32_t *out_ppm);

bool c3_rmt_radio_prof_start(const c3_rmt_radio_config_t *cfg);
void c3_rmt_radio_prof_stop(void);
bool c3_rmt_radio_prof_get_ppm(int32_t *out_ppm);
void c3_rmt_radio_prof_get_stats(c3_rmt_radio_prof_stats_t *prof_out,
                                 c3_rmt_drift_t *drift_out);
