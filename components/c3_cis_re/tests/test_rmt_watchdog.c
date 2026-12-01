#include "c3_rmt_watchdog.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_encode_timeouts(void)
{
    c3_rmt_wdog_program_t prog;
    assert(!c3_rmt_wdog_encode_timeout_us(1000u, NULL));
    assert(!c3_rmt_wdog_encode_timeout_us(0u, &prog));
    assert(!c3_rmt_wdog_encode_timeout_us(999u, &prog));
    assert(!c3_rmt_wdog_encode_timeout_us(3000001u, &prog));

    static const uint32_t cases[] = {
        1000u,
        10000u,
        50000u,
        204700u,
        204797u, /* tests 65535-tick boundary split */
        500000u,
        3000000u,
    };
    for (unsigned i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        uint32_t us = cases[i];
        assert(c3_rmt_wdog_encode_timeout_us(us, &prog));
        assert(prog.valid);
        assert(prog.timeout_us == us);
        assert(prog.count >= 1u && prog.count <= C3_RMT_WDOG_MAX_SYMBOLS);
        assert(prog.symbols[prog.count] == 0u);

        uint32_t total = 0u;
        for (unsigned k = 0u; k < prog.count; ++k) {
            uint32_t w = prog.symbols[k];
            uint32_t d0 = w & 0x7FFFu;
            uint32_t d1 = (w >> 16) & 0x7FFFu;
            assert((w & (1u << 15)) != 0u);
            assert(d0 >= 1u && d0 <= 32767u);
            assert(d1 >= 1u && d1 <= 32767u);
            total += d0 + d1;
        }
        assert(total == prog.encoded_ticks);
        /* 3.125 us per tick -> reconstructed us must match within +/- 4 us */
        uint32_t recon_us = (total / 8u) * 25u + ((total % 8u) * 25u + 4u) / 8u;
        uint32_t diff = (recon_us > us) ? (recon_us - us) : (us - recon_us);
        assert(diff <= 4u);
    }
}

static void test_host_lifecycle(void)
{
    c3_rmt_wdog_stats_t st;
    c3_rmt_wdog_pet(); /* no-op before init */

    assert(!c3_rmt_wdog_start(50000u)); /* not initialized */
    assert(c3_rmt_wdog_init(-1, NULL, NULL));
    assert(!c3_rmt_wdog_init(-1, NULL, NULL)); /* double init rejected */

    assert(!c3_rmt_wdog_start(500u)); /* below min */
    assert(c3_rmt_wdog_start(50000u));
    c3_rmt_wdog_pet();
    c3_rmt_wdog_pet();
    c3_rmt_wdog_get_stats(&st);
    assert(st.running && !st.timed_out);
    assert(st.timeout_us == 50000u);
    assert(st.starts == 1u);
    assert(st.pets == 2u);
    assert(st.timeouts == 0u);

    c3_rmt_wdog_stop();
    c3_rmt_wdog_get_stats(&st);
    assert(!st.running);

    c3_rmt_wdog_deinit();
    assert(c3_rmt_wdog_init(-1, NULL, NULL));
    c3_rmt_wdog_deinit();
}

int main(void)
{
    test_encode_timeouts();
    test_host_lifecycle();
    printf("RMT watchdog: PASS\n");
    return 0;
}
