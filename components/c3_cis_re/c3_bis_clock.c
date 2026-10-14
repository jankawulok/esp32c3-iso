#include "c3_bis_clock.h"

bool c3_bis_clock_observe(c3_bis_clock_t *clock, uint16_t counter,
                          int32_t error_hus, uint32_t applied_hus)
{
    if (!clock) return false;
    if (error_hus < -2000 || error_hus > 2000) {
        ++clock->rejected;
        return false;
    }
    uint16_t advance = (uint16_t)(counter - clock->counter);
    if (clock->initialized && (!advance || advance >= 0x8000u)) {
        if (!advance) ++clock->duplicate;
        else ++clock->stale;
        ++clock->rejected;
        return false;
    }
    if (!clock->initialized) {
        clock->initialized = true;
        clock->baseline_hus = error_hus;
        clock->correction_hus = applied_hus;
    } else {
        /* Remove the packet snapshot's correction, not a newer global value.
         * Unsigned wrap permits arbitrarily long accumulation; reject stale
         * snapshots beyond the bounded 400us capture/consumer separation. */
        uint32_t difference = applied_hus - clock->correction_hus;
        int32_t offset;
        if (difference <= 800u) offset = (int32_t)difference;
        else if (0u - difference <= 800u) offset = -(int32_t)(0u - difference);
        else { ++clock->rejected; return false; }
        int32_t step = error_hus - clock->baseline_hus + offset;
        if (step < -800 || step > 800) {
            ++clock->rejected;
            return false;
        }
        if (step > 2) step = 2;
        if (step < -2) step = -2;
        clock->correction_hus += (uint32_t)step;
    }
    clock->counter = counter;
    ++clock->accepted;
    return true;
}

int32_t c3_bis_clock_set_lead(c3_bis_clock_t *clock, int32_t trim_hus,
                             int32_t minimum_hus)
{
    if (!clock || !clock->initialized || trim_hus<0 || trim_hus>2000 ||
        minimum_hus<0 || minimum_hus>2000) return 0;
    int32_t before=clock->baseline_hus;
    int32_t target=before-trim_hus;
    if (target<minimum_hus) target=minimum_hus;
    clock->baseline_hus=target;
    return before-target;
}
