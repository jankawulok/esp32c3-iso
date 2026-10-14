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
