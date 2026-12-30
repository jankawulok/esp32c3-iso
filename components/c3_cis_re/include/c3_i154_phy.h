#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure-C IEEE 802.15.4-2015 2450 MHz O-QPSK / DSSS software PHY codec
 * and MSK <-> GFSK 2M converter for ESP32-C3 ECO3 RW-BLE.
 *
 * Strictly zero heap allocation and zero logging. Safe in IRAM/task context.
 */

#define C3_I154_PHY_MIN_PSDU            3u
#define C3_I154_PHY_MAX_PSDU            127u
#define C3_I154_PHY_SHR_BYTES           5u  /* 4B preamble (0x00) + 1B SFD (0xA7) */
#define C3_I154_PHY_PHR_BYTES           1u
#define C3_I154_PHY_FCS_BYTES           2u
#define C3_I154_PHY_MAX_TX_BYTES        ((C3_I154_PHY_SHR_BYTES + C3_I154_PHY_PHR_BYTES + C3_I154_PHY_MAX_PSDU) * 8u) /* 1064 B */
#define C3_I154_PHY_SHORT_RX_MAX_PSDU   30u /* Mode A (FORMAT=29) AA-aligned cap */

#define C3_I154_PHY_AA_POS_DF           0x9B464C50u
#define C3_I154_PHY_HDR0_POS_DF         0x03u
#define C3_I154_PHY_BLE_LEN_POS_DF      247u
#define C3_I154_PHY_REM_SFD_POS_DF      7u

#define C3_I154_PHY_AA_NEG_DF           0xB9B3AF70u
#define C3_I154_PHY_HDR0_NEG_DF         0x64u
#define C3_I154_PHY_BLE_LEN_NEG_DF      252u
#define C3_I154_PHY_REM_SFD_NEG_DF      15u

#define C3_I154_PHY_SFD_BYTE            0xA7u

typedef enum {
    C3_I154_POLARITY_POS_DF = 0, /* d_k = +(-1)^k * c_k * c_{k-1} (AA 0x9B464C50) */
    C3_I154_POLARITY_NEG_DF = 1, /* d_k = -(-1)^k * c_k * c_{k-1} (AA 0xB9B3AF70) */
} c3_i154_polarity_t;

typedef struct {
    bool valid;
    bool crc_ok;
    uint8_t psdu_len;       /* Includes 2-byte FCS */
    uint8_t lqi;            /* Synthetic 0..255 */
    int8_t rssi;            /* dBm */
    uint16_t chip_errors;   /* Total Hamming distance across PHR+PSDU symbols */
    uint16_t symbols_decoded;
    size_t sfd_end_bit;     /* Bit offset in raw stream (Mode B) */
    uint8_t best_phase;     /* Chosen oversampling phase 0..osr-1 (Mode B) */
} c3_i154_rx_meta_t;

/* IEEE 802.15.4-2015 Table 12-1 16-symbol DSSS chip table (LSB-first: bit k = c_k). */
extern const uint32_t c3_i154_chip_lut[16];

/*
 * Map any IEEE 802.15.4 channel (11..26, 2405..2480 MHz) to RW-BLE RF params:
 *   - out_ble_chnl:  CS+22[5:0] logical channel index (0..39)
 *   - out_linear_k:  EM[0x0100 + k] frequency-table index (0..39)
 *   - out_em_ft_val: 1 MHz offset above 2402 MHz (3..78; odd for odd 802.15.4 ch)
 */
bool c3_i154_channel_to_ble_rf(uint8_t channel,
                               uint8_t *out_ble_chnl,
                               uint8_t *out_linear_k,
                               uint8_t *out_em_ft_val);

/* IEEE 802.15.4 channel (11..26) -> RW-BLE CS+22[5:0] logical channel index, or -1. */
int c3_i154_channel_to_ble_chnl(uint8_t channel);

/* Return confirmed SFD-aligned AA / hdr0 / BLE_len / remaining SFD chips for polarity. */
void c3_i154_phy_aa_params(c3_i154_polarity_t pol,
                           uint32_t *out_aa,
                           uint8_t *out_hdr0,
                           uint8_t *out_ble_len,
                           uint8_t *out_rem_sfd_chips);

/* IEEE 802.15.4 FCS: CRC-16-CCITT (poly 0x1021, init 0x0000, bit-reversed / 0x8408). */
uint16_t c3_i154_crc16(const uint8_t *data, size_t len);

/* Compute synthetic LQI (0..255) from RSSI (dBm) and average chip errors. */
uint8_t c3_i154_compute_lqi(int8_t rssi, uint16_t chip_errors, uint16_t symbols);

/*
 * Encode an official ESP-IDF frame buffer for TX over BLE 2M GFSK.
 *   frame[0] = PSDU length (3..127, including 2-byte FCS).
 *   frame[1 .. psdu_len-2] = MHR + MAC payload (FCS computed and appended here).
 * Output bytes are LSB-first GFSK 2M bits (SHR + PHR + PSDU+FCS).
 */
bool c3_i154_phy_encode_tx(const uint8_t *frame,
                           c3_i154_polarity_t pol,
                           uint8_t *out_bytes,
                           size_t out_cap,
                           size_t *out_len);

/*
 * Mode A RX decoder (RW-BLE FORMAT=29 AA-aligned capture).
 * Strips the remaining SFD chips (7 for +df, 15 for -df), converts MSK bits to
 * O-QPSK chips, correlates 32-chip symbols via Hamming distance, decodes PHR and
 * PSDU, verifies CRC-16 FCS, and writes official IDF frame format into out_frame:
 *   out_frame[0] = psdu_len (includes 2B FCS in length field)
 *   out_frame[1 .. psdu_len-2] = MHR + payload
 *   out_frame[psdu_len-1] = rssi (uint8_t cast)
 *   out_frame[psdu_len]   = lqi
 */
bool c3_i154_phy_decode_ble_rx(const uint8_t *rx_payload,
                               size_t rx_len,
                               c3_i154_polarity_t pol,
                               int8_t rssi,
                               uint8_t out_frame[128],
                               c3_i154_rx_meta_t *meta);

/*
 * Mode B RX decoder (continuous raw 2 Mbps bitstream, or osr-times oversampled stream).
 * Performs sliding SFD correlation, picks best oversampling phase (for osr > 1),
 * decodes PHR + full up to 127 B PSDU, validates CRC-16 FCS, and writes out_frame.
 * Stream bits are unpacked LSB-first from stream_bytes.
 */
bool c3_i154_phy_decode_raw_stream(const uint8_t *stream_bytes,
                                   size_t num_bits,
                                   uint8_t osr,
                                   c3_i154_polarity_t pol,
                                   int8_t rssi,
                                   uint8_t max_sfd_chip_err,
                                   uint8_t out_frame[128],
                                   c3_i154_rx_meta_t *meta);

#ifdef __cplusplus
}
#endif
