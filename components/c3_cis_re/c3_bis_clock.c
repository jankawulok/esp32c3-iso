#include "c3_bis_clock.h"

static bool observe(c3_bis_clock_t *clock, uint16_t counter,
                          int32_t error_hus, uint32_t applied_hus,uint32_t limit)
{
    if (!clock || !limit || limit>800u) return false;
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
        if (step > (int32_t)limit) step = (int32_t)limit;
        if (step < -(int32_t)limit) step = -(int32_t)limit;
        clock->correction_hus += (uint32_t)step;
    }
    clock->counter = counter;
    ++clock->accepted;
    return true;
}

bool c3_bis_clock_observe(c3_bis_clock_t *clock,uint16_t counter,int32_t error,uint32_t applied)
{ return observe(clock,counter,error,applied,2u); }
bool c3_bis_clock_observe_sparse(c3_bis_clock_t *clock,uint16_t counter,int32_t error,uint32_t applied)
{ return observe(clock,counter,error,applied,800u); }
bool c3_bis_clock_acquire(c3_bis_clock_t *clock,uint16_t counter,int32_t error,
    uint32_t applied,int32_t target)
{
    if(!clock || clock->initialized || target<0 || target>2000 ||
       !observe(clock,counter,error,applied,800u))return false;
    clock->baseline_hus=target;
    clock->correction_hus=applied+(uint32_t)(error-target);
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

bool c3_bis_clock_estimate_ppm(uint16_t start_counter,uint32_t start_corr_hus,
    uint16_t end_counter,uint32_t end_corr_hus,uint16_t iso_interval_units,
    int32_t *out_ppm)
{
    if (!out_ppm || iso_interval_units < 4u || iso_interval_units > 3200u) {
        return false;
    }
    uint16_t elapsed = (uint16_t)(end_counter - start_counter);
    if (elapsed < 100u || elapsed >= 0x8000u) {
        return false;
    }
    int64_t span_hus = (int64_t)elapsed * (int64_t)iso_interval_units * 2500LL;
    int64_t delta_hus = (int64_t)(int32_t)(end_corr_hus - start_corr_hus);
    int64_t num = -delta_hus * 1000000LL;
    int64_t ppm = (num + (num >= 0 ? span_hus / 2 : -span_hus / 2)) / span_hus;
    if (ppm < -500 || ppm > 500) {
        return false;
    }
    if (ppm < -100) {
        ppm = -100;
    } else if (ppm > 100) {
        ppm = 100;
    }
    *out_ppm = (int32_t)ppm;
    return true;
}
