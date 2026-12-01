#pragma once
#include "c3_bis_plan.h"
#include <stdbool.h>
#include <stdint.h>

#define C3_RMT_SEQ_MAX_HOPS 16u
#define C3_RMT_SEQ_MIN_DELAY_US 2u
#define C3_RMT_SEQ_MAX_DELAY_US 65534u
#define C3_RMT_SEQ_MAX_LOOPS 1023u

typedef struct {
    uint32_t delay_us;
    uint16_t tag;
    uint8_t bis;
    uint8_t copy;
    uint8_t channel;
} c3_rmt_seq_hop_t;

typedef struct {
    uint32_t symbols[C3_RMT_SEQ_MAX_HOPS + 1u];
    c3_rmt_seq_hop_t hops[C3_RMT_SEQ_MAX_HOPS];
    uint8_t count;
    uint16_t loop_count;
    bool valid;
} c3_rmt_seq_program_t;

typedef struct {
    uint32_t starts;
    uint32_t hops_fired;
    uint32_t done_events;
    uint32_t loop_events;
    uint32_t errors;
    uint32_t last_hop_us;
    uint32_t min_hop_us;
    uint32_t max_hop_us;
    uint8_t active_hop;
    bool running;
} c3_rmt_seq_stats_t;

typedef void (*c3_rmt_seq_hop_cb_t)(unsigned hop_index, const c3_rmt_seq_hop_t *hop,
                                    unsigned loop_iter, void *ctx);

bool c3_rmt_seq_encode_delay_us(uint32_t delay_us, uint32_t pulse_us, uint32_t *out_word);
bool c3_rmt_seq_build_program(const c3_rmt_seq_hop_t *hops, unsigned count,
                              uint16_t loop_count, c3_rmt_seq_program_t *out);
bool c3_rmt_seq_build_bis_subevents(uint32_t lead_us, const c3_bis_plan_t *bis1,
                                    const c3_bis_plan_t *bis2, uint32_t iso_interval_us,
                                    uint16_t loop_count, c3_rmt_seq_program_t *out);

bool c3_rmt_seq_init(int debug_gpio, c3_rmt_seq_hop_cb_t cb, void *ctx);
bool c3_rmt_seq_start(const c3_rmt_seq_program_t *prog);
void c3_rmt_seq_stop(void);
void c3_rmt_seq_deinit(void);
void c3_rmt_seq_get_stats(c3_rmt_seq_stats_t *out);
