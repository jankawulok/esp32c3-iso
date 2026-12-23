#include "c3_biginfo.h"
#include "c3_per_adv_biginfo.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void write_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void init_env(uint8_t env[96], uint8_t act_id, uint32_t pa_tx_hs,
                     uint8_t phy, uint8_t chm_upd_ind, uint8_t chm_acad_off,
                     uint8_t base_ext_hdr_len, uint8_t first_pkt_data_len,
                     uint32_t dur_hus)
{
    memset(env, 0, 96u);
    write_u32_le(env + 4u, pa_tx_hs);
    write_u32_le(env + 16u, dur_hus);
    env[61] = chm_upd_ind;
    env[82] = act_id;
    env[85] = phy;
    env[89] = chm_acad_off;
    env[90] = base_ext_hdr_len;
    env[91] = first_pkt_data_len;
}

static c3_biginfo_t sample_info(void)
{
    return (c3_biginfo_t){
        .offset = 100u,
        .offset_units = 0u,
        .iso_interval = 8u, /* 10 ms = 32 HS */
        .num_bis = 2u,
        .nse = 3u,
        .bn = 1u,
        .sub_interval_us = 1200u,
        .pto = 0u,
        .bis_spacing_us = 3600u,
        .irc = 3u,
        .max_pdu = 120u,
        .raw_octet12 = 0x12u,
        .seed_access_address = 0x9c8b7a65u,
        .sdu_interval_us = 10000u,
        .max_sdu = 120u,
        .base_crc_init = 0x5a3cu,
        .channel_map = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .phy = 1u, /* 2M */
        .framed = 0u,
        .payload_count = ((UINT64_C(1) << 39) - 2u),
    };
}

int main(void)
{
    /* 1. Encode/decode exact round-trip (including 39-bit payload_count high bits). */
    c3_biginfo_t src = sample_info();
    uint8_t ad[35];
    assert(c3_biginfo_encode_ad(&src, ad) == C3_BIGINFO_OK);
    assert(ad[0] == 0x22u && ad[1] == 0x2cu);
    c3_biginfo_t decoded;
    assert(c3_biginfo_decode(ad + 2, 33u, &decoded) == C3_BIGINFO_OK);
    assert(c3_biginfo_same_transport(&src, &decoded));
    assert(decoded.offset == src.offset && decoded.offset_units == src.offset_units);
    assert(decoded.raw_octet12 == src.raw_octet12);
    assert(decoded.payload_count == src.payload_count);
    assert(memcmp(decoded.channel_map, src.channel_map, 5u) == 0);

    /* Reject out-of-range fields. */
    c3_biginfo_t bad = src;
    bad.channel_map[4] = 0x20u;
    assert(c3_biginfo_encode_ad(&bad, ad) == C3_BIGINFO_BAD_ARGUMENT);
    bad = src;
    bad.payload_count = UINT64_C(1) << 39;
    assert(c3_biginfo_encode_ad(&bad, ad) == C3_BIGINFO_BAD_ARGUMENT);

    /* 2. BIG_Offset across 28-bit HS wraparound + 39-bit payload_count wraparound. */
    uint32_t pa = 0x0ffffff0u;
    uint32_t big = 0x0fffffe8u; /* Behind pa -> must advance across wrap. */
    uint64_t pcnt = (UINT64_C(1) << 39) - 1u;
    uint16_t off = 0u;
    uint8_t units = 9u;
    assert(c3_biginfo_compute_offset(pa, &big, &pcnt, 8u, &off, &units));
    assert(big == 0x00000008u); /* +32 HS mod 2^28 */
    assert(pcnt == 0u);         /* Wrapped cleanly mod 2^39 */
    assert(units == 0u && off == (24u * 625u / 2u) / 30u);

    /* 300 us units when offset >= 491460 us. */
    big = 1600u; /* 1600 HS = 500000 us ahead of 0 */
    pcnt = 42u;
    assert(c3_biginfo_compute_offset(0u, &big, &pcnt, 8u, &off, &units));
    assert(units == 1u && off == 500000u / 300u);

    /* Advance past < 2 HS (< 625 us) boundary. */
    big = 101u; /* Only 1 HS ahead of 100 */
    assert(c3_biginfo_compute_offset(100u, &big, &pcnt, 8u, &off, &units));
    assert(big == 133u && pcnt == 43u && units == 0u);

    /* 3. base_ext_hdr_len == 0: buf_off=0 (NO bogus ext_hdr_buf[0]=0x00), TXAELENGTH=36. */
    c3_per_adv_biginfo_state_t st;
    c3_biginfo_t info = sample_info();
    info.payload_count = 10u;
    assert(c3_per_adv_biginfo_set_unenc(&st, 2u, &info, 120u));
    uint8_t env[96];
    uint16_t txdesc[7] = {0};
    uint16_t cs[45] = {0};
    uint8_t ext_hdr[75];
    memset(ext_hdr, 0xa5, sizeof(ext_hdr));
    cs[16] = 2u; /* Base MAX_EVT_TIME = 2 slots */
    init_env(env, 2u, 100u, 1u, 0u, 0u, 0u, 40u, 1500u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_OK);
    assert(ext_hdr[0] == 0x22u && ext_hdr[1] == 0x2cu);
    assert((txdesc[3] & 0x3fu) == 36u); /* 1 (HW ExtHdrFlags) + 35 (BIGInfo AD) */
    assert((txdesc[1] >> 8) == (1u + 36u + 40u));
    assert(read_u32_le(env + 16u) == 1500u + 280u);
    assert(cs[16] == 3u); /* 2 + ceil(280 / 1250) */

    /* Wrong act_id is untouched. */
    init_env(env, 3u, 100u, 1u, 0u, 0u, 0u, 40u, 1500u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_WRONG_ACT);

    /* 4. Idempotent duration across repeated events and lld_per_adv_data_update rebuilds. */
    init_env(env, 2u, 100u, 1u, 0u, 0u, 0u, 40u, 1500u);
    write_u32_le(env + 16u, 1780u); /* Same stamped value from previous event */
    cs[16] = 3u;
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_OK);
    assert(read_u32_le(env + 16u) == 1780u && cs[16] == 3u); /* No drift/double-add */
    /* Simulate ROM data_update rebuilding base duration to 2000 HUS / 4 slots. */
    write_u32_le(env + 16u, 2000u);
    cs[16] = 4u;
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_OK);
    assert(read_u32_le(env + 16u) == 2280u && cs[16] == 5u);

    /* 5. TxPower (1 B) + ChMap ACAD (9 B) coexistence with unencrypted BIGInfo (35 B): 46 B <= 63 B. */
    memset(ext_hdr, 0xee, sizeof(ext_hdr));
    ext_hdr[0] = 0x05u; /* TxPower at [0], ChMap ACAD staged at [1..9] */
    txdesc[3] = 0x400bu;
    init_env(env, 2u, 100u, 1u, 1u, 1u, 2u, 50u, 1600u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_OK);
    assert(ext_hdr[0] == 0x05u);                    /* TxPower preserved */
    assert(ext_hdr[1] == 0xeeu && ext_hdr[9] == 0xeeu); /* ChMap ACAD preserved */
    assert(ext_hdr[10] == 0x22u && ext_hdr[11] == 0x2cu);
    assert((txdesc[3] & 0x3fu) == 46u);             /* 2 + 9 + 35 */
    assert((txdesc[3] & 0xffc0u) == 0x4000u);       /* Upper TXAEHEADER bits preserved */
    assert((txdesc[1] >> 8) == (1u + 46u + 50u));

    /* 6. TXADVLEN > 255 rejection. */
    init_env(env, 2u, 100u, 1u, 0u, 0u, 0u, 220u, 1600u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) ==
           C3_PA_STAMP_SKIPPED_ADVLEN_BUDGET);

    /* 7. Encrypted BIGInfo (59 B) + ChMap ACAD (9 B): 70 B > 63 B graceful deferral. */
    uint8_t enc_ad[59];
    memset(enc_ad, 0x11, sizeof(enc_ad));
    enc_ad[0] = 0x3au;
    enc_ad[1] = 0x2cu;
    assert(c3_per_adv_biginfo_set_enc_template(&st, 2u, &info, enc_ad, 140u));
    init_env(env, 2u, 100u, 1u, 1u, 1u, 2u, 40u, 1600u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) ==
           C3_PA_STAMP_SKIPPED_HDR_BUDGET);
    assert(st.skipped_chm_budget == 1u);
    /* Without ChMap ACAD (chm_upd_ind == 0): 2 + 59 = 61 B <= 63 B succeeds. */
    init_env(env, 2u, 100u, 1u, 0u, 1u, 2u, 40u, 1600u);
    assert(c3_per_adv_biginfo_stamp(&st, env, txdesc, cs, ext_hdr) == C3_PA_STAMP_OK);
    assert(ext_hdr[1] == 0x3au && ext_hdr[2] == 0x2cu);
    assert((txdesc[3] & 0x3fu) == 61u);
    assert(read_u32_le(env + 16u) == 1600u + 472u);
    /* Verify 1M PHY extra air-time helper. */
    assert(c3_per_adv_biginfo_extra_hus(false, 0u) == 560u);
    assert(c3_per_adv_biginfo_extra_hus(true, 0u) == 944u);

    puts("biginfo_acad: PASS");
    return 0;
}
