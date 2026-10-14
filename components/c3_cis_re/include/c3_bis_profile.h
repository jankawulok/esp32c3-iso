#pragma once
#include "c3_base.h"
#include "c3_bis_timing.h"
/* Component-owned selection, not an undocumented controller/native ABI.
 * One mono or packed FL/FR LC3 block per unframed SDU, one BIS, 2M and 10ms only. */
typedef struct {
    uint32_t sample_rate_hz;
    uint16_t frame_bytes, pcm_samples, sdu_bytes;
    uint8_t bis_index, channels;
    c3_bis_timing_t timing;
} c3_bis_profile_t;
/* Complete accepted BASE selection plus BIGInfo. No radio/decoder operations.
 * payload_capacity bounds the application's copy buffer, not transport MaxSDU.
 * Output is unchanged on rejection; input must be stable for this task call. */
bool c3_bis_profile_select(const c3_biginfo_t *info,
                           const c3_base_selection_t *base,
                           unsigned payload_capacity, c3_bis_profile_t *out);

/* Necessary airtime guard for unencrypted2M single-PDU SDUs. The caller chooses
 * extra capture margin; passing does not guarantee scheduling under load. */
bool c3_bis_profile_airtime_fits(const c3_bis_profile_t *profile,
    unsigned deadline_us,unsigned capture_margin_us);

#include "c3_bis_rx_candidate.h"
/* Qualified two-BIS FL/FR48k100 admission. Each output describes one encoded
 * channel, not interleaved PCM. No radio writes; outputs commit together. */
bool c3_bis_profile_dual_select(const c3_biginfo_t *,const c3_bis_rx_candidate_t *,
    unsigned payload_capacity,c3_bis_profile_t out[2]);
