#include "c3_cis_acl_cs.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static c3_cis_acl_cs_config_t default_cfg(uint8_t act_id, c3_cis_ack_mode_t mode)
{
    c3_cis_acl_cs_config_t cfg = {
        .act_id = act_id,
        .role_peripheral = 1u,
        .tx_phy = C3_CIS_CS_PHY_2M,
        .rx_phy = C3_CIS_CS_PHY_2M,
        .nse = 3u,
        .bn_c_to_p = 1u,
        .bn_p_to_c = 0u,
        .ft_c_to_p = 1u,
        .ft_p_to_c = 1u,
        .max_pdu_c_to_p = 120u,
        .max_pdu_p_to_c = 0u,
        .access_address = 0x12345678u,
        .crc_init = 0xABCDEFu,
        .rx_win_us = 2500u,
        .sub_interval_us = 2000u,
        .chmap = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x1Fu},
        .ack_mode = mode,
    };
    return cfg;
}

static void test_helpers(void)
{
    assert(c3_cis_acl_cs_encode_rxwin(2500u) == 2500u);
    assert(c3_cis_acl_cs_encode_rxwin(16383u) == 16383u);
    assert(c3_cis_acl_cs_encode_rxwin(16384u) == (0x8000u | 27u));
    assert(c3_cis_acl_cs_encode_rxwin(20000u) == (0x8000u | 32u));

    assert(c3_cis_acl_cs_txdesc_em_offset(0u, 0u) == 0x1400u);
    assert(c3_cis_acl_cs_txdesc_em_offset(1u, 0u) == 0x1400u + 126u);
    assert(c3_cis_acl_cs_txdesc_em_offset(1u, 1u) == 0x1400u + 126u + 14u);

    assert(c3_cis_acl_cs_build_txphce(C3_CIS_ACK_MODE_NULL_NPI, 1u, 0u, false) == 0x0041u);
    assert(c3_cis_acl_cs_build_txphce(C3_CIS_ACK_MODE_NULL_NPI, 1u, 0u, true) == 0x0051u);
    assert(c3_cis_acl_cs_build_txphce(C3_CIS_ACK_MODE_ZERO_DATA, 0u, 0u, false) == 0x0000u);
    assert(c3_cis_acl_cs_build_txphce(C3_CIS_ACK_MODE_DATA_PDU, 0u, 100u, true) == 0x6410u);
}

static void test_init_and_apply_em(void)
{
    c3_cis_acl_cs_ctx_t ctx;
    c3_cis_acl_cs_config_t cfg = default_cfg(2u, C3_CIS_ACK_MODE_NULL_NPI);
    uint16_t tmpl[C3_CIS_CS_WORDS];
    memset(tmpl, 0, sizeof(tmpl));
    tmpl[C3_CIS_CS_W_CNTL] = 0x03C0u;
    tmpl[C3_CIS_CS_W_CRCINIT1] = 0xA500u;

    assert(c3_cis_acl_cs_init(&ctx, &cfg, tmpl));
    assert(ctx.cs_image[C3_CIS_CS_W_CNTL] == (0x03C0u | C3_CIS_CS_FMT_SLAVE));
    assert(ctx.cs_image[C3_CIS_CS_W_LINKCNTL] == (C3_CIS_CS_LINKCNTL_BASE | 2u));
    assert(ctx.cs_image[C3_CIS_CS_W_THRCORR] == (C3_CIS_CS_THRCORR_BASE | 0x05u));
    assert(ctx.cs_image[C3_CIS_CS_W_SYNCWL] == 0x5678u);
    assert(ctx.cs_image[C3_CIS_CS_W_SYNCWH] == 0x1234u);
    assert(ctx.cs_image[C3_CIS_CS_W_CRCINIT0] == 0xCDEFu);
    assert(ctx.cs_image[C3_CIS_CS_W_CRCINIT1] == 0xA5ABu);
    assert(ctx.cs_image[C3_CIS_CS_W_RXWINSZDEF] == 2500u);
    assert(ctx.cs_image[C3_CIS_CS_W_ACLTXDESCPTR] == c3_cis_acl_cs_txdesc_em_offset(2u, 0u));

    uint8_t ch0 = 0xFFu;
    assert(c3_cis_acl_cs_begin_event(&ctx, 17u, &ch0));
    assert(ch0 < 37u);
    assert(ctx.cs_image[C3_CIS_CS_W_HOPCNTL] == (uint16_t)(0xC000u | ch0));
    assert(ctx.cs_image[C3_CIS_CS_W_EVTCNT] == 17u);
    assert(ctx.tx_ring[0][C3_CIS_TXDESC_W_TXPTR] == c3_cis_acl_cs_txdesc_em_offset(2u, 1u));
    assert(ctx.tx_ring[0][C3_CIS_TXDESC_W_TXPHCE] == 0x0041u);
    assert((ctx.tx_ring[1][C3_CIS_TXDESC_W_TXPTR] & C3_CIS_TXPTR_DONE_BIT) != 0u);

    volatile uint16_t cs_mmio[C3_CIS_CS_WORDS] = {0};
    volatile uint16_t tx_mmio[2][C3_CIS_TXDESC_WORDS] = {{0}};
    /* Wrong activity id in LINKCNTL must fail closed */
    cs_mmio[C3_CIS_CS_W_LINKCNTL] = C3_CIS_CS_LINKCNTL_BASE | 1u;
    assert(!c3_cis_acl_cs_apply_em(&ctx, cs_mmio, tx_mmio));
    assert(ctx.em_verify_failures == 1u);

    /* Matching activity id applies cleanly */
    cs_mmio[C3_CIS_CS_W_LINKCNTL] = C3_CIS_CS_LINKCNTL_BASE | 2u;
    assert(c3_cis_acl_cs_apply_em(&ctx, cs_mmio, tx_mmio));
    assert(cs_mmio[C3_CIS_CS_W_SYNCWL] == 0x5678u);
    assert(tx_mmio[0][C3_CIS_TXDESC_W_TXPHCE] == 0x0041u);
}

static void test_subevent_flows(void)
{
    c3_cis_acl_cs_ctx_t ctx;
    c3_cis_acl_cs_config_t cfg = default_cfg(1u, C3_CIS_ACK_MODE_NULL_NPI);
    assert(c3_cis_acl_cs_init(&ctx, &cfg, NULL));

    volatile uint16_t cs_mmio[C3_CIS_CS_WORDS] = {0};
    volatile uint16_t tx_mmio[2][C3_CIS_TXDESC_WORDS] = {{0}};
    cs_mmio[C3_CIS_CS_W_LINKCNTL] = C3_CIS_CS_LINKCNTL_BASE | 1u;

    /* Flow 1: Copy-0 CRC error -> retry on Copy-1 -> good LLID=00 PDU + HW TXDONE */
    uint8_t ch0 = 0u, ch1 = 0u;
    assert(c3_cis_acl_cs_begin_event(&ctx, 1u, &ch0));
    assert(c3_cis_acl_cs_apply_em(&ctx, cs_mmio, tx_mmio));

    c3_cis_acl_cs_probe_result_t probe = {0};
    assert(c3_cis_acl_cs_on_subevent_eof(&ctx, false, 0u, 0u, tx_mmio, &ch1, &probe) ==
           C3_CIS_ACT_NEXT_SUBEVENT);
    assert(ch1 < 37u);
    assert(!probe.tx_done_observed);
    assert(ctx.active_tx_slot == 1u);
    assert((ctx.tx_ring[1][C3_CIS_TXDESC_W_TXPTR] & C3_CIS_TXPTR_DONE_BIT) == 0u);
    assert(ctx.tx_ring[1][C3_CIS_TXDESC_W_TXPHCE] == 0x0041u);

    assert(c3_cis_acl_cs_apply_em(&ctx, cs_mmio, tx_mmio));
    /* Simulate HW flipping NESN/SN/MD and setting TXDONE bit 15, preserving bit 6 NPI */
    tx_mmio[1][C3_CIS_TXDESC_W_TXPTR] |= C3_CIS_TXPTR_DONE_BIT;
    tx_mmio[1][C3_CIS_TXDESC_W_TXPHCE] = 0x0045u;
    assert(c3_cis_acl_cs_on_subevent_eof(&ctx, true, 0x00u, 100u, tx_mmio, NULL, &probe) ==
           C3_CIS_ACT_EVENT_DONE);
    assert(probe.tx_done_observed);
    assert(probe.tx_npi_preserved);
    assert(probe.rx_llid0_seen);
    assert(ctx.expected_rx_sn == 1u);
    assert(ctx.acks_txdone == 1u);

    /* Flow 2: All 3 subevents missed -> EVENT_DONE on subevent 2 */
    assert(c3_cis_acl_cs_begin_event(&ctx, 2u, &ch0));
    assert(c3_cis_acl_cs_on_subevent_eof(&ctx, false, 0u, 0u, tx_mmio, &ch1, NULL) ==
           C3_CIS_ACT_NEXT_SUBEVENT);
    assert(c3_cis_acl_cs_on_subevent_eof(&ctx, false, 0u, 0u, tx_mmio, &ch1, NULL) ==
           C3_CIS_ACT_NEXT_SUBEVENT);
    assert(c3_cis_acl_cs_on_subevent_eof(&ctx, false, 0u, 0u, tx_mmio, NULL, NULL) ==
           C3_CIS_ACT_EVENT_DONE);
    assert(ctx.event_closed && !ctx.event_active);

    /* Flow 3: Fallback zero-data mode & Central bidirectional PDU */
    c3_cis_acl_cs_config_t zcfg = default_cfg(3u, C3_CIS_ACK_MODE_ZERO_DATA);
    zcfg.role_peripheral = 0u;
    assert(c3_cis_acl_cs_init(&ctx, &zcfg, NULL));
    assert((ctx.cs_image[C3_CIS_CS_W_CNTL] & 0x1Fu) == C3_CIS_CS_FMT_MASTER);
    assert(c3_cis_acl_cs_begin_event(&ctx, 3u, &ch0));
    assert(ctx.tx_ring[0][C3_CIS_TXDESC_W_TXPHCE] == 0x0000u);

    c3_cis_acl_cs_config_t dcfg = default_cfg(3u, C3_CIS_ACK_MODE_DATA_PDU);
    dcfg.role_peripheral = 0u;
    dcfg.max_pdu_p_to_c = 100u;
    assert(c3_cis_acl_cs_init(&ctx, &dcfg, NULL));
    assert(c3_cis_acl_cs_begin_event(&ctx, 4u, &ch0));
    assert(c3_cis_acl_cs_stage_tx_ack(&ctx, 0u, 80u, 0x2000u, true));
    assert(ctx.tx_ring[0][C3_CIS_TXDESC_W_TXPHCE] == 0x5010u);
    assert(ctx.tx_ring[0][C3_CIS_TXDESC_W_TXDATAPTR] == 0x2000u);
}

int main(void)
{
    test_helpers();
    test_init_and_apply_em();
    test_subevent_flows();
    printf("CIS ACL CS ACK: PASS\n");
    return 0;
}
