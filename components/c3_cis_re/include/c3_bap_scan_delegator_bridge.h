#pragma once

#include <stddef.h>
#include <stdint.h>

/* Feed a raw BASS Control Point write into the registered Scan Delegator API instance
 * (used by GATT bridges and host tests). Returns 0 on success or ATT error code. */
uint8_t c3_bap_scan_delegator_feed_cp(const uint8_t *data, size_t len);

/* Read encoded Receive State for slot (0..C3_LE_AUDIO_BASS_MAX_SLOTS-1). */
size_t c3_bap_scan_delegator_encode_slot(uint8_t slot, uint8_t *out, size_t cap);
