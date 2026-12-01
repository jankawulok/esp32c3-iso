#include "c3_cis_acl_cs.h"
#include <stddef.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif

static uint8_t count_chmap_bits(const uint8_t chmap[5])
{
    uint8_t total = 0u;
    for (unsigned i = 0u; i < 5u; ++i) {
        uint8_t mask = (i == 4u) ? (uint8_t)(chmap[i] & 0x1Fu) : chmap[i];
        while (mask != 0u) {
            total += (uint8_t)(mask & 1u);
            mask >>= 1u;
        }
    }
    return total;
}

uint16_t IRAM_ATTR c3_cis_acl_cs_encode_rxwin(uint32_t rx_win_us)
{
    if (rx_win_us < 16384u) {
        return (uint16_t)rx_win_us;
    }
    uint32_t slots = (rx_win_us + 624u) / 625u;
    if (slots > 0x7FFFu) {
        slots = 0x7FFFu;
    }
    return (uint16_t)(0x8000u | slots);
}

uint16_t IRAM_ATTR c3_cis_acl_cs_txdesc_em_offset(uint8_t act_id, uint8_t slot)
{
    return (uint16_t)(C3_CIS_TXDESC_BASE_OFF +
                      (uint16_t)act_id * C3_CIS_TXDESC_ACT_STRIDE +
                      (uint16_t)slot * C3_CIS_TXDESC_STRIDE_BYTES);
}

uint16_t IRAM_ATTR c3_cis_acl_cs_build_txphce(c3_cis_ack_mode_t mode,
                                              uint8_t llid,
                                              uint8_t payload_len,
                                              bool cie)
{
    uint16_t phce = 0u;
    if (mode == C3_CIS_ACK_MODE_NULL_NPI) {
        phce = C3_CIS_TXPHCE_NULL_NPI;
    } else if (mode == C3_CIS_ACK_MODE_ZERO_DATA) {
        phce = C3_CIS_TXPHCE_ZERO_DATA;
    } else {
        phce = (uint16_t)(llid & 0x03u) | ((uint16_t)payload_len << 8);
    }
    if (cie) {
        phce |= C3_CIS_TXPHCE_CIE_BIT;
    }
    return phce;
}

static void init_tx_ring(c3_cis_acl_cs_ctx_t *ctx)
{
    memset(ctx->tx_ring, 0, sizeof(ctx->tx_ring));
    for (uint8_t s = 0u; s < 2u; ++s) {
        uint8_t next_slot = (uint8_t)(s ^ 1u);
        uint16_t next_off = c3_cis_acl_cs_txdesc_em_offset(ctx->cfg.act_id, next_slot);
        ctx->tx_ring[s][C3_CIS_TXDESC_W_TXPTR] = (uint16_t)(C3_CIS_TXPTR_DONE_BIT | next_off);
    }
}

bool c3_cis_acl_cs_init(c3_cis_acl_cs_ctx_t *ctx,
                        const c3_cis_acl_cs_config_t *cfg,
                        const uint16_t template_cs[C3_CIS_CS_WORDS])
{
    if (!ctx || !cfg) {
        return false;
    }
    if (cfg->act_id >= C3_CIS_CS_MAX_ACT ||
        cfg->nse == 0u || cfg->nse > 31u ||
        cfg->bn_c_to_p == 0u || cfg->bn_c_to_p > cfg->nse ||
        cfg->ft_c_to_p == 0u ||
        cfg->max_pdu_c_to_p == 0u || cfg->max_pdu_c_to_p > 251u ||
        cfg->max_pdu_p_to_c > 251u ||
        cfg->tx_phy > C3_CIS_CS_PHY_2M ||
        cfg->rx_phy > C3_CIS_CS_PHY_2M ||
        cfg->rx_win_us < 20u || cfg->rx_win_us > 100000u ||
        cfg->crc_init > 0x00FFFFFFu ||
        cfg->ack_mode > C3_CIS_ACK_MODE_DATA_PDU ||
        count_chmap_bits(cfg->chmap) < 2u) {
        return false;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->cfg = *cfg;

    if (template_cs) {
        for (unsigned i = 0u; i < C3_CIS_CS_WORDS; ++i) {
            ctx->cs_image[i] = template_cs[i];
        }
    }

    uint8_t fmt = cfg->role_peripheral ? C3_CIS_CS_FMT_SLAVE : C3_CIS_CS_FMT_MASTER;
    uint16_t cntl_upper = (uint16_t)(ctx->cs_image[C3_CIS_CS_W_CNTL] & ~0x001Fu);
    ctx->cs_image[C3_CIS_CS_W_CNTL] = (uint16_t)(cntl_upper | fmt);
    ctx->cs_image[C3_CIS_CS_W_LINKCNTL] =
        (uint16_t)(C3_CIS_CS_LINKCNTL_BASE | (cfg->act_id & 0x1Fu));
    ctx->cs_image[C3_CIS_CS_W_THRCORR] =
        (uint16_t)(C3_CIS_CS_THRCORR_BASE | ((cfg->rx_phy & 3u) << 2) | (cfg->tx_phy & 3u));

    ctx->cs_image[C3_CIS_CS_W_SYNCWL] = (uint16_t)(cfg->access_address & 0xFFFFu);
    ctx->cs_image[C3_CIS_CS_W_SYNCWH] = (uint16_t)((cfg->access_address >> 16) & 0xFFFFu);
    ctx->cs_image[C3_CIS_CS_W_CRCINIT0] = (uint16_t)(cfg->crc_init & 0xFFFFu);
    uint16_t crc1_upper = (uint16_t)(ctx->cs_image[C3_CIS_CS_W_CRCINIT1] & 0xFF00u);
    ctx->cs_image[C3_CIS_CS_W_CRCINIT1] =
        (uint16_t)(crc1_upper | ((cfg->crc_init >> 16) & 0x00FFu));

    ctx->cs_image[C3_CIS_CS_W_HOPCNTL] = 0xC000u;
    ctx->cs_image[C3_CIS_CS_W_TXRXCNTL] = 0u;
    ctx->cs_image[C3_CIS_CS_W_RXWINSZDEF] = c3_cis_acl_cs_encode_rxwin(cfg->rx_win_us);
    ctx->cs_image[C3_CIS_CS_W_ACLTXDESCPTR] =
        c3_cis_acl_cs_txdesc_em_offset(cfg->act_id, 0u);

    ctx->cs_image[C3_CIS_CS_W_CHMAP0] =
        (uint16_t)cfg->chmap[0] | ((uint16_t)cfg->chmap[1] << 8);
    ctx->cs_image[C3_CIS_CS_W_CHMAP1] =
        (uint16_t)cfg->chmap[2] | ((uint16_t)cfg->chmap[3] << 8);
    ctx->cs_image[C3_CIS_CS_W_CHMAP2] = (uint16_t)(cfg->chmap[4] & 0x1Fu);
    ctx->cs_image[C3_CIS_CS_W_RXMAXBUF] = cfg->max_pdu_c_to_p;
    ctx->cs_image[C3_CIS_CS_W_RXMAXTIME] = 0u;
    ctx->cs_image[C3_CIS_CS_W_EVTCNT] = 0u;

    init_tx_ring(ctx);
    return true;
}

bool IRAM_ATTR c3_cis_acl_cs_stage_tx_ack(c3_cis_acl_cs_ctx_t *ctx,
                                          uint8_t llid,
                                          uint8_t payload_len,
                                          uint16_t data_em_ptr,
                                          bool cie)
{
    if (!ctx || ctx->active_tx_slot >= 2u) {
        return false;
    }
    if (ctx->cfg.ack_mode == C3_CIS_ACK_MODE_DATA_PDU && payload_len > ctx->cfg.max_pdu_p_to_c) {
        return false;
    }

    uint8_t slot = ctx->active_tx_slot;
    uint8_t next_slot = (uint8_t)(slot ^ 1u);
    uint16_t next_off = c3_cis_acl_cs_txdesc_em_offset(ctx->cfg.act_id, next_slot);

    ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXPTR] = (uint16_t)(next_off & C3_CIS_TXPTR_ADDR_MASK);
    ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXPHCE] =
        c3_cis_acl_cs_build_txphce(ctx->cfg.ack_mode, llid, payload_len, cie);
    ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXDATAPTR] = payload_len ? data_em_ptr : 0u;
    ctx->tx_ring[next_slot][C3_CIS_TXDESC_W_TXPTR] |= C3_CIS_TXPTR_DONE_BIT;

    ctx->cs_image[C3_CIS_CS_W_ACLTXDESCPTR] =
        c3_cis_acl_cs_txdesc_em_offset(ctx->cfg.act_id, slot);
    ++ctx->acks_armed;
    return true;
}

bool c3_cis_acl_cs_begin_event(c3_cis_acl_cs_ctx_t *ctx,
                               uint16_t cis_event_counter,
                               uint8_t *out_channel)
{
    if (!ctx || ctx->cfg.nse == 0u) {
        return false;
    }
    uint8_t ch = 0u;
    if (!c3_bis_channel_event(&ctx->ch_state, ctx->cfg.chmap,
                              ctx->cfg.access_address, cis_event_counter, &ch)) {
        return false;
    }

    ctx->cis_event_counter = cis_event_counter;
    ctx->subevent_idx = 0u;
    ctx->current_channel = ch;
    ctx->active_tx_slot = 0u;
    ctx->rx_in_event = 0u;
    ctx->event_active = true;
    ctx->event_closed = false;

    ctx->cs_image[C3_CIS_CS_W_HOPCNTL] = (uint16_t)(0xC000u | (ch & 0x3Fu));
    ctx->cs_image[C3_CIS_CS_W_EVTCNT] = cis_event_counter;

    uint8_t default_llid = (ctx->cfg.ack_mode == C3_CIS_ACK_MODE_NULL_NPI) ? 1u : 0u;
    if (!c3_cis_acl_cs_stage_tx_ack(ctx, default_llid, 0u, 0u, false)) {
        return false;
    }

    ++ctx->events_started;
    ++ctx->subevents_armed;
    if (out_channel) {
        *out_channel = ch;
    }
    return true;
}

bool IRAM_ATTR c3_cis_acl_cs_apply_em(c3_cis_acl_cs_ctx_t *ctx,
                                      volatile uint16_t cs_mmio[C3_CIS_CS_WORDS],
                                      volatile uint16_t tx_ring_mmio[2][C3_CIS_TXDESC_WORDS])
{
    if (!ctx || !cs_mmio || !tx_ring_mmio) {
        return false;
    }
    if ((cs_mmio[C3_CIS_CS_W_LINKCNTL] & 0x001Fu) != (ctx->cfg.act_id & 0x1Fu)) {
        ++ctx->em_verify_failures;
        return false;
    }

    static const uint8_t cs_indices[] = {
        C3_CIS_CS_W_CNTL,
        C3_CIS_CS_W_LINKCNTL,
        C3_CIS_CS_W_THRCORR,
        C3_CIS_CS_W_SYNCWL,
        C3_CIS_CS_W_SYNCWH,
        C3_CIS_CS_W_CRCINIT0,
        C3_CIS_CS_W_CRCINIT1,
        C3_CIS_CS_W_HOPCNTL,
        C3_CIS_CS_W_TXRXCNTL,
        C3_CIS_CS_W_RXWINSZDEF,
        C3_CIS_CS_W_ACLTXDESCPTR,
        C3_CIS_CS_W_CHMAP0,
        C3_CIS_CS_W_CHMAP1,
        C3_CIS_CS_W_CHMAP2,
        C3_CIS_CS_W_RXMAXBUF,
        C3_CIS_CS_W_RXMAXTIME,
        C3_CIS_CS_W_EVTCNT,
    };

    for (unsigned i = 0u; i < sizeof(cs_indices) / sizeof(cs_indices[0]); ++i) {
        uint8_t idx = cs_indices[i];
        cs_mmio[idx] = ctx->cs_image[idx];
    }

    for (unsigned s = 0u; s < 2u; ++s) {
        for (unsigned w = 0u; w < C3_CIS_TXDESC_WORDS; ++w) {
            tx_ring_mmio[s][w] = ctx->tx_ring[s][w];
        }
    }

    uint8_t slot = ctx->active_tx_slot;
    if (cs_mmio[C3_CIS_CS_W_LINKCNTL] != ctx->cs_image[C3_CIS_CS_W_LINKCNTL] ||
        cs_mmio[C3_CIS_CS_W_HOPCNTL] != ctx->cs_image[C3_CIS_CS_W_HOPCNTL] ||
        cs_mmio[C3_CIS_CS_W_ACLTXDESCPTR] != ctx->cs_image[C3_CIS_CS_W_ACLTXDESCPTR] ||
        tx_ring_mmio[slot][C3_CIS_TXDESC_W_TXPTR] != ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXPTR] ||
        tx_ring_mmio[slot][C3_CIS_TXDESC_W_TXPHCE] != ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXPHCE]) {
        ++ctx->em_verify_failures;
        return false;
    }

    return true;
}

c3_cis_subevent_action_t IRAM_ATTR c3_cis_acl_cs_on_subevent_eof(
    c3_cis_acl_cs_ctx_t *ctx,
    bool rx_crc_ok,
    uint8_t rx_hdr0,
    uint8_t rx_len,
    const volatile uint16_t tx_ring_mmio[2][C3_CIS_TXDESC_WORDS],
    uint8_t *out_next_channel,
    c3_cis_acl_cs_probe_result_t *out_probe)
{
    if (!ctx || !ctx->event_active || !tx_ring_mmio || ctx->active_tx_slot >= 2u) {
        return C3_CIS_ACT_FAULT;
    }

    uint8_t slot = ctx->active_tx_slot;
    uint16_t txptr_after = tx_ring_mmio[slot][C3_CIS_TXDESC_W_TXPTR];
    uint16_t txphce_after = tx_ring_mmio[slot][C3_CIS_TXDESC_W_TXPHCE];
    uint16_t txphce_before = ctx->tx_ring[slot][C3_CIS_TXDESC_W_TXPHCE];
    bool tx_done = (txptr_after & C3_CIS_TXPTR_DONE_BIT) != 0u;

    if (tx_done) {
        ++ctx->acks_txdone;
    } else {
        ++ctx->acks_missed_txdone;
    }

    c3_cis_acl_cs_probe_result_t probe = {
        .tx_armed = true,
        .tx_done_observed = tx_done,
        .tx_npi_preserved = (txphce_after & 0x0040u) == (txphce_before & 0x0040u),
        .rx_llid0_seen = false,
        .txphce_before = txphce_before,
        .txphce_after = txphce_after,
        .txptr_after = txptr_after,
        .rx_hdr0 = rx_hdr0,
        .rx_len = rx_len,
    };

    bool peer_cie = false;
    if (rx_crc_ok) {
        uint8_t llid = (uint8_t)(rx_hdr0 & 0x03u);
        uint8_t sn = (uint8_t)((rx_hdr0 >> 3) & 1u);
        uint8_t npi = (uint8_t)((rx_hdr0 >> 6) & 1u);
        bool hdr_ok = (rx_len <= ctx->cfg.max_pdu_c_to_p) &&
                      (npi ? (rx_len == 0u) : (llid != 3u));
        if (hdr_ok) {
            peer_cie = (rx_hdr0 & 0x10u) != 0u;
            if (llid == 0u && npi == 0u) {
                probe.rx_llid0_seen = true;
                ++ctx->rx_llid0_pdus;
            }
            if (npi == 0u && rx_len > 0u) {
                ++ctx->rx_valid_pdus;
                if (sn == ctx->expected_rx_sn) {
                    ctx->expected_rx_sn ^= 1u;
                    ++ctx->rx_in_event;
                }
            }
        }
    }

    if (out_probe) {
        *out_probe = probe;
    }

    if (ctx->rx_in_event >= ctx->cfg.bn_c_to_p || peer_cie ||
        (uint8_t)(ctx->subevent_idx + 1u) >= ctx->cfg.nse) {
        ctx->event_active = false;
        ctx->event_closed = true;
        return C3_CIS_ACT_EVENT_DONE;
    }

    uint8_t next_ch = 0u;
    if (!c3_bis_channel_next(&ctx->ch_state, &next_ch)) {
        ctx->event_active = false;
        return C3_CIS_ACT_FAULT;
    }

    ++ctx->subevent_idx;
    ctx->current_channel = next_ch;
    ctx->active_tx_slot ^= 1u;
    ctx->cs_image[C3_CIS_CS_W_HOPCNTL] = (uint16_t)(0xC000u | (next_ch & 0x3Fu));

    uint8_t next_llid = (ctx->cfg.ack_mode == C3_CIS_ACK_MODE_NULL_NPI) ? 1u : 0u;
    if (!c3_cis_acl_cs_stage_tx_ack(ctx, next_llid, 0u, 0u, false)) {
        ctx->event_active = false;
        return C3_CIS_ACT_FAULT;
    }

    ++ctx->subevents_armed;
    if (out_next_channel) {
        *out_next_channel = next_ch;
    }
    return C3_CIS_ACT_NEXT_SUBEVENT;
}
