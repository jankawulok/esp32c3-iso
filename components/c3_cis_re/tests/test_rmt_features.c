#include "c3_rmt_radio_prof.h"
#include "c3_rmt_sequencer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_encode_delay_boundaries(void)
{
    uint32_t w = 0u;
    assert(!c3_rmt_seq_encode_delay_us(0u, 10u, &w));
    assert(!c3_rmt_seq_encode_delay_us(1u, 10u, &w));
    assert(!c3_rmt_seq_encode_delay_us(65535u, 10u, &w));
    assert(!c3_rmt_seq_encode_delay_us(100u, 10u, NULL));

    uint32_t exact_cases[] = {2u, 3u, 10u, 19u, 1198u, 3594u, 32777u, 65534u};
    for (unsigned i = 0u; i < sizeof(exact_cases) / sizeof(exact_cases[0]); ++i) {
        uint32_t delay = exact_cases[i];
        assert(c3_rmt_seq_encode_delay_us(delay, 10u, &w));
        uint32_t d0 = w & 0x7FFFu;
        uint32_t l0 = (w >> 15) & 1u;
        uint32_t d1 = (w >> 16) & 0x7FFFu;
        uint32_t l1 = (w >> 31) & 1u;
        assert(l0 == 1u && l1 == 0u);
        assert(d0 >= 1u && d0 <= 32767u);
        assert(d1 >= 1u && d1 <= 32767u);
        assert(d0 + d1 == delay);
    }
}

static void test_build_program_bounds(void)
{
    c3_rmt_seq_hop_t hops[C3_RMT_SEQ_MAX_HOPS + 1u];
    memset(hops, 0, sizeof(hops));
    for (unsigned i = 0u; i < C3_RMT_SEQ_MAX_HOPS + 1u; ++i) {
        hops[i].delay_us = 100u + i;
        hops[i].tag = (uint16_t)i;
    }

    c3_rmt_seq_program_t prog;
    assert(!c3_rmt_seq_build_program(NULL, 1u, 1u, &prog));
    assert(!c3_rmt_seq_build_program(hops, 0u, 1u, &prog));
    assert(!c3_rmt_seq_build_program(hops, C3_RMT_SEQ_MAX_HOPS + 1u, 1u, &prog));
    assert(!c3_rmt_seq_build_program(hops, 4u, 1024u, &prog));
    assert(!c3_rmt_seq_build_program(hops, 4u, 1u, NULL));

    assert(c3_rmt_seq_build_program(hops, C3_RMT_SEQ_MAX_HOPS, C3_RMT_SEQ_MAX_LOOPS, &prog));
    assert(prog.valid);
    assert(prog.count == C3_RMT_SEQ_MAX_HOPS);
    assert(prog.loop_count == C3_RMT_SEQ_MAX_LOOPS);
    assert(prog.symbols[C3_RMT_SEQ_MAX_HOPS] == 0u);
    for (unsigned i = 0u; i < C3_RMT_SEQ_MAX_HOPS; ++i) {
        uint32_t d0 = prog.symbols[i] & 0x7FFFu;
        uint32_t d1 = (prog.symbols[i] >> 16) & 0x7FFFu;
        assert(d0 + d1 == hops[i].delay_us);
    }
}

static void test_build_bis_subevents(void)
{
    const uint64_t wrap = C3_BT_CLOCK_WRAP_HUS;
    uint64_t anchor = wrap - 4000u;

    c3_bis_plan_t bis1 = {
        .anchor_hus = anchor,
        .access_address = 0x11223344u,
        .bis_index = 1u,
        .count = 3u,
        .channel = {2u, 15u, 28u},
        .start_hus = {
            anchor,
            (anchor + 2396u) % wrap,
            (anchor + 4792u) % wrap,
        },
    };
    c3_bis_plan_t bis2 = {
        .anchor_hus = (anchor + 7188u) % wrap,
        .access_address = 0x55667788u,
        .bis_index = 2u,
        .count = 3u,
        .channel = {4u, 19u, 31u},
        .start_hus = {
            (anchor + 7188u) % wrap,
            (anchor + 9584u) % wrap,
            (anchor + 11980u) % wrap,
        },
    };

    c3_rmt_seq_program_t oneshot;
    assert(c3_rmt_seq_build_bis_subevents(500u, &bis1, &bis2, 10000u, 1u, &oneshot));
    assert(oneshot.valid);
    assert(oneshot.count == 6u);
    assert(oneshot.symbols[6] == 0u);
    assert(oneshot.hops[0].delay_us == 500u && oneshot.hops[0].bis == 1u && oneshot.hops[0].copy == 0u);
    for (unsigned i = 1u; i < 6u; ++i) {
        assert(oneshot.hops[i].delay_us == 1198u);
    }
    assert(oneshot.hops[3].bis == 2u && oneshot.hops[3].copy == 0u && oneshot.hops[3].channel == 4u);
    assert(oneshot.hops[5].bis == 2u && oneshot.hops[5].copy == 2u && oneshot.hops[5].channel == 31u);

    c3_rmt_seq_program_t loop_prog;
    assert(c3_rmt_seq_build_bis_subevents(500u, &bis1, &bis2, 10000u, 0u, &loop_prog));
    assert(loop_prog.valid);
    assert(loop_prog.count == 7u);
    assert(loop_prog.hops[6].tag == 0xFFFFu);
    assert(loop_prog.hops[6].delay_us == 4010u);
    uint32_t cyc_sum = 0u;
    for (unsigned i = 1u; i < loop_prog.count; ++i) {
        cyc_sum += loop_prog.hops[i].delay_us;
    }
    assert(cyc_sum == 10000u);
}

static void test_prof_ingest_symbols(void)
{
    c3_rmt_radio_prof_stats_t st;
    c3_rmt_prof_stats_reset(&st);

    uint32_t syms[3] = {
        (40u & 0x7FFFu) | (1u << 15) | ((80u & 0x7FFFu) << 16),
        (100u & 0x7FFFu) | (1u << 15) | ((0u & 0x7FFFu) << 16),
        (0u & 0x7FFFu) | (0u << 15) | ((60u & 0x7FFFu) << 16),
    };
    c3_rmt_prof_ingest_symbols(&st, syms, 3u, 12500u);
    assert(st.bursts == 1u);
    assert(st.symbols == 3u);
    assert(st.high_count == 2u);
    assert(st.low_count == 2u);
    assert(st.high_min_ns == 500u);
    assert(st.high_max_ns == 1250u);
    assert(st.high_sum_ns == 1750u);
    assert(st.low_min_ns == 750u);
    assert(st.low_max_ns == 1000u);
    assert(st.low_sum_ns == 1750u);
    assert(st.recent_count == 3u);
}

static void test_drift_detector(void)
{
    /* Single-pulse +35 ppm slower broadcaster -> -35 ppm I2S correction */
    c3_rmt_drift_t d;
    assert(c3_rmt_drift_init(&d, 10000u, 500000u, 100u)); /* 1 tick = 0.5 us = 1 HUS; nominal = 20000 */
    assert(d.nominal_ticks == 20000u);
    for (unsigned i = 0u; i < 100u; ++i) {
        uint32_t dt = 20000u + (i < 70u ? 1u : 0u); /* +0.7 ticks avg over 20000 = +35 ppm */
        assert(c3_rmt_drift_observe_ticks(&d, dt));
    }
    int32_t ppm = 0;
    assert(c3_rmt_drift_get_ppm(&d, &ppm));
    assert(ppm == -35);

    /* Stereo BIS1 + BIS2 (3594 + 6406 us) -25 ppm faster broadcaster -> +25 ppm I2S correction */
    assert(c3_rmt_drift_init(&d, 10000u, 500000u, 100u));
    for (unsigned i = 0u; i < 100u; ++i) {
        assert(!c3_rmt_drift_observe_ticks(&d, 7188u));
        uint32_t tail = 12812u - (i < 50u ? 1u : 0u); /* -0.5 ticks avg = -25 ppm */
        assert(c3_rmt_drift_observe_ticks(&d, tail));
    }
    assert(c3_rmt_drift_get_ppm(&d, &ppm));
    assert(ppm == 25);

    /* 2x missed-interval recovery (k = 2) */
    assert(c3_rmt_drift_init(&d, 10000u, 500000u, 4u));
    assert(c3_rmt_drift_observe_ticks(&d, 40000u));
    assert(d.total_intervals == 2u);
    assert(d.rejected_gaps == 0u);

    /* Glitch rejection (> 500 ppm) preserves prior valid ppm, and clamping at +-100 ppm */
    assert(c3_rmt_drift_init(&d, 10000u, 500000u, 10u));
    for (unsigned i = 0u; i < 10u; ++i) {
        assert(c3_rmt_drift_observe_ticks(&d, 20003u)); /* -150 ppm -> clamped to -100 */
    }
    assert(c3_rmt_drift_get_ppm(&d, &ppm));
    assert(ppm == -100);
    for (unsigned i = 0u; i < 10u; ++i) {
        assert(c3_rmt_drift_observe_ticks(&d, 20020u)); /* -1000 ppm -> rejected (> 500 ppm) */
    }
    assert(c3_rmt_drift_get_ppm(&d, &ppm));
    assert(ppm == -100);
}

int main(void)
{
    test_encode_delay_boundaries();
    test_build_program_bounds();
    test_build_bis_subevents();
    test_prof_ingest_symbols();
    test_drift_detector();
    puts("rmt_features: PASS");
    return 0;
}
