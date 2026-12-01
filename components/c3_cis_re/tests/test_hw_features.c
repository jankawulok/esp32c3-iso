#include "c3_bis_clock.h"
#include "c3_hw_debug.h"
#include "c3_intr_priority.h"
#include <assert.h>
#include <stdio.h>

static void test_clock_ppm_estimator(void)
{
    int32_t ppm = 999;

    /* 200 intervals at ISO=8 -> span = 200 * 8 * 2500 = 4,000,000 HUS (2s). */
    /* Broadcaster +30 ppm fast -> stamp drifts negative by 120 HUS -> +30 ppm. */
    assert(c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 880u, 8u, &ppm) && ppm == 30);
    /* Broadcaster -25 ppm slow -> +100 HUS over 4,000,000 HUS -> -25 ppm. */
    assert(c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 1100u, 8u, &ppm) && ppm == -25);
    /* Zero drift. */
    assert(c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 1000u, 8u, &ppm) && ppm == 0);
    /* 16-bit counter wraparound (0xffa0 -> 0x0068 is 200 events) and uint32 wrap. */
    assert(c3_bis_clock_estimate_ppm(0xffa0u, 0xffffffa0u, 0x0068u, 0xffffff28u, 8u, &ppm) &&
           ppm == 30);
    /* Valid drift above 100 ppm up to 500 ppm is clamped cleanly to [-100, +100]. */
    assert(c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 400u, 8u, &ppm) && ppm == 100);
    assert(c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 1600u, 8u, &ppm) && ppm == -100);

    /* Reject invalid args, short spans, reverse wrap, excessive spikes. */
    assert(!c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 1000u, 8u, NULL));
    assert(!c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 1000u, 3u, &ppm));
    assert(!c3_bis_clock_estimate_ppm(100u, 1000u, 199u, 1000u, 8u, &ppm));
    assert(!c3_bis_clock_estimate_ppm(300u, 1000u, 100u, 1000u, 8u, &ppm));
    assert(!c3_bis_clock_estimate_ppm(100u, 1000u, 300u, 5000u, 8u, &ppm));
}

static void test_hw_debug_validation(void)
{
    /* All 8 ESP32-C3 CPU watchpoint slots, naturally aligned power-of-2 sizes. */
    assert(C3_HW_DEBUG_MAX_WATCHPOINTS == 8u);
    assert(C3_HW_DEBUG_MAX_AREAS == 2u);
    for (unsigned s = 0u; s < C3_HW_DEBUG_MAX_WATCHPOINTS; ++s) {
        assert(c3_hw_debug_watchpoint_valid(s, 0x3fc90000u + s * 8u, 4u, C3_HW_WP_WRITE));
        assert(c3_hw_debug_watchpoint_arm(s, 0x3fc90000u + s * 8u, 4u, C3_HW_WP_ACCESS));
    }
    assert(c3_hw_debug_watchpoint_valid(0u, 0x3fc90001u, 1u, C3_HW_WP_READ));
    assert(c3_hw_debug_watchpoint_valid(7u, 0x3fc90040u, 64u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(8u, 0x3fc90000u, 4u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(0u, 0u, 4u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(0u, 0x3fc90000u, 0u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(0u, 0x3fc90000u, 3u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(0u, 0x3fc90000u, 90u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_valid(0u, 0x3fc90002u, 4u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_arm(0u, 0x3fc90002u, 4u, C3_HW_WP_WRITE));
    assert(!c3_hw_debug_watchpoint_disarm(8u));
    c3_hw_debug_watchpoint_disarm_all();

    /* Assist Debug 2 DRAM0 area monitors accept arbitrary 90-byte and 2-byte ranges. */
    assert(c3_hw_debug_area_valid(0u, 0x3fc91056u, 0x3fc91057u, false, true));
    assert(c3_hw_debug_area_valid(1u, 0x3fc91100u, 0x3fc91159u, true, true));
    assert(c3_hw_debug_area_arm(0u, 0x3fc91056u, 0x3fc91057u, false, true, false));
    c3_hw_debug_hit_t hit = {.fired = true};
    assert(c3_hw_debug_area_poll(0u, &hit, true) && !hit.fired);
    assert(c3_hw_debug_area_disarm(0u));
    assert(!c3_hw_debug_area_valid(2u, 0x3fc91000u, 0x3fc91010u, false, true));
    assert(!c3_hw_debug_area_valid(0u, 0x3fc91000u, 0x3fc91010u, false, false));
    assert(!c3_hw_debug_area_valid(0u, 0x3fc91020u, 0x3fc91010u, false, true));
    assert(!c3_hw_debug_area_valid(0u, 0x3fc7fff0u, 0x3fc80010u, false, true));
    assert(!c3_hw_debug_area_valid(0u, 0x3fcdfff0u, 0x3fce0000u, false, true));
    assert(!c3_hw_debug_area_poll(2u, &hit, true));
    assert(!c3_hw_debug_area_poll(0u, NULL, true));
}

static void test_intr_priority_policy(void)
{
    c3_intr_priority_policy_t def = c3_intr_priority_default_policy();
    assert(c3_intr_priority_policy_valid(&def));
    assert(def.ble_prio == 3u && def.gptimer_prio == 3u && def.i2s_prio == 1u);

    c3_intr_priority_policy_t p = def;
    assert(!c3_intr_priority_policy_valid(NULL));
    p.ble_prio = 4u; /* Must stay strictly below RVHAL_EXCM_LEVEL == 4 */
    assert(!c3_intr_priority_policy_valid(&p));
    p = def;
    p.gptimer_prio = 4u;
    assert(!c3_intr_priority_policy_valid(&p));
    p = def;
    p.i2s_prio = 3u; /* Cannot equal or exceed BLE/GPTimer */
    assert(!c3_intr_priority_policy_valid(&p));
    p = def;
    p.i2s_prio = 0u;
    assert(!c3_intr_priority_policy_valid(&p));
    p = def;
    p.gptimer_prio = 2u;
    assert(c3_intr_priority_policy_valid(&p));
    p.ble_prio = 2u;
    p.gptimer_prio = 3u;
    assert(!c3_intr_priority_policy_valid(&p));
}

int main(void)
{
    test_clock_ppm_estimator();
    test_hw_debug_validation();
    test_intr_priority_policy();
    puts("hw_features: PASS");
    return 0;
}
