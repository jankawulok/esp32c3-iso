#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Task-owned component policy, not a controller ABI. All units are HUS.
 * Caller supplies error relative to its corrected reference anchor, and the
 * correction used for that packet's anchor snapshot, modulo 2^32 HUS.
 * Only the small difference between accumulators is interpreted as signed. */
typedef struct {
    bool initialized;
    uint16_t counter;
    int32_t baseline_hus;
    uint32_t correction_hus;
    uint32_t accepted, rejected; /* rejected retains all excluded observations */
    uint32_t duplicate, stale; /* repeated copies are not reception failures */
} c3_bis_clock_t;

bool c3_bis_clock_observe(c3_bis_clock_t *clock, uint16_t counter,
                          int32_t error_hus, uint32_t applied_hus);

/* Set the target packet lead after acquisition. Returns signed applied trim;
 * negative means the initial lead needed enlargement. Slew remains in observe. */
int32_t c3_bis_clock_set_lead(c3_bis_clock_t *clock, int32_t trim_hus,
                             int32_t minimum_hus);

/* Diagnostic sparse observations: same400us residual/applied-correction guards,
 * but allow the full bounded residual per observation instead of1us slew.
 * Acquisition recenters the observed packet at target HUS after RX start. */
bool c3_bis_clock_observe_sparse(c3_bis_clock_t *,uint16_t,int32_t,uint32_t);
bool c3_bis_clock_acquire(c3_bis_clock_t *,uint16_t,int32_t,uint32_t,int32_t target_hus);

bool c3_bis_clock_estimate_ppm(uint16_t start_counter,uint32_t start_corr_hus,
    uint16_t end_counter,uint32_t end_corr_hus,uint16_t iso_interval_units,
    int32_t *out_ppm);
