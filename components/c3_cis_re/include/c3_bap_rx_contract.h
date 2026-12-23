#pragma once
#include "esp_ble_iso_common_api.h"
#include "esp_ble_audio_codec_api.h"
/* Experimental component extension; requires C3_CIS_RE_BAP_RX_CONTRACT.
 * Pure task-side admission, no BAP object/PA lifetime, decoder or radio effects.
 * BAP masks use BIT(BIS index); ISO masks use BIT(index-1); Bluetooth BASS
 * wire BIS_Sync fields also use 0-indexed BIT(index-1) (0xFFFFFFFF = NO_PREF).
 * Use c3_bap_rx_mask_from_bass_sync() / c3_bap_rx_select_bass() at boundaries.
 * available is a concrete BASE mask (bit0 clear, nonzero), not NO_PREF.
 * requested may be UINT32_MAX (NO_PREF); select the lowest available supported
 * BIS, or both BIS1/2 if capacity=2. Explicit requests are never truncated.
 * capacity=1/2 is caller storage capacity, not a backend capability claim.
 * Only BIS1/2 are admitted. All outputs remain unchanged on error. */
typedef struct {
    uint32_t bap_mask,iso_mask;
    uint8_t count,bis[2]; /* Ascending BIS order for stream/channel arrays. */
} c3_bap_rx_selection_t;
uint32_t c3_bap_rx_mask_from_bass_sync(uint32_t bass_bis_sync);
uint32_t c3_bap_rx_bass_sync_from_mask(uint32_t bap_mask);
esp_err_t c3_bap_rx_select_bass(uint32_t bass_bis_sync,uint32_t available,
    uint8_t capacity,c3_bap_rx_selection_t *out);
esp_err_t c3_bap_rx_select(uint32_t requested,uint32_t available,
    uint8_t capacity,c3_bap_rx_selection_t *out);
/* Map an HCI, non-transcoding codec configuration to the transparent ISO path.
 * Codec payload/metadata are deliberately not controller codec configuration.
 * This checks the path only; BASE/codec/profile admission is still required. */
esp_err_t c3_bap_rx_path(const esp_ble_audio_codec_cfg_t *codec,
    esp_ble_iso_chan_path_t *out);
