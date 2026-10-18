#pragma once
#include "c3_biginfo.h"
#include "c3_bis_sdu_queue.h"
/* Component timing model, not a native ABI. Only unencrypted one/two-BIS BIGs,
 * unframed BN1/PTO0, 2M, one SDU per BIS per 10 ms event is supported. BIS1 anchor is the BIG anchor;
 * the common sync delay includes all BISes, even if only BIS1 is received.
 * Results inherit the supplied estimated anchor's accuracy. */
typedef struct {
    uint32_t big_sync_delay_us;
    uint32_t presentation_delay_us;
} c3_bis_timing_t;
bool c3_bis_timing_build(const c3_biginfo_t *info, uint32_t presentation_delay_us,
                         c3_bis_timing_t *out);
bool c3_bis_timing_references(const c3_bis_timing_t *timing, uint64_t anchor_hus,
                             uint64_t *sync_hus, uint64_t *presentation_hus);

/* Task-owned controller clock extension. Reset per BIG session. Timestamp is
 * the SDU synchronization reference in microseconds modulo2^32; neither host
 * arrival time nor presentation delay. Same BIG anchor repeats are allowed. */
typedef struct {
    uint64_t last_anchor_hus, extended_anchor_hus;
    bool active;
} c3_bis_timestamp_clock_t;
bool c3_bis_timestamp_next(c3_bis_timestamp_clock_t *clock,
    const c3_bis_timing_t *timing, uint64_t big_anchor_hus, uint32_t *timestamp);

/* Component10ms anchor planner, not native ABI. Skip whole ISO intervals until
 * lead is strictly above minimum_hus. Coarse wraps at28bits, fine0..624 HUS.
 * Reject ambiguous half-wrap and malformed input without changing output. */
bool c3_bis_anchor_skip(uint32_t anchor_coarse,uint32_t anchor_fine,
    uint32_t now_coarse,uint32_t now_fine,uint32_t minimum_hus,uint32_t *skip);
