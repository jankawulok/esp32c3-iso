#include "c3_i154_phy.h"
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define I154_IRAM IRAM_ATTR
#define I154_DRAM DRAM_ATTR
#else
#define I154_IRAM
#define I154_DRAM
#endif

/* IEEE 802.15.4-2015 Table 12-1 (2450 MHz O-QPSK), LSB-first (bit k = chip c_k). */
const I154_DRAM uint32_t c3_i154_chip_lut[16] = {
    0x744ac39bu, /* 0x0 */
    0x44ac39b7u, /* 0x1 */
    0x4ac39b74u, /* 0x2 */
    0xac39b744u, /* 0x3 */
    0xc39b744au, /* 0x4 */
    0x39b744acu, /* 0x5 */
    0x9b744ac3u, /* 0x6 */
    0xb744ac39u, /* 0x7 */
    0xdee06931u, /* 0x8 */
    0xee06931du, /* 0x9 */
    0xe06931deu, /* 0xA */
    0x06931deeu, /* 0xB */
    0x6931dee0u, /* 0xC */
    0x931dee06u, /* 0xD */
    0x31dee069u, /* 0xE */
    0x1dee0693u, /* 0xF */
};

bool I154_IRAM c3_i154_channel_to_ble_rf(uint8_t channel,
                                         uint8_t *out_ble_chnl,
                                         uint8_t *out_linear_k,
                                         uint8_t *out_em_ft_val)
{
    if (channel < 11u || channel > 26u) {
        return false;
    }
    /* f_MHz = 2405 + 5*(ch - 11); em_ft_val = f_MHz - 2402 = 3 + 5*(ch - 11). */
    uint8_t em_ft_val = (uint8_t)(3u + 5u * (channel - 11u));
    uint8_t linear_k = (uint8_t)(em_ft_val >> 1);
    uint8_t ble_chnl;
    if (linear_k == 0u) {
        ble_chnl = 37u;
    } else if (linear_k <= 11u) {
        ble_chnl = (uint8_t)(linear_k - 1u);
    } else if (linear_k == 12u) {
        ble_chnl = 38u;
    } else if (linear_k <= 38u) {
        ble_chnl = (uint8_t)(linear_k - 2u);
    } else {
        ble_chnl = 39u;
    }
    if (out_ble_chnl) *out_ble_chnl = ble_chnl;
    if (out_linear_k) *out_linear_k = linear_k;
    if (out_em_ft_val) *out_em_ft_val = em_ft_val;
    return true;
}

int I154_IRAM c3_i154_channel_to_ble_chnl(uint8_t channel)
{
    uint8_t ble_chnl = 0u;
    if (!c3_i154_channel_to_ble_rf(channel, &ble_chnl, NULL, NULL)) {
        return -1;
    }
    return (int)ble_chnl;
}

void I154_IRAM c3_i154_phy_aa_params(c3_i154_polarity_t pol,
                                     uint32_t *out_aa,
                                     uint8_t *out_hdr0,
                                     uint8_t *out_ble_len,
                                     uint8_t *out_rem_sfd_chips)
{
    if (pol == C3_I154_POLARITY_NEG_DF) {
        if (out_aa) *out_aa = C3_I154_PHY_AA_NEG_DF;
        if (out_hdr0) *out_hdr0 = C3_I154_PHY_HDR0_NEG_DF;
        if (out_ble_len) *out_ble_len = C3_I154_PHY_BLE_LEN_NEG_DF;
        if (out_rem_sfd_chips) *out_rem_sfd_chips = C3_I154_PHY_REM_SFD_NEG_DF;
    } else {
        if (out_aa) *out_aa = C3_I154_PHY_AA_POS_DF;
        if (out_hdr0) *out_hdr0 = C3_I154_PHY_HDR0_POS_DF;
        if (out_ble_len) *out_ble_len = C3_I154_PHY_BLE_LEN_POS_DF;
        if (out_rem_sfd_chips) *out_rem_sfd_chips = C3_I154_PHY_REM_SFD_POS_DF;
    }
}

uint16_t I154_IRAM c3_i154_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x0000u;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= data[i];
        for (unsigned b = 0u; b < 8u; ++b) {
            if (crc & 1u) {
                crc = (uint16_t)((crc >> 1) ^ 0x8408u);
            } else {
                crc = (uint16_t)(crc >> 1);
            }
        }
    }
    return crc;
}

uint8_t I154_IRAM c3_i154_compute_lqi(int8_t rssi, uint16_t chip_errors, uint16_t symbols)
{
    /* Combine normalized RSSI (-95..-35 dBm -> 0..255) and chip error penalty. */
    int score = ((int)rssi + 95) * 255 / 60;
    if (score < 0) score = 0;
    if (score > 255) score = 255;
    if (symbols > 0u) {
        /* 8 chip errors/symbol on average wipes out LQI. */
        int penalty = ((int)chip_errors * 255) / ((int)symbols * 8);
        score -= penalty;
        if (score < 0) score = 0;
    }
    return (uint8_t)score;
}

static inline uint8_t get_bit_lsb(const uint8_t *buf, size_t bit_idx)
{
    return (uint8_t)((buf[bit_idx >> 3] >> (bit_idx & 7u)) & 1u);
}

static inline void set_bit_lsb(uint8_t *buf, size_t bit_idx, uint8_t bit)
{
    if (bit & 1u) {
        buf[bit_idx >> 3] |= (uint8_t)(1u << (bit_idx & 7u));
    }
}

static inline uint8_t chip_to_msk(uint8_t ck, uint8_t cprev, size_t k, uint8_t pol_xor)
{
    /* Equivalent to sign(pol * (-1)^k * (2*ck - 1) * (2*cprev - 1)) > 0. */
    return (uint8_t)((ck ^ cprev ^ (uint8_t)(k & 1u) ^ pol_xor) & 1u);
}

static void I154_IRAM build_msk_lut(uint8_t pol_xor, uint8_t k_parity, uint32_t out_lut[16])
{
    /* Interior 31 MSK transition bits (d_1..d_31) per 32-chip symbol.
     * Minimum pairwise Hamming distance is 13 across all 16 symbols, so
     * correlating directly in MSK domain prevents single GFSK bit errors
     * from propagating across chips or symbols. */
    for (uint8_t s = 0u; s < 16u; ++s) {
        uint32_t chips = c3_i154_chip_lut[s];
        uint32_t pat = 0u;
        for (unsigned c = 1u; c < 32u; ++c) {
            uint8_t ck = (uint8_t)((chips >> c) & 1u);
            uint8_t cp = (uint8_t)((chips >> (c - 1u)) & 1u);
            uint8_t dk = (uint8_t)((ck ^ cp ^ (uint8_t)((c + k_parity) & 1u) ^ pol_xor) & 1u);
            pat |= ((uint32_t)dk << (c - 1u));
        }
        out_lut[s] = pat;
    }
}

static uint8_t I154_IRAM correlate_nibble_msk(uint32_t msk_d1_to_d31,
                                             const uint32_t msk_lut[16],
                                             uint8_t *out_err)
{
    uint8_t best_sym = 0u;
    uint8_t best_err = 32u;
    for (uint8_t s = 0u; s < 16u; ++s) {
        uint8_t err = (uint8_t)__builtin_popcount(msk_d1_to_d31 ^ msk_lut[s]);
        if (err < best_err) {
            best_err = err;
            best_sym = s;
            if (err == 0u) break;
        }
    }
    if (out_err) *out_err = best_err;
    return best_sym;
}

bool I154_IRAM c3_i154_phy_encode_tx(const uint8_t *frame,
                                     c3_i154_polarity_t pol,
                                     uint8_t *out_bytes,
                                     size_t out_cap,
                                     size_t *out_len)
{
    if (!frame || !out_bytes || !out_len) return false;
    uint8_t psdu_len = frame[0];
    if (psdu_len < C3_I154_PHY_MIN_PSDU || psdu_len > C3_I154_PHY_MAX_PSDU) return false;

    size_t raw_bytes = C3_I154_PHY_SHR_BYTES + C3_I154_PHY_PHR_BYTES + psdu_len;
    size_t tx_bytes = raw_bytes * 8u; /* 1 byte -> 2 nibbles -> 64 chips -> 8 bytes */
    if (tx_bytes > out_cap) return false;

    uint8_t raw[C3_I154_PHY_SHR_BYTES + C3_I154_PHY_PHR_BYTES + C3_I154_PHY_MAX_PSDU];
    raw[0] = 0x00u;
    raw[1] = 0x00u;
    raw[2] = 0x00u;
    raw[3] = 0x00u;
    raw[4] = C3_I154_PHY_SFD_BYTE;
    raw[5] = psdu_len;

    size_t payload_no_fcs = (size_t)psdu_len - C3_I154_PHY_FCS_BYTES;
    if (payload_no_fcs > 0u) {
        memcpy(&raw[6], &frame[1], payload_no_fcs);
    }
    uint16_t fcs = c3_i154_crc16(&frame[1], payload_no_fcs);
    raw[6u + payload_no_fcs] = (uint8_t)(fcs & 0xffu);
    raw[7u + payload_no_fcs] = (uint8_t)((fcs >> 8) & 0xffu);

    memset(out_bytes, 0, tx_bytes);
    uint8_t pol_xor = (pol == C3_I154_POLARITY_NEG_DF) ? 0u : 1u;
    uint8_t cprev = 0u;
    size_t k = 0u;

    for (size_t i = 0u; i < raw_bytes; ++i) {
        uint8_t b = raw[i];
        uint8_t nibs[2] = { (uint8_t)(b & 0x0fu), (uint8_t)((b >> 4) & 0x0fu) };
        for (unsigned n = 0u; n < 2u; ++n) {
            uint32_t chips = c3_i154_chip_lut[nibs[n]];
            for (unsigned c = 0u; c < 32u; ++c) {
                uint8_t ck = (uint8_t)((chips >> c) & 1u);
                uint8_t dk = chip_to_msk(ck, cprev, k, pol_xor);
                set_bit_lsb(out_bytes, k, dk);
                cprev = ck;
                ++k;
            }
        }
    }

    *out_len = tx_bytes;
    return true;
}

static bool I154_IRAM decode_from_chips_cb(const uint8_t *rx_bytes,
                                           size_t bit_start,
                                           size_t bit_step,
                                           size_t total_bits,
                                           size_t k_start,
                                           c3_i154_polarity_t pol,
                                           int8_t rssi,
                                           uint8_t out_frame[128],
                                           c3_i154_rx_meta_t *meta)
{
    uint8_t pol_xor = (pol == C3_I154_POLARITY_NEG_DF) ? 0u : 1u;
    uint32_t msk_lut[16];
    build_msk_lut(pol_xor, (uint8_t)(k_start & 1u), msk_lut);

    size_t pos = bit_start;
    /* Need 64 chips (2 symbols) for PHR. */
    if (pos + 63u * bit_step >= total_bits) return false;

    uint32_t sym_msk[2] = {0u, 0u};
    for (unsigned s = 0u; s < 2u; ++s) {
        /* Skip d_0 (depends on previous symbol's last chip); read d_1..d_31. */
        pos += bit_step;
        for (unsigned c = 1u; c < 32u; ++c) {
            sym_msk[s] |= ((uint32_t)get_bit_lsb(rx_bytes, pos) << (c - 1u));
            pos += bit_step;
        }
    }

    uint8_t err0 = 0u, err1 = 0u;
    uint8_t n0 = correlate_nibble_msk(sym_msk[0], msk_lut, &err0);
    uint8_t n1 = correlate_nibble_msk(sym_msk[1], msk_lut, &err1);
    uint8_t psdu_len = (uint8_t)(n0 | (n1 << 4));
    if (psdu_len < C3_I154_PHY_MIN_PSDU || psdu_len > C3_I154_PHY_MAX_PSDU) return false;

    size_t psdu_chips = (size_t)psdu_len * 64u;
    if (pos + (psdu_chips - 1u) * bit_step >= total_bits) return false;

    uint8_t psdu[C3_I154_PHY_MAX_PSDU];
    uint16_t total_err = (uint16_t)(err0 + err1);
    uint16_t total_syms = 2u;

    for (unsigned i = 0u; i < psdu_len; ++i) {
        uint8_t b = 0u;
        for (unsigned n = 0u; n < 2u; ++n) {
            uint32_t pat = 0u;
            pos += bit_step; /* skip d_0 */
            for (unsigned c = 1u; c < 32u; ++c) {
                pat |= ((uint32_t)get_bit_lsb(rx_bytes, pos) << (c - 1u));
                pos += bit_step;
            }
            uint8_t se = 0u;
            uint8_t nib = correlate_nibble_msk(pat, msk_lut, &se);
            total_err = (uint16_t)(total_err + se);
            ++total_syms;
            b |= (uint8_t)(nib << (n * 4u));
        }
        psdu[i] = b;
    }

    size_t payload_no_fcs = (size_t)psdu_len - C3_I154_PHY_FCS_BYTES;
    uint16_t calc_fcs = c3_i154_crc16(psdu, payload_no_fcs);
    uint16_t rx_fcs = (uint16_t)psdu[payload_no_fcs] |
                      ((uint16_t)psdu[payload_no_fcs + 1u] << 8);
    bool crc_ok = (calc_fcs == rx_fcs);
    uint8_t lqi = c3_i154_compute_lqi(rssi, total_err, total_syms);

    if (out_frame) {
        out_frame[0] = psdu_len;
        if (payload_no_fcs > 0u) {
            memcpy(&out_frame[1], psdu, payload_no_fcs);
        }
        /* Match esp_ieee802154.h: replace trailing FCS bytes with RSSI/LQI. */
        out_frame[1u + payload_no_fcs] = (uint8_t)rssi;
        out_frame[2u + payload_no_fcs] = lqi;
    }
    if (meta) {
        meta->valid = crc_ok;
        meta->crc_ok = crc_ok;
        meta->psdu_len = psdu_len;
        meta->lqi = lqi;
        meta->rssi = rssi;
        meta->chip_errors = total_err;
        meta->symbols_decoded = total_syms;
    }
    return crc_ok;
}

bool I154_IRAM c3_i154_phy_decode_ble_rx(const uint8_t *rx_payload,
                                         size_t rx_len,
                                         c3_i154_polarity_t pol,
                                         int8_t rssi,
                                         uint8_t out_frame[128],
                                         c3_i154_rx_meta_t *meta)
{
    if (meta) memset(meta, 0, sizeof(*meta));
    if (!rx_payload || rx_len < 12u) return false;

    /*
     * In the 2*sym0 + sym7 + symA (128-chip) window:
     *   +df: AA at bit 73 (32b), hdr0 at 105 (8b), len at 113 (8b) -> rx_payload starts at k=121 (7 SFD chips left).
     *   -df: AA at bit 65 (32b), hdr0 at  97 (8b), len at 105 (8b) -> rx_payload starts at k=113 (15 SFD chips left).
     * After skipping rem_sfd bits, PHR starts cleanly at k=128 (even).
     */
    uint8_t rem_sfd = (pol == C3_I154_POLARITY_NEG_DF)
                        ? C3_I154_PHY_REM_SFD_NEG_DF
                        : C3_I154_PHY_REM_SFD_POS_DF;
    size_t total_bits = rx_len * 8u;
    if (total_bits <= rem_sfd + 64u) return false;

    bool ok = decode_from_chips_cb(rx_payload, rem_sfd, 1u, total_bits, 128u,
                                   pol, rssi, out_frame, meta);
    if (meta) {
        meta->sfd_end_bit = rem_sfd;
        meta->best_phase = 0u;
    }
    return ok;
}

bool I154_IRAM c3_i154_phy_decode_raw_stream(const uint8_t *stream_bytes,
                                             size_t num_bits,
                                             uint8_t osr,
                                             c3_i154_polarity_t pol,
                                             int8_t rssi,
                                             uint8_t max_sfd_chip_err,
                                             uint8_t out_frame[128],
                                             c3_i154_rx_meta_t *meta)
{
    if (meta) memset(meta, 0, sizeof(*meta));
    if (!stream_bytes || osr == 0u) return false;

    /* Precompute 64-bit MSK image of SFD (sym7 + symA) for both parities.
     * SFD starts at an even chip index (k = 4*32 = 128), so parity=0. */
    uint8_t pol_xor = (pol == C3_I154_POLARITY_NEG_DF) ? 0u : 1u;
    uint64_t sfd_msk_even = 0u;
    uint64_t sfd_msk_odd = 0u;
    uint8_t cprev_e = (uint8_t)((c3_i154_chip_lut[0u] >> 31) & 1u);
    uint8_t cprev_o = cprev_e;
    for (unsigned i = 0u; i < 64u; ++i) {
        uint32_t sym = (i < 32u) ? c3_i154_chip_lut[7u] : c3_i154_chip_lut[0xAu];
        uint8_t ck = (uint8_t)((sym >> (i & 31u)) & 1u);
        sfd_msk_even |= ((uint64_t)chip_to_msk(ck, cprev_e, i, pol_xor) << i);
        sfd_msk_odd  |= ((uint64_t)chip_to_msk(ck, cprev_o, i + 1u, pol_xor) << i);
        cprev_e = ck;
        cprev_o = ck;
    }

    size_t min_frame_bits = (size_t)(64u + 64u + C3_I154_PHY_MIN_PSDU * 64u) * osr;
    if (num_bits < min_frame_bits) return false;

    /* Slide across oversampled stream, tracking best SFD hit. */
    bool found_any = false;
    uint8_t best_err = (uint8_t)(max_sfd_chip_err + 1u);
    size_t best_end = 0u;
    size_t best_k_after = 0u;
    uint8_t best_phase = 0u;

    size_t step = osr;
    for (uint8_t phase = 0u; phase < osr; ++phase) {
        uint64_t win = 0u;
        size_t pos = phase;
        size_t chip_count = 0u;
        while (pos < num_bits) {
            uint8_t bit = get_bit_lsb(stream_bytes, pos);
            win = (win >> 1) | ((uint64_t)bit << 63);
            ++chip_count;
            pos += step;
            if (chip_count < 64u) continue;

            uint8_t err_e = (uint8_t)__builtin_popcountll(win ^ sfd_msk_even);
            uint8_t err_o = (uint8_t)__builtin_popcountll(win ^ sfd_msk_odd);
            uint8_t err = (err_e <= err_o) ? err_e : err_o;
            size_t k_after = (err_e <= err_o) ? 0u : 1u;

            if (err <= max_sfd_chip_err && err < best_err) {
                /* Try decoding immediately so false SFD hits don't mask real ones. */
                c3_i154_rx_meta_t tmp;
                memset(&tmp, 0, sizeof(tmp));
                if (decode_from_chips_cb(stream_bytes, pos, step, num_bits, k_after,
                                         pol, rssi, out_frame, &tmp)) {
                    best_err = err;
                    best_end = pos;
                    best_k_after = k_after;
                    best_phase = phase;
                    found_any = true;
                    if (meta) {
                        *meta = tmp;
                        meta->sfd_end_bit = pos;
                        meta->best_phase = phase;
                    }
                    if (err == 0u) return true;
                }
            }
        }
    }

    if (found_any) {
        /* Re-decode winning hit so out_frame matches meta. */
        bool ok = decode_from_chips_cb(stream_bytes, best_end, step, num_bits,
                                       best_k_after, pol, rssi,
                                       out_frame, meta);
        if (meta) {
            meta->sfd_end_bit = best_end;
            meta->best_phase = best_phase;
        }
        return ok;
    }
    return false;
}
