#include "c3_biginfo.h"
#include "c3_bis_crypto.h"
#include "speaker_stream_pair.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <tinycrypt/aes.h>
#include <tinycrypt/ccm_mode.h>
#include <tinycrypt/constants.h>

typedef struct {
    bool valid;
    uint16_t length;
    uint16_t event_counter;
    uint8_t selected_subevent;
    uint8_t data[SPEAKER_PAIR_MAX_BYTES];
} recorded_ch_t;

typedef struct {
    uint8_t channels;
    recorded_ch_t ch[2];
} recorded_delivery_t;

static recorded_delivery_t g_deliveries[64];
static size_t g_delivery_count = 0u;
static bool g_can_deliver = true;

static void reset_log(void)
{
    memset(g_deliveries, 0, sizeof(g_deliveries));
    g_delivery_count = 0u;
    g_can_deliver = true;
}

static bool test_can_deliver(void)
{
    return g_can_deliver;
}

static void test_deliver(const c3_bis_receiver_frame_t *frames, uint8_t channels)
{
    assert(frames != NULL);
    assert(channels == 1u || channels == 2u);
    assert(g_delivery_count < (sizeof(g_deliveries) / sizeof(g_deliveries[0])));
    recorded_delivery_t *rec = &g_deliveries[g_delivery_count++];
    rec->channels = channels;
    for (uint8_t c = 0u; c < channels; ++c) {
        rec->ch[c].valid = frames[c].valid;
        rec->ch[c].length = frames[c].length;
        rec->ch[c].event_counter = frames[c].event_counter;
        rec->ch[c].selected_subevent = frames[c].selected_subevent;
        if (frames[c].valid && frames[c].payload != NULL && frames[c].length > 0u) {
            assert(frames[c].length <= SPEAKER_PAIR_MAX_BYTES);
            memcpy(rec->ch[c].data, frames[c].payload, frames[c].length);
        }
    }
}

static void fill_pattern(uint8_t *buf, uint16_t len, uint8_t tag)
{
    for (uint16_t i = 0u; i < len; ++i) {
        buf[i] = (uint8_t)(tag ^ (uint8_t)(i * 13u));
    }
}

static void test_1bis_mono_and_plc(void)
{
    speaker_stream_pair_t pair;
    uint8_t pkt[80];
    reset_log();
    speaker_stream_pair_reset(&pair, 1u, 1u, 80u);

    fill_pattern(pkt, 80u, 0x10u);
    speaker_stream_pair_offer(&pair, 1u, 10u, pkt, 80u, 1000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);
    assert(g_deliveries[0].channels == 1u);
    assert(g_deliveries[0].ch[0].valid);
    assert(g_deliveries[0].ch[0].length == 80u);
    assert(memcmp(g_deliveries[0].ch[0].data, pkt, 80u) == 0);

    /* Deliver counter 13 -> skips 11 & 12 as PLC, then delivers 13 valid. */
    fill_pattern(pkt, 80u, 0x13u);
    speaker_stream_pair_offer(&pair, 1u, 13u, pkt, 80u, 31000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 4u);
    assert(!g_deliveries[1].ch[0].valid && g_deliveries[1].ch[0].event_counter == 11u);
    assert(!g_deliveries[2].ch[0].valid && g_deliveries[2].ch[0].event_counter == 12u);
    assert(g_deliveries[3].ch[0].valid && g_deliveries[3].ch[0].event_counter == 13u);
    assert(memcmp(g_deliveries[3].ch[0].data, pkt, 80u) == 0);

    /* Duplicate/stale counter is ignored; invalid BIS index (BIS2) ignored in mono BIS1 mode. */
    speaker_stream_pair_offer(&pair, 1u, 12u, pkt, 80u, 32000LL,
                              test_can_deliver, test_deliver);
    speaker_stream_pair_offer(&pair, 2u, 14u, pkt, 80u, 33000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 4u);

    /* Truncated/invalid non-zero length is rejected; 0-length report delivers PLC for counter 14. */
    speaker_stream_pair_offer(&pair, 1u, 14u, pkt, 40u, 34000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 4u);
    speaker_stream_pair_offer(&pair, 1u, 14u, NULL, 0u, 34500LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 5u);
    assert(!g_deliveries[4].ch[0].valid && g_deliveries[4].ch[0].event_counter == 14u);
}

static void test_1bis_bis2_and_packed_stereo(void)
{
    speaker_stream_pair_t pair;
    uint8_t packed[160];
    reset_log();
    /* single_bis == 2, packed 2-channel 1-BIS payload (sdu_bytes = 160). */
    speaker_stream_pair_reset(&pair, 1u, 2u, 160u);

    fill_pattern(packed, 160u, 0x42u);
    /* BIS1 packet must be ignored when single_bis == 2. */
    speaker_stream_pair_offer(&pair, 1u, 5u, packed, 160u, 5000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 0u);

    speaker_stream_pair_offer(&pair, 2u, 5u, packed, 160u, 6000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);
    assert(g_deliveries[0].channels == 1u);
    assert(g_deliveries[0].ch[0].valid);
    assert(g_deliveries[0].ch[0].length == 160u);
    assert(g_deliveries[0].ch[0].selected_subevent == 2u);
    assert(memcmp(g_deliveries[0].ch[0].data, packed, 160u) == 0);
}

static void test_2bis_pairing_ooo_wrap_and_deadline(void)
{
    speaker_stream_pair_t pair;
    uint8_t left[80], right[80];
    reset_log();
    speaker_stream_pair_reset(&pair, 2u, 1u, 80u);

    /* Counter at 39-bit boundary: BIS2 arrives before BIS1 (out of order). */
    uint64_t ctr0 = SPEAKER_PAIR_MASK; /* 0x7FFFFFFFFF */
    uint64_t ctr1 = 0u;                /* wrapped 39-bit counter */
    uint64_t ctr2 = 1u;

    fill_pattern(right, 80u, 0x91u);
    fill_pattern(left, 80u, 0x81u);
    speaker_stream_pair_offer(&pair, 2u, ctr0, right, 80u, 10000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 0u);

    speaker_stream_pair_offer(&pair, 1u, ctr0, left, 80u, 10500LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);
    assert(pair.last_delivered_counter == ctr0);
    assert(g_deliveries[0].channels == 2u);
    assert(g_deliveries[0].ch[0].valid && memcmp(g_deliveries[0].ch[0].data, left, 80u) == 0);
    assert(g_deliveries[0].ch[1].valid && memcmp(g_deliveries[0].ch[1].data, right, 80u) == 0);

    /* Wraparound counter 0 gets only BIS1, then expires after deadline while counter 1 is complete. */
    pair.deadline_us = 7934LL;
    fill_pattern(left, 80u, 0xA1u);
    speaker_stream_pair_offer(&pair, 1u, ctr1, left, 80u, 20000LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);

    uint8_t left2[80], right2[80];
    fill_pattern(left2, 80u, 0xB1u);
    fill_pattern(right2, 80u, 0xB2u);
    speaker_stream_pair_offer(&pair, 1u, ctr2, left2, 80u, 25000LL,
                              test_can_deliver, test_deliver);
    speaker_stream_pair_offer(&pair, 2u, ctr2, right2, 80u, 25500LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u); /* blocked by pending ctr1 */

    /* Before deadline: still blocked. */
    speaker_stream_pair_flush(&pair, 20000LL + 7934LL - 1LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);

    /* At deadline: ctr1 delivers BIS1 valid + BIS2 PLC, then ctr2 immediately drains both valid! */
    speaker_stream_pair_flush(&pair, 20000LL + 7934LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 3u);
    assert(pair.last_delivered_counter == ctr2);
    assert(g_deliveries[1].ch[0].valid && !g_deliveries[1].ch[1].valid);
    assert(memcmp(g_deliveries[1].ch[0].data, left, 80u) == 0);
    assert(g_deliveries[2].ch[0].valid && g_deliveries[2].ch[1].valid);
    assert(memcmp(g_deliveries[2].ch[0].data, left2, 80u) == 0);
    assert(memcmp(g_deliveries[2].ch[1].data, right2, 80u) == 0);
}

static void test_multi_session_resets(void)
{
    speaker_stream_pair_t pair;
    uint8_t pkt[160];

    /* Session 1: 2-BIS stereo @ 80 bytes */
    reset_log();
    speaker_stream_pair_reset(&pair, 2u, 1u, 80u);
    fill_pattern(pkt, 80u, 0x01u);
    speaker_stream_pair_offer(&pair, 1u, 500u, pkt, 80u, 1000LL, test_can_deliver, test_deliver);
    speaker_stream_pair_offer(&pair, 2u, 500u, pkt, 80u, 1100LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u && g_deliveries[0].channels == 2u);

    /* Session 2: 1-BIS packed stereo @ 160 bytes */
    reset_log();
    speaker_stream_pair_reset(&pair, 1u, 1u, 160u);
    fill_pattern(pkt, 160u, 0x02u);
    speaker_stream_pair_offer(&pair, 1u, 12u, pkt, 160u, 2000LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u && g_deliveries[0].channels == 1u &&
           g_deliveries[0].ch[0].length == 160u);

    /* Session 3: 1-BIS BIS2 mono @ 100 bytes */
    reset_log();
    speaker_stream_pair_reset(&pair, 1u, 2u, 100u);
    fill_pattern(pkt, 100u, 0x03u);
    speaker_stream_pair_offer(&pair, 2u, 99u, pkt, 100u, 3000LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u && g_deliveries[0].channels == 1u &&
           g_deliveries[0].ch[0].length == 100u &&
           g_deliveries[0].ch[0].selected_subevent == 2u);
}

static void test_encrypted_biginfo_decrypt_and_pair(void)
{
    static const uint8_t bcode[16] = {
        0x42, 0xc3, 0xb8, 0x72, 0x6e, 0x65, 0x20, 0x48,
        0x6f, 0x75, 0x73, 0x65, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t gskd[16] = {
        0x2a, 0xe7, 0xd4, 0xee, 0xfb, 0xfc, 0x0a, 0x90,
        0x9a, 0xbb, 0xf6, 0x32, 0x3d, 0x8b, 0x18, 0x55
    };
    uint8_t wire[57];
    memset(wire, 0, sizeof(wire));
    for (unsigned i = 0u; i < 8u; ++i) {
        wire[33u + i] = (uint8_t)(i + 1u);
    }
    memcpy(wire + 41u, gskd, 16u);

    c3_biginfo_t info;
    c3_biginfo_security_t sec;
    assert(c3_biginfo_decode(wire, sizeof(wire), &info) == C3_BIGINFO_ENCRYPTED_UNSUPPORTED);
    assert(c3_biginfo_security_decode(wire, sizeof(wire), &info, &sec) == C3_BIGINFO_OK);
    assert(sec.encrypted);

    c3_bis_crypto_t ctx = {0};
    assert(c3_bis_crypto_init(&ctx, bcode, &sec, 0x61f370e9u));

    /* Derive GSK via TinyCrypt reference and encrypt L + R frames at 120 bytes each (+ 4-byte MIC). */
    uint8_t gsk[16];
    assert(c3_bis_crypto_gsk(bcode, gskd, gsk));
    struct tc_aes_key_sched_struct ref_aes;
    assert(tc_aes128_set_encrypt_key(&ref_aes, gsk) == TC_CRYPTO_SUCCESS);

    speaker_stream_pair_t pair;
    reset_log();
    speaker_stream_pair_reset(&pair, 2u, 1u, 120u);

    uint8_t plain_l[120], plain_r[120], cipher_l[124], cipher_r[124];
    fill_pattern(plain_l, 120u, 0x51u);
    fill_pattern(plain_r, 120u, 0x52u);

    uint64_t ctr = UINT64_C(0x0012345678);
    uint8_t hdr_l = 0x01u;
    uint8_t hdr_r = 0x3du;
    uint8_t aad_l = hdr_l & 0xc3u;
    uint8_t aad_r = hdr_r & 0xc3u;
    uint8_t nonce[13];
    for (unsigned i = 0u; i < 5u; ++i) {
        nonce[i] = (uint8_t)(ctr >> (8u * i));
    }
    nonce[4] |= 0x80u;
    memcpy(nonce + 5u, ctx.iv, 8u);

    struct tc_ccm_mode_struct ccm;
    assert(tc_ccm_config(&ccm, &ref_aes, nonce, 13u, 4u) == TC_CRYPTO_SUCCESS);
    assert(tc_ccm_generation_encryption(cipher_l, 124u, &aad_l, 1u, plain_l, 120u, &ccm) ==
           TC_CRYPTO_SUCCESS);
    assert(tc_ccm_config(&ccm, &ref_aes, nonce, 13u, 4u) == TC_CRYPTO_SUCCESS);
    assert(tc_ccm_generation_encryption(cipher_r, 124u, &aad_r, 1u, plain_r, 120u, &ccm) ==
           TC_CRYPTO_SUCCESS);

    uint8_t dec_l[120], dec_r[120];
    size_t dec_l_len = 0u, dec_r_len = 0u;
    assert(c3_bis_crypto_decrypt(&ctx, ctr, hdr_l, cipher_l, 124u, dec_l, sizeof(dec_l), &dec_l_len));
    assert(c3_bis_crypto_decrypt(&ctx, ctr, hdr_r, cipher_r, 124u, dec_r, sizeof(dec_r), &dec_r_len));
    assert(dec_l_len == 120u && dec_r_len == 120u);

    speaker_stream_pair_offer(&pair, 1u, ctr, dec_l, (uint16_t)dec_l_len, 100000LL,
                              test_can_deliver, test_deliver);
    speaker_stream_pair_offer(&pair, 2u, ctr, dec_r, (uint16_t)dec_r_len, 100100LL,
                              test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);
    assert(g_deliveries[0].channels == 2u);
    assert(g_deliveries[0].ch[0].valid && memcmp(g_deliveries[0].ch[0].data, plain_l, 120u) == 0);
    assert(g_deliveries[0].ch[1].valid && memcmp(g_deliveries[0].ch[1].data, plain_r, 120u) == 0);

    /* Wrong Broadcast_Code must fail decryption so MIC failure tracking catches Bad_Code. */
    uint8_t wrong_bcode[16];
    memcpy(wrong_bcode, bcode, 16u);
    wrong_bcode[0] ^= 0xffu;
    c3_bis_crypto_t wrong_ctx = {0};
    assert(c3_bis_crypto_init(&wrong_ctx, wrong_bcode, &sec, 0x61f370e9u));
    assert(!c3_bis_crypto_decrypt(&wrong_ctx, ctr, hdr_l, cipher_l, 124u, dec_l, sizeof(dec_l), &dec_l_len));
}

static void test_2bis_double_miss_no_stall(void)
{
    speaker_stream_pair_t pair;
    uint8_t left[80], right[80];
    reset_log();
    speaker_stream_pair_reset(&pair, 2u, 1u, 80u);

    fill_pattern(left, 80u, 0x10u);
    fill_pattern(right, 80u, 0x20u);
    speaker_stream_pair_offer(&pair, 1u, 10u, left, 80u, 1000LL, test_can_deliver, test_deliver);
    speaker_stream_pair_offer(&pair, 2u, 10u, right, 80u, 1100LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 1u);
    assert(g_deliveries[0].ch[0].valid && g_deliveries[0].ch[1].valid);
    assert(g_deliveries[0].ch[0].event_counter == 10u);

    /* Counter 11 completely missed; counter 12 BIS1 arrives -> 11 flushes immediately as dual PLC. */
    fill_pattern(left, 80u, 0x12u);
    fill_pattern(right, 80u, 0x22u);
    speaker_stream_pair_offer(&pair, 1u, 12u, left, 80u, 21000LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 2u);
    assert(!g_deliveries[1].ch[0].valid && !g_deliveries[1].ch[1].valid);
    assert(g_deliveries[1].ch[0].event_counter == 11u);

    /* Counter 12 BIS2 arrives -> counter 12 delivers both valid. */
    speaker_stream_pair_offer(&pair, 2u, 12u, right, 80u, 21500LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 3u);
    assert(g_deliveries[2].ch[0].valid && g_deliveries[2].ch[1].valid);
    assert(g_deliveries[2].ch[0].event_counter == 12u);
    assert(memcmp(g_deliveries[2].ch[0].data, left, 80u) == 0);
    assert(memcmp(g_deliveries[2].ch[1].data, right, 80u) == 0);

    /* Two consecutive double misses (13, 14) followed by 15 BIS1+BIS2. */
    fill_pattern(left, 80u, 0x15u);
    fill_pattern(right, 80u, 0x25u);
    speaker_stream_pair_offer(&pair, 1u, 15u, left, 80u, 51000LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 5u);
    assert(!g_deliveries[3].ch[0].valid && !g_deliveries[3].ch[1].valid &&
           g_deliveries[3].ch[0].event_counter == 13u);
    assert(!g_deliveries[4].ch[0].valid && !g_deliveries[4].ch[1].valid &&
           g_deliveries[4].ch[0].event_counter == 14u);

    speaker_stream_pair_offer(&pair, 2u, 15u, right, 80u, 51500LL, test_can_deliver, test_deliver);
    assert(g_delivery_count == 6u);
    assert(g_deliveries[5].ch[0].valid && g_deliveries[5].ch[1].valid);
    assert(g_deliveries[5].ch[0].event_counter == 15u);
    assert(memcmp(g_deliveries[5].ch[0].data, left, 80u) == 0);
    assert(memcmp(g_deliveries[5].ch[1].data, right, 80u) == 0);
}

int main(void)
{
    test_1bis_mono_and_plc();
    test_1bis_bis2_and_packed_stereo();
    test_2bis_pairing_ooo_wrap_and_deadline();
    test_multi_session_resets();
    test_encrypted_biginfo_decrypt_and_pair();
    test_2bis_double_miss_no_stall();
    puts("Auracast speaker Mode B (1/2-BIS pairing, wrap/PLC, multi-session, AES-CCM): PASS");
    return 0;
}
