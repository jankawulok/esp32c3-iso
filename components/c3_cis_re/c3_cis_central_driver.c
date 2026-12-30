#include "c3_cis_central_driver.h"
#include "c3_native_iso_cig.h"
#include <string.h>

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "sdkconfig.h"
#include "c3_activity_guard.h"
#include "c3_bt_probe.h"
#include "c3_rt_sched.h"
#include "c3_sync_probe.h"
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#define CIS_IRAM IRAM_ATTR
#define CIS_DRAM DRAM_ATTR
extern uintptr_t *r_ip_funcs_p;
extern uintptr_t *r_plf_funcs_p;
extern uint8_t *p_lld_env;
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t activity_raw);
#else
#define CIS_IRAM
#define CIS_DRAM
#endif

#define CIS_HS_MASK           0x0fffffffu
#define CIS_PCNT_MASK         ((UINT64_C(1) << 39) - 1u)
#define CIS_CS_EM_BASE        0x0400u
#define CIS_CS_STRIDE         90u
#define CIS_TXDESC_EM_BASE    0x1400u
#define CIS_TXDESC_PER_ACT    9u
#define CIS_TXDESC_STRIDE     14u
#define CIS_FORMAT_CONN_MST   2u
#define CIS_RXWINSZ_DEFAULT   0x0050u /* 80 us RX window for P->C reply */
#define CIS_DEFAULT_PRIO      250u
#define CIS_TOKEN_BASE        0x551000u

#define CIS_MMIO_RWBLECNTL    0x60031000u
#define CIS_WHIT_DSB_BIT      (1u << 14)
#define CIS_NESN_DSB_BIT      (1u << 18)
#define CIS_SN_DSB_BIT        (1u << 19)
#define CIS_MMIO_RFTESTCNTL   0x600310d0u

static inline uint16_t CIS_IRAM cis_txdesc_em_offset(uint8_t act_id)
{
    return (uint16_t)(CIS_TXDESC_EM_BASE +
                      (uint16_t)act_id * CIS_TXDESC_PER_ACT * CIS_TXDESC_STRIDE);
}

static uint32_t CIS_IRAM cis_airtime_hus(uint8_t wire_len, uint8_t phy)
{
    if (phy == 1u) {
        return (11u + (uint32_t)wire_len) * 8u;
    }
    return (10u + (uint32_t)wire_len) * 16u;
}

static void CIS_IRAM cis_add_us(uint32_t base_hs,
                                uint32_t base_fine_hus,
                                uint32_t add_us,
                                uint32_t *out_hs,
                                uint32_t *out_fine_hus)
{
    uint32_t total_fine = base_fine_hus + add_us * 2u;
    uint32_t add_hs = total_fine / 625u;
    uint32_t fine = total_fine % 625u;
    *out_hs = (base_hs + add_hs) & CIS_HS_MASK;
    *out_fine_hus = fine;
}

static unsigned count_chmap_bits(const uint8_t chmap[5])
{
    unsigned n = 0u;
    for (unsigned ch = 0u; ch < 37u; ++ch) {
        if (chmap[ch / 8u] & (1u << (ch % 8u))) {
            ++n;
        }
    }
    return n;
}

bool c3_cis_central_chan_init(c3_cis_central_chan_t *ch,
                              const c3_cis_central_cfg_t *cfg)
{
    if (!ch || !cfg ||
        cfg->nse == 0u || cfg->nse > C3_CIS_CENTRAL_MAX_NSE ||
        cfg->bn_c_to_p > 1u || cfg->bn_p_to_c > 1u ||
        (cfg->bn_c_to_p == 0u && cfg->bn_p_to_c == 0u) ||
        cfg->phy > 1u ||
        cfg->iso_interval < 4u || cfg->iso_interval > 3200u ||
        cfg->access_address == 0u ||
        cfg->act_id >= 10u ||
        cfg->first_anchor_fine_hus >= 625u ||
        (cfg->chmap[4] & 0xe0u) != 0u ||
        count_chmap_bits(cfg->chmap) < 2u) {
        return false;
    }
    if (cfg->nse > 1u && cfg->sub_interval_us < 1200u) {
        return false;
    }
    if (cfg->encrypted &&
        (cfg->max_pdu_c_to_p > C3_CIS_CRYPTO_MAX_PLAIN ||
         cfg->max_pdu_p_to_c > C3_CIS_CRYPTO_MAX_PLAIN)) {
        return false;
    }

    memset(ch, 0, sizeof(*ch));
    ch->cfg = *cfg;
    if (ch->cfg.ft_c_to_p == 0u) ch->cfg.ft_c_to_p = 1u;
    if (ch->cfg.ft_p_to_c == 0u) ch->cfg.ft_p_to_c = 1u;
    if (ch->cfg.supervision_events == 0u) ch->cfg.supervision_events = 100u;

    if (cfg->encrypted) {
        if (!c3_cis_crypto_init(&ch->crypto, cfg->sk_msb, cfg->iv_acl_le, cfg->access_address)) {
            return false;
        }
    }

    ch->anchor_hs = cfg->first_anchor_hs & CIS_HS_MASK;
    ch->anchor_fine_hus = cfg->first_anchor_fine_hus;
    ch->active = true;
    ch->phase = C3_CIS_LINK_IND_SENT;
    return true;
}

void c3_cis_central_chan_reset(c3_cis_central_chan_t *ch)
{
    if (!ch) return;
    c3_cis_crypto_clear(&ch->crypto);
    memset(ch, 0, sizeof(*ch));
}

bool c3_cis_central_chan_begin_event(c3_cis_central_chan_t *ch,
                                     const uint8_t *sdu,
                                     uint8_t sdu_len,
                                     uint16_t seq_num,
                                     bool has_sdu)
{
    if (!ch || !ch->active) {
        return false;
    }
    if (has_sdu && sdu_len > ch->cfg.max_pdu_c_to_p) {
        return false;
    }

    /* CSA#2 channel selection for cisEventCounter + NSE subevents (Vol 6 Part B §4.5.8.3.6). */
    c3_bis_channel_t cs = {0};
    uint8_t ch0 = 0u;
    if (!c3_bis_channel_event(&cs, ch->cfg.chmap, ch->cfg.access_address,
                              ch->cis_event_counter, &ch0)) {
        return false;
    }
    ch->channels[0] = ch0;
    for (uint8_t k = 1u; k < ch->cfg.nse; ++k) {
        if (!c3_bis_channel_next(&cs, &ch->channels[k])) {
            return false;
        }
    }

    ch->subevent_idx = 0u;
    ch->tx_acked_in_event = 0u;
    ch->rx_done_in_event = 0u;
    ch->event_closed = false;
    ch->peer_cie = false;
    ch->any_rx_in_event = false;

    /* Load next C->P SDU only if previous SDU was ACKed or flushed. */
    if (!ch->tx_pending && ch->cfg.bn_c_to_p > 0u) {
        ch->tx_seq_num = seq_num;
        ch->tx_ft_age = 0u;
        if (has_sdu && sdu_len > 0u && sdu) {
            if (ch->cfg.encrypted) {
                size_t wire_len = 0u;
                /* AAD masks SN/NESN/CIE/NPI (0xA3), so LLID=0x00 is invariant across retries. */
                if (!c3_cis_crypto_encrypt(&ch->crypto, ch->tx_payload_count, true,
                                           C3_CIS_CENTRAL_LLID_UNFRAMED_END,
                                           sdu, sdu_len,
                                           ch->tx_wire, sizeof(ch->tx_wire), &wire_len)) {
                    ++ch->crypto_err_cnt;
                    return false;
                }
                ch->tx_wire_len = (uint8_t)wire_len;
            } else {
                memcpy(ch->tx_wire, sdu, sdu_len);
                ch->tx_wire_len = sdu_len;
            }
            ch->tx_pending = true;
        } else {
            /* No SDU queued -> will transmit CIS Null PDU (NPI=1, len=0). */
            ch->tx_wire_len = 0u;
            ch->tx_pending = false;
        }
    }
    return true;
}

bool CIS_IRAM c3_cis_central_chan_prepare_subevent(const c3_cis_central_chan_t *ch,
                                                   c3_cis_subevent_tx_t *out)
{
    if (!ch || !ch->active || !out || ch->event_closed ||
        ch->subevent_idx >= ch->cfg.nse) {
        return false;
    }

    uint8_t k = ch->subevent_idx;
    bool send_data = (ch->tx_pending && ch->tx_acked_in_event < ch->cfg.bn_c_to_p);
    bool is_null = !send_data;
    bool tx_finished_if_acked = is_null;
    bool rx_finished = (ch->rx_done_in_event >= ch->cfg.bn_p_to_c);
    bool local_cie = (k + 1u >= ch->cfg.nse) || (tx_finished_if_acked && rx_finished);

    uint8_t hdr0;
    uint8_t wire_len;
    uint8_t sn_for_air;
    if (is_null) {
        /* BLE 5.2+ CIS Null PDU: LLID=00, NPI=1 (0x40), SN=0 (RFU), NESN=rx_nesn, CIE. */
        sn_for_air = 0u;
        hdr0 = (uint8_t)(0x40u |
                         ((ch->rx_nesn & 1u) << 2) |
                         (local_cie ? 0x10u : 0x00u));
        wire_len = 0u;
    } else {
        sn_for_air = ch->tx_sn & 1u;
        hdr0 = (uint8_t)(C3_CIS_CENTRAL_LLID_UNFRAMED_END |
                         ((ch->rx_nesn & 1u) << 2) |
                         (sn_for_air << 3) |
                         (local_cie ? 0x10u : 0x00u));
        wire_len = ch->tx_wire_len;
    }

    uint32_t sub_hs = 0u, sub_fine = 0u;
    cis_add_us(ch->anchor_hs, ch->anchor_fine_hus,
               (uint32_t)k * ch->cfg.sub_interval_us, &sub_hs, &sub_fine);

    uint8_t max_rx_wire = ch->cfg.max_pdu_p_to_c;
    if (ch->cfg.encrypted && max_rx_wire > 0u) {
        max_rx_wire = (uint8_t)(max_rx_wire + C3_CIS_CRYPTO_MIC_LEN);
    }
    uint32_t tx_air = cis_airtime_hus(wire_len, ch->cfg.phy);
    uint32_t rx_air = cis_airtime_hus(max_rx_wire, ch->cfg.phy);
    uint32_t dur_hus = tx_air + 300u + rx_air + 300u; /* TX + T_IFS + RX + margin */
    if (dur_hus < 1250u) {
        dur_hus = 1250u;
    }

    uint16_t td_off = cis_txdesc_em_offset(ch->cfg.act_id);
    memset(out, 0, sizeof(*out));
    out->coarse_hs = sub_hs;
    out->fine_hus = sub_fine;
    out->dur_hus = dur_hus;
    out->channel = ch->channels[k];
    out->header_byte0 = hdr0;
    out->wire_len = wire_len;
    out->subevent_idx = k;
    out->is_null_pdu = is_null;
    out->local_cie = local_cie;
    out->tx_sn = sn_for_air;
    out->rx_nesn = ch->rx_nesn & 1u;

    /* Build FORMAT=2 (Master) CS image (CRYPT_EN=0, MAXEVTIME=1, LAST_EMPTY=0). */
    out->cs_image[0] = CIS_FORMAT_CONN_MST;
    out->cs_image[1] = ch->cfg.act_id;
    out->cs_image[2] = (uint16_t)((ch->cfg.phy & 3u) | ((ch->cfg.phy & 3u) << 2));
    out->cs_image[6] = (uint16_t)(ch->cfg.access_address & 0xffffu);
    out->cs_image[7] = (uint16_t)((ch->cfg.access_address >> 16) & 0xffffu);
    out->cs_image[8] = (uint16_t)(ch->cfg.crc_init & 0xffffu);
    out->cs_image[9] = (uint16_t)((ch->cfg.crc_init >> 16) & 0x00ffu);
    out->cs_image[11] = (uint16_t)(out->channel & 0x3fu);
    /* CS+24[12]=NESN, CS+24[13]=SN, CS+24[14]=LAST_EMPTY(0).
     * When SN_DSB=1 (RWBLECNTL[19]), OTA SN comes verbatim from TXDESC+2[3] (=0 on Null).
     * Setting CS+24[13]=!tx_sn on Null lets HW retire TXDESC[0] cleanly if peer.NESN==tx_sn. */
    uint8_t cs_sn_bit = is_null ? (uint8_t)((ch->tx_sn ^ 1u) & 1u) : (out->tx_sn & 1u);
    out->cs_image[12] = (uint16_t)((ch->cfg.tx_pwr_idx & 0x00ffu) |
                                   ((uint16_t)(out->rx_nesn & 1u) << 12) |
                                   ((uint16_t)cs_sn_bit << 13));
    out->cs_image[13] = CIS_RXWINSZ_DEFAULT;
    out->cs_image[14] = td_off;
    out->cs_image[16] = 1u; /* MAXEVTIME=1: single exchange ceiling verified at 124B+84B */
    out->cs_image[20] = max_rx_wire ? max_rx_wire : 4u;

    out->txdesc_image[0] = 0u; /* TXDONE cleared */
    out->txdesc_image[1] = (uint16_t)hdr0 | ((uint16_t)wire_len << 8);
    out->txdesc_image[2] = ch->cfg.em_tx_buf;
    return true;
}

static void CIS_IRAM push_tx_comp(c3_cis_central_chan_t *ch, bool flushed)
{
    uint32_t head = ch->tx_comp_head;
    if ((head - ch->tx_comp_tail) >= C3_CIS_CENTRAL_TX_COMP_CAP) {
        return;
    }
    uint32_t anchor_us = (uint32_t)(((uint64_t)ch->anchor_hs * 625u + ch->anchor_fine_hus) / 2u);
    ch->tx_comp[head % C3_CIS_CENTRAL_TX_COMP_CAP] = (c3_cis_tx_comp_t){
        .seq_num = ch->tx_seq_num,
        .anchor_ts_us = anchor_us,
        .offset_us = ch->cfg.cis_offset_us,
        .flushed = flushed,
    };
    __asm__ volatile("" ::: "memory");
    ch->tx_comp_head = head + 1u;
}

static void CIS_IRAM push_rx_raw(c3_cis_central_chan_t *ch,
                                 uint8_t hdr0,
                                 const uint8_t *payload,
                                 uint8_t len)
{
    uint32_t head = ch->rx_head;
    if ((head - ch->rx_tail) >= C3_CIS_CENTRAL_RX_RING_CAP ||
        len > C3_CIS_CENTRAL_MAX_WIRE) {
        return;
    }
    c3_cis_rx_raw_t *slot = &ch->rx_ring[head % C3_CIS_CENTRAL_RX_RING_CAP];
    slot->payload_count = ch->rx_payload_count;
    slot->anchor_ts_us = (uint32_t)(((uint64_t)ch->anchor_hs * 625u + ch->anchor_fine_hus) / 2u);
    slot->seq_num = ch->rx_seq_num++;
    slot->header_byte0 = hdr0;
    slot->wire_len = len;
    if (len > 0u && payload) {
        for (unsigned i = 0u; i < len; ++i) {
            slot->wire[i] = payload[i];
        }
    }
    __asm__ volatile("" ::: "memory");
    ch->rx_head = head + 1u;
}

void CIS_IRAM c3_cis_central_chan_on_subevent_rx(c3_cis_central_chan_t *ch,
                                                 bool tx_was_null,
                                                 bool has_rx,
                                                 uint16_t rx_status_word,
                                                 uint16_t rx_header_word,
                                                 const uint8_t *rx_payload,
                                                 uint8_t rx_len)
{
    if (!ch || !ch->active) {
        return;
    }
    ++ch->subevents_tx;
    ++ch->subevent_idx;

    if (!has_rx) {
        return;
    }
    /* Filter RXDESC hardware error bits (SYNC/TIME/LEN/CRC=0x08/MIC) BEFORE
     * updating ARQ or feeding SW AES-CCM. Ignore LLIDERR(0x20) & SNERR(0x40). */
    if ((rx_status_word & C3_CIS_CENTRAL_RXDESC_ERR_MASK) != 0u) {
        ++ch->rx_crc_err_cnt;
        return;
    }

    ++ch->rx_valid_cnt;
    ch->any_rx_in_event = true;
    ch->supervision_miss = 0u;
    if (ch->phase == C3_CIS_LINK_IND_SENT) {
        ch->phase = C3_CIS_LINK_ESTABLISHED;
    }

    uint8_t hdr0 = (uint8_t)(rx_header_word & 0xffu);
    uint8_t peer_nesn = (uint8_t)((hdr0 >> 2) & 1u);
    uint8_t peer_sn = (uint8_t)((hdr0 >> 3) & 1u);
    bool peer_cie = (hdr0 & 0x10u) != 0u;
    bool peer_npi = (hdr0 & 0x40u) != 0u;

    /* 1. C->P ACK check (only when Central sent a Data PDU, not Null). */
    if (!tx_was_null && ch->tx_pending && peer_nesn != (ch->tx_sn & 1u)) {
        ch->tx_sn ^= 1u;
        ch->tx_payload_count = (ch->tx_payload_count + 1u) & CIS_PCNT_MASK;
        ++ch->tx_acked_in_event;
        ++ch->tx_acked_cnt;
        ch->tx_pending = false;
        ch->tx_ft_age = 0u;
        push_tx_comp(ch, false);
    }

    /* 2. P->C Data vs. Null (NPI=1 MUST NOT advance rx_nesn or cisPayloadCounter;
     *    zero-length Data PDUs advance rx_nesn but MUST NOT advance cisPayloadCounter
     *    per BLE Core Spec Vol 6 Part E §2.1). */
    if (peer_npi) {
        ++ch->rx_null_cnt;
    } else if (peer_sn == (ch->rx_nesn & 1u)) {
        ch->rx_nesn ^= 1u;
        ++ch->rx_done_in_event;
        push_rx_raw(ch, hdr0, rx_payload, rx_len);
        if (rx_len > 0u) {
            ch->rx_payload_count = (ch->rx_payload_count + 1u) & CIS_PCNT_MASK;
        }
    } else {
        ++ch->rx_dup_cnt;
    }

    /* 3. Early close if peer set CIE=1 and Central has no more data to send,
     *    OR if both C->P and P->C bursts are already complete. */
    if (peer_cie) {
        ch->peer_cie = true;
    }
    bool tx_done = (!ch->tx_pending || ch->tx_acked_in_event >= ch->cfg.bn_c_to_p);
    bool rx_done = (ch->rx_done_in_event >= ch->cfg.bn_p_to_c);
    if ((peer_cie && tx_done) || (tx_done && rx_done)) {
        ch->event_closed = true;
    }
}

bool c3_cis_central_chan_end_event(c3_cis_central_chan_t *ch)
{
    if (!ch || !ch->active) {
        return false;
    }
    ++ch->events_run;
    ch->cis_event_counter = (uint16_t)(ch->cis_event_counter + 1u);
    ch->anchor_hs = (ch->anchor_hs + (uint32_t)ch->cfg.iso_interval * 4u) & CIS_HS_MASK;

    /* Flush un-ACKed C->P SDU once FT events have elapsed (Core Vol 6 Part B §4.5.13.4). */
    if (ch->tx_pending) {
        ++ch->tx_ft_age;
        if (ch->tx_ft_age >= ch->cfg.ft_c_to_p) {
            ch->tx_sn ^= 1u;
            ch->tx_payload_count = (ch->tx_payload_count + 1u) & CIS_PCNT_MASK;
            ch->tx_pending = false;
            ch->tx_ft_age = 0u;
            ++ch->tx_flushed_cnt;
            push_tx_comp(ch, true);
        }
    }

    if (!ch->any_rx_in_event) {
        ++ch->supervision_miss;
        if (ch->supervision_miss >= ch->cfg.supervision_events) {
            return false;
        }
    }
    return true;
}

bool c3_cis_central_chan_pop_rx(c3_cis_central_chan_t *ch,
                                c3_cis_rx_raw_t *out)
{
    if (!ch || !out || ch->rx_head == ch->rx_tail) {
        return false;
    }
    *out = ch->rx_ring[ch->rx_tail % C3_CIS_CENTRAL_RX_RING_CAP];
    __asm__ volatile("" ::: "memory");
    ch->rx_tail = ch->rx_tail + 1u;
    return true;
}

bool c3_cis_central_chan_pop_tx_comp(c3_cis_central_chan_t *ch,
                                     c3_cis_tx_comp_t *out)
{
    if (!ch || !out || ch->tx_comp_head == ch->tx_comp_tail) {
        return false;
    }
    *out = ch->tx_comp[ch->tx_comp_tail % C3_CIS_CENTRAL_TX_COMP_CAP];
    __asm__ volatile("" ::: "memory");
    ch->tx_comp_tail = ch->tx_comp_tail + 1u;
    return true;
}

/* ================= ESP32-C3 Runtime Backend ================= */

#if defined(ESP_PLATFORM) && defined(__riscv) && C3_CIS_RE_CIS_CENTRAL_RF

typedef struct {
    bool in_use;
    bool est_notified;
    uint16_t acl_handle;
    uint8_t acl_link_id;
    esp_ble_iso_chan_t *iso_chan;
    c3_cis_llcp_req_t req;
    c3_cis_central_chan_t ch;
    c3_cis_subevent_tx_t cur_sub;
    _Alignas(4) uint32_t node[9];
    uint16_t cs_saved[C3_CIS_CENTRAL_CS_WORDS];
    bool cs_saved_valid;
    volatile bool sub_in_flight;
} cis_rt_slot_t;

static CIS_DRAM cis_rt_slot_t g_cis_slots[C3_CIS_CENTRAL_MAX_CIS];
static CIS_DRAM uint32_t g_cis_prog[8];
static CIS_DRAM uint32_t g_cis_token;
static CIS_DRAM uint8_t g_cis_active_idx;
static CIS_DRAM volatile bool g_cis_radio_busy;
static CIS_DRAM uint32_t g_cis_saved_rwble;
static CIS_DRAM TaskHandle_t g_cis_task;
static CIS_DRAM volatile bool g_cis_stopping;
static CIS_DRAM bool g_cis_ops_registered;

static void cis_evt_start_cbk(uintptr_t elt);
static void cis_evt_canceled_cbk(uintptr_t elt);
static void cis_frame_cbk(uint32_t coarse, uint32_t token, uint32_t status);

static inline uint16_t CIS_IRAM cis_cs_em_offset(uint8_t act_id)
{
    return (uint16_t)(CIS_CS_EM_BASE + (uint16_t)act_id * CIS_CS_STRIDE);
}

static inline void *CIS_IRAM cis_em_map(uint16_t em_off)
{
    typedef void *(*emi_map_fn_t)(uint16_t);
    return ((emi_map_fn_t)r_plf_funcs_p[188u / 4u])(em_off);
}

static inline uint16_t cis_acl_buf_alloc(uint16_t size)
{
    typedef uint16_t (*alloc_fn_t)(uint16_t);
    return ((alloc_fn_t)r_ip_funcs_p[0x0c4u / 4u])(size);
}

static inline void cis_acl_buf_free(uint16_t em_off)
{
    typedef void (*free_fn_t)(uint16_t);
    ((free_fn_t)r_ip_funcs_p[0x0ccu / 4u])(em_off);
}

static void CIS_IRAM cis_notify_task_isr(void)
{
    if (g_cis_task) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(g_cis_task, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
    }
}

static bool CIS_IRAM cis_node_decode(uintptr_t node, uint8_t *out_idx)
{
    for (uint8_t i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
        if (node == (uintptr_t)g_cis_slots[i].node) {
            if (out_idx) *out_idx = i;
            return true;
        }
    }
    return false;
}

static inline void CIS_IRAM cis_restore_mmio_isr(void)
{
    volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)CIS_MMIO_RWBLECNTL;
    volatile uint32_t *rftest = (volatile uint32_t *)(uintptr_t)CIS_MMIO_RFTESTCNTL;
    *rftest = 0u;
    uint32_t mask = CIS_WHIT_DSB_BIT | CIS_NESN_DSB_BIT | CIS_SN_DSB_BIT;
    uint32_t keep = g_cis_saved_rwble & (CIS_NESN_DSB_BIT | CIS_SN_DSB_BIT);
    *rwble = (*rwble & ~mask) | keep;
}

static bool CIS_IRAM cis_drain_rx_isr(uint8_t act_id,
                                      uint16_t *out_d1,
                                      uint16_t *out_d2,
                                      uint8_t out_buf[C3_CIS_CENTRAL_MAX_WIRE],
                                      uint8_t *out_len)
{
    bool got = false;
    for (unsigned n = 0u; n < 8u; ++n) {
        if (!__real_r_lld_rxdesc_check_hack(act_id)) {
            break;
        }
        if (!p_lld_env) {
            break;
        }
        uint8_t cursor = p_lld_env[216u];
        if (cursor >= 10u) {
            break;
        }
        volatile uint16_t *d =
            (volatile uint16_t *)((uintptr_t)cis_em_map(0x1000u) + 20u * cursor);
        if ((d[6] >> 11) != act_id) {
            break;
        }
        if (!got) {
            *out_d1 = d[1];
            *out_d2 = d[2];
            uint8_t len = (uint8_t)(d[2] >> 8);
            if (len > C3_CIS_CENTRAL_MAX_WIRE) {
                len = C3_CIS_CENTRAL_MAX_WIRE;
            }
            *out_len = len;
            if (len > 0u && d[9] != 0u) {
                const volatile uint8_t *p = (const volatile uint8_t *)cis_em_map(d[9]);
                for (unsigned i = 0u; i < len; ++i) {
                    out_buf[i] = p[i];
                }
            }
            got = true;
        }
#if C3_CIS_RE_LEAN_BUILD
        __asm__ volatile("call r_lld_rxdesc_free" :::
            "ra", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
            "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#else
        __asm__ volatile("call __real_r_lld_rxdesc_free" :::
            "ra", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
            "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
#endif
    }
    return got;
}

static bool CIS_IRAM cis_insert_subevent_node(uint8_t idx)
{
    cis_rt_slot_t *sl = &g_cis_slots[idx];
    if (!c3_cis_central_chan_prepare_subevent(&sl->ch, &sl->cur_sub)) {
        return false;
    }
    uint32_t *node = sl->node;
    for (unsigned i = 0u; i < 9u; ++i) node[i] = 0u;
    node[1] = sl->cur_sub.coarse_hs & CIS_HS_MASK;
    node[2] = sl->cur_sub.fine_hus;
    node[4] = sl->cur_sub.dur_hus;
    node[5] = (uint32_t)CIS_DEFAULT_PRIO << 16; /* mode=0 (NO_ASAP) */
    node[6] = (uint32_t)(uintptr_t)cis_evt_start_cbk;
    node[8] = (uint32_t)(uintptr_t)cis_evt_canceled_cbk;
    if (c3_rt_sched_insert((uintptr_t)node) == 0u) {
        sl->sub_in_flight = true;
        return true;
    }
    ++sl->ch.subevents_skipped;
    return false;
}

static void CIS_IRAM cis_frame_cbk(uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)coarse;
    if (status == 2u || status == 3u) {
        return;
    }
    if (!g_cis_radio_busy || token != g_cis_token || g_cis_active_idx >= C3_CIS_CENTRAL_MAX_CIS) {
        return;
    }
    cis_rt_slot_t *sl = &g_cis_slots[g_cis_active_idx];
    cis_restore_mmio_isr();

    uint16_t d1 = 0u, d2 = 0u;
    uint8_t rx_len = 0u;
    uint8_t rx_buf[C3_CIS_CENTRAL_MAX_WIRE];
    bool has_rx = false;
    if (status == 4u) {
        ++sl->ch.subevents_skipped;
        ++sl->ch.subevent_idx;
    } else {
        has_rx = cis_drain_rx_isr(sl->ch.cfg.act_id, &d1, &d2, rx_buf, &rx_len);
        c3_cis_central_chan_on_subevent_rx(&sl->ch, sl->cur_sub.is_null_pdu,
                                           has_rx, d1, d2, rx_buf, rx_len);
    }

    g_cis_radio_busy = false;
    sl->sub_in_flight = false;
    (void)c3_rt_sched_remove((uintptr_t)sl->node, 1u);

    /* If more subevents remain in this CIS event (and not early-closed), queue next subevent. */
    if (!g_cis_stopping && sl->in_use && !sl->ch.event_closed &&
        sl->ch.subevent_idx < sl->ch.cfg.nse) {
        if (!cis_insert_subevent_node(g_cis_active_idx)) {
            cis_notify_task_isr();
        }
    } else {
        cis_notify_task_isr();
    }
}

static void CIS_IRAM cis_evt_start_cbk(uintptr_t elt)
{
    uint8_t idx = 0u;
    if (!cis_node_decode(elt, &idx) || g_cis_radio_busy || !g_cis_slots[idx].in_use) {
        return;
    }
    cis_rt_slot_t *sl = &g_cis_slots[idx];
    const c3_cis_subevent_tx_t *sub = &sl->cur_sub;

    volatile uint16_t *cs = (volatile uint16_t *)cis_em_map(cis_cs_em_offset(sl->ch.cfg.act_id));
    volatile uint16_t *td = (volatile uint16_t *)cis_em_map(cis_txdesc_em_offset(sl->ch.cfg.act_id));
    uint8_t *buf = (uint8_t *)cis_em_map(sl->ch.cfg.em_tx_buf);
    if (!cs || !td || !buf) {
        sl->ch.fault = 0x41u;
        sl->sub_in_flight = false;
        (void)c3_rt_sched_remove(elt, 1u);
        cis_notify_task_isr();
        return;
    }

    for (unsigned w = 0u; w < C3_CIS_CENTRAL_CS_WORDS; ++w) {
        cs[w] = sub->cs_image[w];
    }
    for (unsigned w = 0u; w < C3_CIS_CENTRAL_TXDESC_WORDS; ++w) {
        td[w] = sub->txdesc_image[w];
    }
    if (!sub->is_null_pdu && sub->wire_len > 0u) {
        for (unsigned i = 0u; i < sub->wire_len; ++i) {
            buf[i] = sl->ch.tx_wire[i];
        }
    }

    volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)CIS_MMIO_RWBLECNTL;
    volatile uint32_t *rftest = (volatile uint32_t *)(uintptr_t)CIS_MMIO_RFTESTCNTL;
    g_cis_saved_rwble = *rwble;
    *rwble = (g_cis_saved_rwble & ~CIS_WHIT_DSB_BIT) | CIS_NESN_DSB_BIT | CIS_SN_DSB_BIT;
    *rftest = 0u;

    ++g_cis_token;
    for (unsigned w = 0u; w < 8u; ++w) g_cis_prog[w] = 0u;
    g_cis_prog[0] = (uint32_t)(uintptr_t)cis_frame_cbk;
    g_cis_prog[1] = sub->coarse_hs & CIS_HS_MASK;
    g_cis_prog[2] = sub->fine_hus;
    g_cis_prog[3] = sub->dur_hus;
    g_cis_prog[4] = g_cis_token;
    uint8_t *pb = (uint8_t *)g_cis_prog;
    pb[20] = 5u;
    pb[23] = 15u;
    pb[24] = sl->ch.cfg.act_id;
    pb[26] = 1u;

    g_cis_active_idx = idx;
    g_cis_radio_busy = true;
    if (!c3_rt_sched_prog_push(g_cis_prog)) {
        cis_restore_mmio_isr();
        g_cis_radio_busy = false;
        sl->sub_in_flight = false;
        sl->ch.fault = 0x51u;
        ++sl->ch.subevents_skipped;
        (void)c3_rt_sched_remove(elt, 1u);
        cis_notify_task_isr();
    }
}

static void CIS_IRAM cis_evt_canceled_cbk(uintptr_t elt)
{
    uint8_t idx = 0u;
    if (!cis_node_decode(elt, &idx)) {
        return;
    }
    cis_rt_slot_t *sl = &g_cis_slots[idx];
    ++sl->ch.subevents_skipped;
    ++sl->ch.subevent_idx;
    sl->sub_in_flight = false;
    cis_notify_task_isr();
}

static bool CIS_IRAM cis_is_node(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb)
{
    if (start_cb != (uint32_t)(uintptr_t)cis_evt_start_cbk ||
        cancel_cb != (uint32_t)(uintptr_t)cis_evt_canceled_cbk) {
        return false;
    }
    return cis_node_decode(node, NULL);
}

static bool CIS_IRAM cis_verify_frame(uint32_t cb, uint32_t token)
{
    return g_cis_radio_busy &&
           cb == (uint32_t)(uintptr_t)cis_frame_cbk &&
           token == g_cis_token && g_cis_token != 0u;
}

static bool CIS_IRAM cis_prepared_program(uintptr_t node, const void *desc)
{
    return desc == (const void *)g_cis_prog && cis_node_decode(node, NULL);
}

static bool cis_read_acl_crc_init(uint8_t link_id, uint32_t *out_crc_init)
{
    if (!out_crc_init || link_id >= 10u || !r_plf_funcs_p) {
        return false;
    }
    const volatile uint16_t *cs = (const volatile uint16_t *)cis_em_map(cis_cs_em_offset(link_id));
    if (!cs || !esp_ptr_in_dram((const void *)cs)) {
        return false;
    }
    *out_crc_init = (uint32_t)cs[8] | (((uint32_t)(cs[9] & 0x00ffu)) << 16);
    return *out_crc_init != 0u;
}

static uint32_t cis_generate_aa(uint32_t seed, uint8_t cis_id)
{
    uint32_t aa = (seed ^ (0x5a3c96a5u + (uint32_t)cis_id * 0x13572468u)) | 0x00000001u;
    if (aa == 0x8e89bed6u || aa == 0u) {
        aa ^= 0x12345678u;
    }
    return aa;
}

static void cis_release_slot(cis_rt_slot_t *sl)
{
    if (!sl->in_use) return;
    (void)c3_rt_sched_remove((uintptr_t)sl->node, 0u);
    if (sl->cs_saved_valid) {
        volatile uint16_t *cs = (volatile uint16_t *)cis_em_map(cis_cs_em_offset(sl->ch.cfg.act_id));
        if (cs) {
            for (unsigned w = 0u; w < C3_CIS_CENTRAL_CS_WORDS; ++w) {
                cs[w] = sl->cs_saved[w];
            }
        }
        sl->cs_saved_valid = false;
    }
    if (sl->ch.cfg.em_tx_buf) {
        cis_acl_buf_free(sl->ch.cfg.em_tx_buf);
    }
    c3_cis_central_chan_reset(&sl->ch);
    memset(sl, 0, sizeof(*sl));
}

static void cis_handle_llcp_rx(const c3_cis_llcp_rx_msg_t *msg)
{
    if (msg->pdu[0] == C3_CIS_LLCP_OP_RSP) {
        c3_cis_llcp_rsp_t rsp;
        if (!c3_cis_llcp_decode_rsp(msg->pdu, msg->length, &rsp)) {
            return;
        }
        for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
            cis_rt_slot_t *sl = &g_cis_slots[i];
            if (!sl->in_use || sl->ch.phase != C3_CIS_LINK_WAIT_RSP ||
                sl->acl_link_id != msg->link_id) {
                continue;
            }
            c3_cis_llcp_acl_anchor_t acl;
            if (!c3_cis_llcp_central_read_acl_anchor(sl->acl_link_id, &acl)) {
                continue;
            }
            uint32_t cis_offset_us = rsp.cis_offset_min_us;
            uint32_t cis_sync_delay_us =
                (uint32_t)(sl->req.nse > 1u ? (sl->req.nse - 1u) * sl->req.sub_interval_us : 0u) +
                (uint32_t)((11u + sl->req.max_pdu_c_to_p + 4u) * 4u + 150u +
                           (11u + sl->req.max_pdu_p_to_c + 4u) * 4u);
            uint32_t first_hs = 0u, first_fine = 0u;
            if (!c3_cis_llcp_compute_cis_anchor(acl.anchor_hs, acl.anchor_fine_hus,
                                                acl.event_counter, acl.interval_hs,
                                                rsp.conn_event_count, cis_offset_us,
                                                &first_hs, &first_fine)) {
                continue;
            }
            uint32_t aa = cis_generate_aa(first_hs, sl->req.cis_id);
            uint32_t crc_init = 0x555555u;
            (void)cis_read_acl_crc_init(sl->acl_link_id, &crc_init);

            uint8_t sk[16] = {0}, iv[8] = {0};
            bool enc = false;
            (void)c3_cis_crypto_read_acl_cs(sl->acl_link_id, sk, iv, &enc);

            c3_cis_central_cfg_t cfg = sl->ch.cfg;
            cfg.access_address = aa;
            cfg.crc_init = crc_init;
            cfg.cis_offset_us = cis_offset_us;
            cfg.first_anchor_hs = first_hs;
            cfg.first_anchor_fine_hus = first_fine;
            cfg.encrypted = enc;
            if (enc) {
                memcpy(cfg.sk_msb, sk, 16u);
                memcpy(cfg.iv_acl_le, iv, 8u);
            }
            if (!c3_cis_central_chan_init(&sl->ch, &cfg)) {
                continue;
            }
            c3_cis_llcp_ind_t ind = {
                .access_address = aa,
                .cis_offset_us = cis_offset_us,
                .cig_sync_delay_us = cis_sync_delay_us,
                .cis_sync_delay_us = cis_sync_delay_us,
                .conn_event_count = rsp.conn_event_count,
            };
            uint8_t pdu[C3_CIS_LLCP_IND_LEN];
            if (c3_cis_llcp_encode_ind(&ind, pdu) &&
                c3_cis_llcp_central_tx(sl->acl_link_id, pdu, sizeof(pdu))) {
                /* Stage first event and insert subevent 0 on c3_rt_sched. */
                c3_native_iso_tx_sdu_t sdu;
                bool has_sdu = sl->iso_chan && c3_native_iso_cig_tx_pop(sl->iso_chan, &sdu);
                if (c3_cis_central_chan_begin_event(&sl->ch,
                                                    has_sdu ? sdu.data : NULL,
                                                    has_sdu ? (uint8_t)sdu.length : 0u,
                                                    has_sdu ? sdu.seq_num : 0u,
                                                    has_sdu)) {
                    (void)cis_insert_subevent_node((uint8_t)i);
                }
            }
            break;
        }
    } else if (msg->pdu[0] == C3_CIS_LLCP_OP_TERMINATE_IND &&
               msg->length == C3_CIS_LLCP_TERMINATE_IND_LEN) {
        uint8_t cig_id = msg->pdu[1];
        uint8_t cis_id = msg->pdu[2];
        uint8_t reason = msg->pdu[3];
        for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
            cis_rt_slot_t *sl = &g_cis_slots[i];
            if (sl->in_use && sl->acl_link_id == msg->link_id &&
                sl->req.cig_id == cig_id && sl->req.cis_id == cis_id) {
                esp_ble_iso_chan_t *iso_ch = sl->iso_chan;
                cis_release_slot(sl);
                if (iso_ch) {
                    c3_native_iso_cig_remote_disconnect(iso_ch, reason);
                }
            }
        }
    } else if ((msg->pdu[0] == C3_CIS_LLCP_OP_REJECT_EXT_IND && msg->length >= 3u) ||
               (msg->pdu[0] == C3_CIS_LLCP_OP_UNKNOWN_RSP && msg->length >= 2u)) {
        uint8_t reason = (msg->pdu[0] == C3_CIS_LLCP_OP_REJECT_EXT_IND)
                             ? msg->pdu[2]
                             : 0x1au /* Unsupported Remote Feature */;
        for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
            cis_rt_slot_t *sl = &g_cis_slots[i];
            if (sl->in_use && sl->acl_link_id == msg->link_id &&
                (sl->ch.phase == C3_CIS_LINK_WAIT_RSP ||
                 sl->ch.phase == C3_CIS_LINK_IND_SENT)) {
                esp_ble_iso_chan_t *iso_ch = sl->iso_chan;
                cis_release_slot(sl);
                if (iso_ch) {
                    c3_native_iso_cig_remote_disconnect(iso_ch, reason);
                }
            }
        }
    }
}

void c3_cis_central_driver_poll(void)
{
    c3_cis_llcp_rx_msg_t msg;
    while (c3_cis_llcp_central_pop_rx(&msg)) {
        cis_handle_llcp_rx(&msg);
    }

    for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
        cis_rt_slot_t *sl = &g_cis_slots[i];
        if (!sl->in_use) continue;

        /* Notify official API on first valid P->C packet (CIS Established). */
        if (sl->ch.phase == C3_CIS_LINK_ESTABLISHED && !sl->est_notified && sl->iso_chan) {
            sl->est_notified = true;
            (void)c3_native_iso_cig_established(sl->iso_chan);
        }

        /* Drain TX completions -> esp_ble_iso_chan_ops.sent + get_tx_sync. */
        c3_cis_tx_comp_t comp;
        while (c3_cis_central_chan_pop_tx_comp(&sl->ch, &comp)) {
            if (sl->iso_chan && sl->est_notified) {
                (void)c3_native_iso_cig_tx_complete(sl->iso_chan, comp.seq_num,
                                                    comp.anchor_ts_us, comp.offset_us);
            }
        }

        /* Drain P->C RX packets -> decrypt in task context -> ops->recv. */
        c3_cis_rx_raw_t raw;
        while (c3_cis_central_chan_pop_rx(&sl->ch, &raw)) {
            uint8_t plain[C3_CIS_CENTRAL_MAX_WIRE];
            size_t plain_len = 0u;
            bool ok = true;
            if (sl->ch.cfg.encrypted && raw.wire_len > 0u) {
                ok = c3_cis_crypto_decrypt(&sl->ch.crypto, raw.payload_count, false,
                                           raw.header_byte0, raw.wire, raw.wire_len,
                                           plain, sizeof(plain), &plain_len);
                if (!ok) {
                    ++sl->ch.crypto_err_cnt;
                }
            } else {
                if (raw.wire_len > 0u) {
                    memcpy(plain, raw.wire, raw.wire_len);
                }
                plain_len = raw.wire_len;
            }
            if (sl->iso_chan && sl->est_notified) {
                (void)c3_native_iso_cig_deliver_rx(sl->iso_chan, raw.seq_num,
                                                   raw.anchor_ts_us, ok, true,
                                                   ok ? plain : NULL,
                                                   ok ? (uint16_t)plain_len : 0u);
            }
        }

        /* If an active CIS event finished, advance to next ISO_Interval and stage next SDU. */
        if ((sl->ch.phase == C3_CIS_LINK_IND_SENT || sl->ch.phase == C3_CIS_LINK_ESTABLISHED) &&
            !sl->sub_in_flight &&
            (sl->ch.event_closed || sl->ch.subevent_idx >= sl->ch.cfg.nse)) {
            if (!c3_cis_central_chan_end_event(&sl->ch)) {
                esp_ble_iso_chan_t *iso_ch = sl->iso_chan;
                cis_release_slot(sl);
                if (iso_ch) {
                    c3_native_iso_cig_remote_disconnect(iso_ch, 0x08u /* Connection Timeout */);
                }
                continue;
            }
            c3_native_iso_tx_sdu_t sdu;
            bool has_sdu = sl->iso_chan && c3_native_iso_cig_tx_pop(sl->iso_chan, &sdu);
            if (c3_cis_central_chan_begin_event(&sl->ch,
                                                has_sdu ? sdu.data : NULL,
                                                has_sdu ? (uint8_t)sdu.length : 0u,
                                                has_sdu ? sdu.seq_num : 0u,
                                                has_sdu)) {
                (void)cis_insert_subevent_node((uint8_t)i);
            }
        }
    }
}

static void cis_worker_task(void *arg)
{
    (void)arg;
    while (!g_cis_stopping) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
        if (!g_cis_stopping) {
            c3_cis_central_driver_poll();
        }
    }
    g_cis_task = NULL;
    vTaskDelete(NULL);
}

static void cis_on_sdu_queued(esp_ble_iso_chan_t *chan)
{
    (void)chan;
    if (g_cis_task) {
        xTaskNotifyGive(g_cis_task);
    }
}

static esp_err_t cis_on_connect(esp_ble_iso_chan_t *const *chans,
                                const uint16_t *acl_handles,
                                size_t count)
{
    if (!chans || !acl_handles || count == 0u || count > C3_CIS_CENTRAL_MAX_CIS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!c3_rt_sched_state()->active) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!c3_cis_llcp_central_install(cis_notify_task_isr)) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t leased_ids[C3_CIS_CENTRAL_MAX_CIS] = {0};
    uint8_t states[20];
    uint32_t table_raw = 0u;
    unsigned act_count = c3_sync_probe_manager_snapshot(states, &table_raw);
    if (act_count > 10u) act_count = 10u;
    unsigned found = 0u;
    for (unsigned id = act_count; id-- > 2u && found < count; ) {
        if (states[id] == 0u) {
            leased_ids[found++] = (uint8_t)id;
        }
    }
    if (found < count) {
        return ESP_ERR_NO_MEM;
    }
#if C3_CIS_RE_STANDALONE_STREAM
    if (!c3_activity_guard_acquire_standalone_slots(leased_ids, (unsigned)count)) {
        return ESP_ERR_INVALID_STATE;
    }
#endif

    c3_rt_bis_tx_hooks_t hooks = {
        .is_node = cis_is_node,
        .verify_frame = cis_verify_frame,
        .prepared_program = cis_prepared_program,
    };
    c3_rt_sched_set_bis_tx_hooks(&hooks);
    g_cis_token = CIS_TOKEN_BASE;
    g_cis_radio_busy = false;
    g_cis_stopping = false;

    for (size_t i = 0u; i < count; ++i) {
        esp_ble_iso_chan_t *iso_ch = chans[i];
        esp_ble_iso_info_t info;
        if (c3_native_iso_cig_get_info(iso_ch, &info) != ESP_OK) {
            goto fail_cleanup;
        }
        uint8_t link_id = (uint8_t)(acl_handles[i] & 0x0fu);
        c3_cis_llcp_acl_anchor_t acl;
        if (!c3_cis_llcp_central_read_acl_anchor(link_id, &acl)) {
            goto fail_cleanup;
        }
        /* LL_CIS_REQ is an unfragmented 36B LLCP PDU (ROM r_lld_con_tx_prog_new_packet
         * does not fragment LLID=3); require DLE >= 36B before sending. */
        if (acl.eff_max_tx_octets < C3_CIS_LLCP_REQ_LEN) {
            goto fail_cleanup;
        }
        uint16_t em_buf = cis_acl_buf_alloc(255u);
        if (!em_buf) {
            goto fail_cleanup;
        }

        cis_rt_slot_t *sl = &g_cis_slots[i];
        memset(sl, 0, sizeof(*sl));
        sl->in_use = true;
        sl->acl_handle = acl_handles[i];
        sl->acl_link_id = link_id;
        sl->iso_chan = iso_ch;

        volatile uint16_t *cs = (volatile uint16_t *)cis_em_map(cis_cs_em_offset(leased_ids[i]));
        if (cs) {
            for (unsigned w = 0u; w < C3_CIS_CENTRAL_CS_WORDS; ++w) {
                sl->cs_saved[w] = cs[w];
            }
            sl->cs_saved_valid = true;
        }

        uint8_t nse = info.max_subevent ? info.max_subevent : 2u;
        if (nse > C3_CIS_CENTRAL_MAX_NSE) nse = C3_CIS_CENTRAL_MAX_NSE;
        uint32_t sub_us = (nse > 1u) ? C3_CIS_CENTRAL_DEFAULT_SUB_US : 0u;

        sl->ch.cfg = (c3_cis_central_cfg_t){
            .cig_id = info.unicast.cig_id,
            .cis_id = info.unicast.cis_id,
            .acl_link_id = link_id,
            .act_id = leased_ids[i],
            .phy = 1u,
            .tx_pwr_idx = 8u,
            .nse = nse,
            .bn_c_to_p = info.can_send ? (uint8_t)(info.unicast.central.bn ? info.unicast.central.bn : 1u) : 0u,
            .bn_p_to_c = info.can_recv ? (uint8_t)(info.unicast.peripheral.bn ? info.unicast.peripheral.bn : 1u) : 0u,
            .ft_c_to_p = (uint8_t)(info.unicast.central.flush_timeout ? info.unicast.central.flush_timeout : 2u),
            .ft_p_to_c = (uint8_t)(info.unicast.peripheral.flush_timeout ? info.unicast.peripheral.flush_timeout : 2u),
            .max_pdu_c_to_p = (uint8_t)info.unicast.central.max_pdu,
            .max_pdu_p_to_c = (uint8_t)info.unicast.peripheral.max_pdu,
            .iso_interval = info.iso_interval ? info.iso_interval : 8u,
            .sub_interval_us = sub_us,
            .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
            .em_tx_buf = em_buf,
            .supervision_events = 100u,
        };
        sl->ch.phase = C3_CIS_LINK_WAIT_RSP;

        uint32_t itvl_us = (acl.interval_hs * 625u) / 2u;
        uint32_t off_min = 1000u + (uint32_t)i * 3500u;
        uint32_t off_max = (itvl_us > 1000u) ? (itvl_us - 500u) : off_min;
        if (off_max < off_min) off_max = off_min;

        sl->req = (c3_cis_llcp_req_t){
            .cig_id = sl->ch.cfg.cig_id,
            .cis_id = sl->ch.cfg.cis_id,
            .phy_c_to_p = C3_CIS_LLCP_PHY_2M_BIT,
            .phy_p_to_c = C3_CIS_LLCP_PHY_2M_BIT,
            .max_sdu_c_to_p = (uint16_t)info.unicast.central.max_sdu,
            .max_sdu_p_to_c = (uint16_t)info.unicast.peripheral.max_sdu,
            .framed = 0u,
            .framing_mode = 0u,
            .sdu_interval_c_to_p = info.unicast.central.sdu_interval ? info.unicast.central.sdu_interval : 10000u,
            .sdu_interval_p_to_c = info.unicast.peripheral.sdu_interval ? info.unicast.peripheral.sdu_interval : 10000u,
            .max_pdu_c_to_p = sl->ch.cfg.max_pdu_c_to_p,
            .max_pdu_p_to_c = sl->ch.cfg.max_pdu_p_to_c,
            .nse = nse,
            .sub_interval_us = sub_us,
            .bn_c_to_p = sl->ch.cfg.bn_c_to_p,
            .bn_p_to_c = sl->ch.cfg.bn_p_to_c,
            .ft_c_to_p = sl->ch.cfg.ft_c_to_p,
            .ft_p_to_c = sl->ch.cfg.ft_p_to_c,
            .iso_interval = sl->ch.cfg.iso_interval,
            .cis_offset_min_us = off_min,
            .cis_offset_max_us = off_max,
            .conn_event_count = (uint16_t)(acl.event_counter + 6u),
        };
        uint8_t req_pdu[C3_CIS_LLCP_REQ_LEN];
        if (!c3_cis_llcp_encode_req(&sl->req, req_pdu) ||
            !c3_cis_llcp_central_tx(link_id, req_pdu, sizeof(req_pdu))) {
            goto fail_cleanup;
        }
    }

    if (!g_cis_task) {
        if (xTaskCreate(cis_worker_task, "c3_cis_ctrl", 4096u, NULL,
                        configMAX_PRIORITIES - 3, &g_cis_task) != pdPASS) {
            g_cis_task = NULL;
            goto fail_cleanup;
        }
    }
    return ESP_OK;

fail_cleanup:
    for (unsigned j = 0u; j < C3_CIS_CENTRAL_MAX_CIS; ++j) {
        cis_release_slot(&g_cis_slots[j]);
    }
    c3_rt_sched_set_bis_tx_hooks(NULL);
#if C3_CIS_RE_STANDALONE_STREAM
    (void)c3_activity_guard_release_standalone();
#endif
    return ESP_FAIL;
}

static void cis_on_disconnect(esp_ble_iso_chan_t *chan)
{
    if (!chan) return;
    bool any_left = false;
    for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
        cis_rt_slot_t *sl = &g_cis_slots[i];
        if (!sl->in_use) continue;
        if (sl->iso_chan == chan) {
            uint8_t term_pdu[C3_CIS_LLCP_TERMINATE_IND_LEN];
            if (c3_cis_llcp_encode_terminate_ind(sl->req.cig_id, sl->req.cis_id,
                                                 0x13u /* Remote User Terminated */, term_pdu)) {
                (void)c3_cis_llcp_central_tx(sl->acl_link_id, term_pdu, sizeof(term_pdu));
            }
            cis_release_slot(sl);
        } else {
            any_left = true;
        }
    }
    if (!any_left) {
        g_cis_stopping = true;
        if (g_cis_task) {
            xTaskNotifyGive(g_cis_task);
            for (unsigned w = 0u; w < 40u && g_cis_task; ++w) {
                vTaskDelay(1);
            }
        }
        c3_rt_sched_set_bis_tx_hooks(NULL);
#if C3_CIS_RE_STANDALONE_STREAM
        (void)c3_activity_guard_release_standalone();
#endif
    }
}

bool c3_cis_central_driver_register_cig_ops(void)
{
    c3_native_iso_cig_rf_ops_t ops = {
        .on_cis_connect = cis_on_connect,
        .on_cis_disconnect = cis_on_disconnect,
        .on_sdu_queued = cis_on_sdu_queued,
    };
    c3_native_iso_cig_set_rf_ops(&ops);
    g_cis_ops_registered = true;
    return true;
}

void c3_cis_central_driver_unregister_cig_ops(void)
{
    for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
        if (g_cis_slots[i].in_use) {
            cis_on_disconnect(g_cis_slots[i].iso_chan);
        }
    }
    c3_native_iso_cig_set_rf_ops(NULL);
    (void)c3_cis_llcp_central_uninstall();
    g_cis_ops_registered = false;
}

bool c3_cis_central_driver_is_active(void)
{
    for (unsigned i = 0u; i < C3_CIS_CENTRAL_MAX_CIS; ++i) {
        if (g_cis_slots[i].in_use) return true;
    }
    return false;
}

bool c3_cis_central_driver_get_snapshot(uint8_t cis_idx,
                                        c3_cis_central_chan_t *out)
{
    if (!out || cis_idx >= C3_CIS_CENTRAL_MAX_CIS || !g_cis_slots[cis_idx].in_use) {
        return false;
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    *out = g_cis_slots[cis_idx].ch;
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return true;
}

#else

bool c3_cis_central_driver_register_cig_ops(void) { return false; }
void c3_cis_central_driver_unregister_cig_ops(void) {}
void c3_cis_central_driver_poll(void) {}
bool c3_cis_central_driver_is_active(void) { return false; }
bool c3_cis_central_driver_get_snapshot(uint8_t cis_idx,
                                        c3_cis_central_chan_t *out)
{
    (void)cis_idx;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}

#endif
