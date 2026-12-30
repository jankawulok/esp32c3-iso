#include "c3_i154_phy.h"
#include "c3_i154_mac.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void build_ble_rx_view(const uint8_t *tx_bytes,
                              size_t tx_len,
                              c3_i154_polarity_t pol,
                              uint8_t out_rx[256],
                              size_t *out_rx_len)
{
    /* tx_bytes starts with 4B preamble (0x00 = 8*32 = 256 bits) + 1B SFD (0xA7 = 64 bits) = 320 bits.
     * Window 2*sym0 + sym7 + symA (128 chips) starts at bit 6*32 = 192:
     *   +df: AA is at 192+73=265, hdr0 at 297, len at 305, payload at 313 (7 chips before 320).
     *   -df: AA is at 192+65=257, hdr0 at 289, len at 297, payload at 305 (15 chips before 320). */
    size_t start_bit = (pol == C3_I154_POLARITY_NEG_DF) ? (192u + 65u + 48u) : (192u + 73u + 48u);
    size_t total_bits = tx_len * 8u;
    assert(start_bit < total_bits);
    size_t avail_bits = total_bits - start_bit;
    size_t avail_bytes = (avail_bits + 7u) / 8u;
    if (avail_bytes > 256u) avail_bytes = 256u;
    memset(out_rx, 0, avail_bytes);
    for (size_t i = 0u; i < avail_bits && (i >> 3) < avail_bytes; ++i) {
        size_t s = start_bit + i;
        uint8_t b = (uint8_t)((tx_bytes[s >> 3] >> (s & 7u)) & 1u);
        if (b) out_rx[i >> 3] |= (uint8_t)(1u << (i & 7u));
    }
    *out_rx_len = avail_bytes;
}

static uint32_t extract_bits_lsb(const uint8_t *buf, size_t start, unsigned count)
{
    uint32_t v = 0u;
    for (unsigned i = 0u; i < count; ++i) {
        size_t s = start + i;
        if ((buf[s >> 3] >> (s & 7u)) & 1u) {
            v |= (1u << i);
        }
    }
    return v;
}

static void test_sfd_aa_alignment(void)
{
    uint8_t frame[16] = {5u, 0x02u, 0x00u, 0x42u, 0u, 0u};
    uint8_t tx[C3_I154_PHY_MAX_TX_BYTES];
    size_t tx_len = 0u;

    assert(c3_i154_phy_encode_tx(frame, C3_I154_POLARITY_POS_DF, tx, sizeof(tx), &tx_len));
    assert(tx_len == (5u + 1u + 5u) * 8u);
    assert(extract_bits_lsb(tx, 192u + 73u, 32u) == C3_I154_PHY_AA_POS_DF);
    assert(extract_bits_lsb(tx, 192u + 73u + 32u, 8u) == C3_I154_PHY_HDR0_POS_DF);
    assert(extract_bits_lsb(tx, 192u + 73u + 40u, 8u) == C3_I154_PHY_BLE_LEN_POS_DF);

    assert(c3_i154_phy_encode_tx(frame, C3_I154_POLARITY_NEG_DF, tx, sizeof(tx), &tx_len));
    assert(extract_bits_lsb(tx, 192u + 65u, 32u) == C3_I154_PHY_AA_NEG_DF);
    assert(extract_bits_lsb(tx, 192u + 65u + 32u, 8u) == C3_I154_PHY_HDR0_NEG_DF);
    assert(extract_bits_lsb(tx, 192u + 65u + 40u, 8u) == C3_I154_PHY_BLE_LEN_NEG_DF);
}

static void test_crc16_and_channels(void)
{
    /* Known 802.15.4 Imm-ACK bytes {0x02, 0x00, 0x01}. */
    const uint8_t ack[] = {0x02u, 0x00u, 0x01u};
    uint16_t fcs = c3_i154_crc16(ack, sizeof(ack));
    uint8_t check[5] = {0x02u, 0x00u, 0x01u, (uint8_t)(fcs & 0xffu), (uint8_t)(fcs >> 8)};
    assert(c3_i154_crc16(check, sizeof(check)) == 0x0000u);

    static const uint8_t exp_ble[16] = {
        0u, 3u, 5u, 8u, 10u, 12u, 14u, 17u, 19u, 22u, 24u, 27u, 29u, 32u, 34u, 39u
    };
    static const uint8_t exp_k[16] = {
        1u, 4u, 6u, 9u, 11u, 14u, 16u, 19u, 21u, 24u, 26u, 29u, 31u, 34u, 36u, 39u
    };
    for (uint8_t ch = 11u; ch <= 26u; ++ch) {
        uint8_t ble_chnl = 0xffu, k = 0xffu, ft = 0xffu;
        assert(c3_i154_channel_to_ble_rf(ch, &ble_chnl, &k, &ft));
        assert(ble_chnl == exp_ble[ch - 11u]);
        assert(k == exp_k[ch - 11u]);
        assert(ft == (uint8_t)(3u + 5u * (ch - 11u)));
        assert(c3_i154_channel_to_ble_chnl(ch) == (int)exp_ble[ch - 11u]);
    }
    assert(!c3_i154_channel_to_ble_rf(10u, NULL, NULL, NULL));
    assert(!c3_i154_channel_to_ble_rf(27u, NULL, NULL, NULL));
    assert(c3_i154_channel_to_ble_chnl(10u) == -1);
    assert(c3_i154_channel_to_ble_chnl(27u) == -1);
}

static void make_test_frame(uint8_t frame[128], uint8_t psdu_len)
{
    memset(frame, 0, 128u);
    frame[0] = psdu_len;
    for (unsigned i = 1u; i <= (unsigned)(psdu_len - 2u); ++i) {
        frame[i] = (uint8_t)(0x10u + i * 7u);
    }
    if (psdu_len >= 5u) {
        frame[1] = 0x41u; /* Data, PAN ID compression */
        frame[2] = 0x88u; /* Short dst & src, ver 0 */
        frame[3] = 0x99u; /* Seq */
    }
}

static void test_roundtrip_mode_a_and_b(c3_i154_polarity_t pol)
{
    const uint8_t mode_a_lens[] = {5u, 20u, 25u, 29u};
    const uint8_t mode_b_lens[] = {5u, 25u, 57u, 127u};
    uint8_t tx[C3_I154_PHY_MAX_TX_BYTES];
    uint8_t rx_ble[256];
    uint8_t decoded[128];
    c3_i154_rx_meta_t meta;

    for (size_t idx = 0u; idx < sizeof(mode_a_lens); ++idx) {
        uint8_t len = mode_a_lens[idx];
        uint8_t frame[128];
        make_test_frame(frame, len);
        size_t tx_len = 0u;
        assert(c3_i154_phy_encode_tx(frame, pol, tx, sizeof(tx), &tx_len));
        size_t rx_len = 0u;
        build_ble_rx_view(tx, tx_len, pol, rx_ble, &rx_len);

        assert(c3_i154_phy_decode_ble_rx(rx_ble, rx_len, pol, -55, decoded, &meta));
        assert(meta.valid && meta.crc_ok && meta.psdu_len == len && meta.chip_errors == 0u);
        assert(decoded[0] == len);
        assert(memcmp(&decoded[1], &frame[1], len - 2u) == 0);
        assert((int8_t)decoded[len - 1u] == -55);
        assert(decoded[len] == meta.lqi);

        /* Inject 3 chip errors per symbol into RX payload and confirm DSSS recovery. */
        uint8_t noisy[256];
        memcpy(noisy, rx_ble, rx_len);
        uint8_t rem_sfd = (pol == C3_I154_POLARITY_NEG_DF)
                            ? C3_I154_PHY_REM_SFD_NEG_DF
                            : C3_I154_PHY_REM_SFD_POS_DF;
        for (size_t bit = rem_sfd; bit + 32u < rx_len * 8u; bit += 32u) {
            noisy[(bit + 2u) >> 3] ^= (uint8_t)(1u << ((bit + 2u) & 7u));
            noisy[(bit + 11u) >> 3] ^= (uint8_t)(1u << ((bit + 11u) & 7u));
            noisy[(bit + 25u) >> 3] ^= (uint8_t)(1u << ((bit + 25u) & 7u));
        }
        assert(c3_i154_phy_decode_ble_rx(noisy, rx_len, pol, -65, decoded, &meta));
        assert(meta.crc_ok && meta.chip_errors > 0u);
        assert(memcmp(&decoded[1], &frame[1], len - 2u) == 0);

        /* Bad FCS rejection: flip 32 bits inside payload byte 0 (4 full bytes)
         * so at least one nibble decodes to a different value and fails CRC-16. */
        size_t pbit = rem_sfd + 64u;
        for (size_t b = 0u; b < 32u; ++b) {
            noisy[(pbit + b) >> 3] ^= (uint8_t)(1u << ((pbit + b) & 7u));
        }
        assert(!c3_i154_phy_decode_ble_rx(noisy, rx_len, pol, -65, decoded, &meta));
        assert(!meta.crc_ok);
    }

    for (size_t idx = 0u; idx < sizeof(mode_b_lens); ++idx) {
        uint8_t len = mode_b_lens[idx];
        uint8_t frame[128];
        make_test_frame(frame, len);
        size_t tx_len = 0u;
        assert(c3_i154_phy_encode_tx(frame, pol, tx, sizeof(tx), &tx_len));
        if (len == 127u) assert(tx_len == 1064u);

        /* Direct 1x stream. */
        assert(c3_i154_phy_decode_raw_stream(tx, tx_len * 8u, 1u, pol, -50, 2u, decoded, &meta));
        assert(meta.crc_ok && meta.psdu_len == len);
        assert(memcmp(&decoded[1], &frame[1], len - 2u) == 0);

        /* 4x oversampled stream with 2-sample offset. */
        static uint8_t osr_buf[1064u * 4u + 16u];
        memset(osr_buf, 0, sizeof(osr_buf));
        size_t total_osr_bits = tx_len * 8u * 4u + 2u;
        for (size_t i = 0u; i < tx_len * 8u; ++i) {
            uint8_t b = (uint8_t)((tx[i >> 3] >> (i & 7u)) & 1u);
            if (!b) continue;
            for (unsigned r = 0u; r < 4u; ++r) {
                size_t d = 2u + i * 4u + r;
                osr_buf[d >> 3] |= (uint8_t)(1u << (d & 7u));
            }
        }
        assert(c3_i154_phy_decode_raw_stream(osr_buf, total_osr_bits, 4u, pol, -60, 2u, decoded, &meta));
        assert(meta.crc_ok && meta.psdu_len == len);
        assert(memcmp(&decoded[1], &frame[1], len - 2u) == 0);
    }
}

static void test_mac_filter_pending_and_pool(void)
{
    c3_i154_mac_t mac;
    c3_i154_mac_init(&mac);
    mac.panid = 0x1234u;
    mac.short_addr = 0x5678u;
    const uint8_t ext[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    memcpy(mac.ext_addr, ext, 8u);

    /* Data frame (type 1), PAN comp=1, dst short 0x5678, src short 0x2222. */
    uint8_t f_short[14] = {11u, 0x41u, 0x88u, 0x01u, 0x34u, 0x12u, 0x78u, 0x56u, 0x22u, 0x22u, 0xAAu, 0x00u, 0x00u};
    bool pending = false;
    assert(c3_i154_mac_filter_frame(&mac, f_short, &pending));
    assert(!pending);

    /* Add src short to pending table -> pending=true. */
    uint8_t src_s[2] = {0x22u, 0x22u};
    assert(c3_i154_mac_add_pending(&mac, src_s, true) == 0);
    assert(c3_i154_mac_filter_frame(&mac, f_short, &pending));
    assert(pending);

    /* Wrong PAN ID -> rejected unless promiscuous. */
    f_short[4] = 0x99u;
    assert(!c3_i154_mac_filter_frame(&mac, f_short, &pending));
    mac.promiscuous = true;
    assert(c3_i154_mac_filter_frame(&mac, f_short, &pending));
    mac.promiscuous = false;
    f_short[4] = 0x34u;

    /* Broadcast short dst 0xFFFF -> accepted. */
    f_short[6] = 0xffu;
    f_short[7] = 0xffu;
    assert(c3_i154_mac_filter_frame(&mac, f_short, &pending));

    /* Pending clear/reset & overflow. */
    assert(c3_i154_mac_clear_pending(&mac, src_s, true) == 0);
    assert(c3_i154_mac_clear_pending(&mac, src_s, true) == -3);
    for (unsigned i = 0u; i < C3_I154_PENDING_SHORT_MAX; ++i) {
        uint8_t s[2] = {(uint8_t)i, 0u};
        assert(c3_i154_mac_add_pending(&mac, s, true) == 0);
    }
    uint8_t overflow_s[2] = {0xffu, 0xffu};
    assert(c3_i154_mac_add_pending(&mac, overflow_s, true) == -2);
    c3_i154_mac_reset_pending(&mac, true);
    assert(c3_i154_mac_add_pending(&mac, overflow_s, true) == 0);

    /* Extended addr pending match. */
    assert(c3_i154_mac_add_pending(&mac, ext, false) == 0);
    assert(c3_i154_mac_match_pending_ext(&mac, ext));
    assert(c3_i154_mac_clear_pending(&mac, ext, false) == 0);
    assert(!c3_i154_mac_match_pending_ext(&mac, ext));

    /* RX pool exhaustion, atomic release, double-release, invalid ptr & full reuse. */
    uint8_t *slots[C3_I154_RX_POOL_SLOTS];
    for (unsigned i = 0u; i < C3_I154_RX_POOL_SLOTS; ++i) {
        slots[i] = c3_i154_mac_rx_alloc(&mac);
        assert(slots[i] != NULL);
    }
    assert(c3_i154_mac_rx_alloc(&mac) == NULL);
    assert(c3_i154_mac_rx_in_use_count(&mac) == C3_I154_RX_POOL_SLOTS);
    assert(!c3_i154_mac_rx_release(&mac, f_short));
    assert(!c3_i154_mac_rx_release(&mac, NULL));
    assert(c3_i154_mac_rx_release(&mac, slots[3]));
    assert(!c3_i154_mac_rx_release(&mac, slots[3]));
    assert(c3_i154_mac_rx_in_use_count(&mac) == C3_I154_RX_POOL_SLOTS - 1u);
    assert(c3_i154_mac_rx_alloc(&mac) == slots[3]);
    /* Release all 8 slots, reject double-release on every slot, then reallocate all 8. */
    for (unsigned i = 0u; i < C3_I154_RX_POOL_SLOTS; ++i) {
        assert(c3_i154_mac_rx_release(&mac, slots[i]));
        assert(!c3_i154_mac_rx_release(&mac, slots[i]));
    }
    assert(c3_i154_mac_rx_in_use_count(&mac) == 0u);
    for (unsigned i = 0u; i < C3_I154_RX_POOL_SLOTS; ++i) {
        assert(c3_i154_mac_rx_alloc(&mac) == slots[i]);
    }
    assert(c3_i154_mac_rx_in_use_count(&mac) == C3_I154_RX_POOL_SLOTS);
}

int main(void)
{
    test_sfd_aa_alignment();
    test_crc16_and_channels();
    test_roundtrip_mode_a_and_b(C3_I154_POLARITY_POS_DF);
    test_roundtrip_mode_a_and_b(C3_I154_POLARITY_NEG_DF);
    test_mac_filter_pending_and_pool();
    printf("i154_phy_mac: PASS\n");
    return 0;
}
