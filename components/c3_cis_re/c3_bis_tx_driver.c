#include "c3_bis_tx_driver.h"
#include "c3_native_iso_broadcaster.h"
#include <limits.h>
#include <string.h>

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "sdkconfig.h"
#include "c3_activity_guard.h"
#include "c3_bt_probe.h"
#include "c3_per_adv_biginfo.h"
#include "c3_rt_sched.h"
#include "c3_rx_deadline.h"
#include "c3_sync_probe.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#define TX_IRAM IRAM_ATTR
#define TX_DRAM DRAM_ATTR
extern uintptr_t *r_ip_funcs_p;
extern uintptr_t *r_plf_funcs_p;
extern uint8_t sch_arb_env[], sch_prog_env[];
#else
#define TX_IRAM
#define TX_DRAM
#endif

#define TX_HS_MASK   0x0fffffffu
#define TX_PCNT_MASK ((UINT64_C(1) << 39) - 1u)
#define TX_TOKEN_BASE 0x541100u

void TX_IRAM c3_bis_tx_subevent_anchor(uint32_t anchor_hs,
                                        uint32_t anchor_fine_hus,
                                        uint8_t bis_idx,
                                        uint8_t copy_idx,
                                        uint32_t sub_interval_us,
                                        uint32_t bis_spacing_us,
                                        uint32_t *out_hs,
                                        uint32_t *out_fine_hus)
{
    uint64_t off_hus = ((uint64_t)bis_idx * (uint64_t)bis_spacing_us +
                        (uint64_t)copy_idx * (uint64_t)sub_interval_us) * 2u;
    uint64_t total_fine = (uint64_t)anchor_fine_hus + off_hus;
    uint32_t add_hs = (uint32_t)(total_fine / 625u);
    uint32_t fine = (uint32_t)(total_fine % 625u);
    if (out_hs) {
        *out_hs = (anchor_hs + add_hs) & TX_HS_MASK;
    }
    if (out_fine_hus) {
        *out_fine_hus = fine;
    }
}

uint8_t TX_IRAM c3_bis_tx_pdu_header(uint8_t llid, uint8_t cssn, uint8_t cstf)
{
    return (uint8_t)((llid & 0x03u) |
                     ((cssn & 0x07u) << 2) |
                     ((cstf & 0x01u) << 5));
}

uint32_t TX_IRAM c3_bis_tx_airtime_hus(uint8_t payload_len, uint8_t phy)
{
    /* 2M PHY (phy==1): preamble 2B + AA 4B + hdr 2B + payload + CRC 3B = (11+len) * 4 us * 2 hus/us.
     * 1M PHY (phy==0): preamble 1B + AA 4B + hdr 2B + payload + CRC 3B = (10+len) * 8 us * 2 hus/us. */
    if (phy == 1u) {
        return (11u + (uint32_t)payload_len) * 8u;
    }
    return (10u + (uint32_t)payload_len) * 16u;
}

uint32_t TX_IRAM c3_bis_tx_abort_budget_us(uint8_t payload_len, uint8_t phy)
{
    /* FORMAT=2 auto-terminates after TX + short RX window without RFTEST_ABORT.
     * Keep a safety-net watchdog well above T_IFS + RXWIN while fitting inside
     * the 1600 us sub_interval_us. */
    uint32_t air_us = c3_bis_tx_airtime_hus(payload_len, phy) / 2u;
    return air_us + C3_BIS_TX_ABORT_MARGIN_US;
}

uint16_t TX_IRAM c3_bis_tx_txdesc_em_offset(uint8_t act_id)
{
    return (uint16_t)(C3_BIS_TX_TXDESC_EM_BASE +
                      (uint16_t)act_id * C3_BIS_TX_TXDESC_PER_ACT * C3_BIS_TX_TXDESC_STRIDE);
}

uint16_t TX_IRAM c3_bis_tx_cs_em_offset(uint8_t act_id)
{
    return (uint16_t)(C3_BIS_TX_CS_EM_BASE + (uint16_t)act_id * C3_BIS_TX_CS_STRIDE);
}

void TX_IRAM c3_bis_tx_build_cs(uint16_t cs[C3_BIS_TX_CS_WORDS],
                                uint8_t tx_phy,
                                uint8_t ant_tx,
                                uint8_t ant_rx,
                                uint32_t access_address,
                                uint32_t crc_init,
                                uint8_t channel_idx,
                                uint8_t tx_pwr_idx,
                                uint16_t txdesc_em_off)
{
    memset(cs, 0, C3_BIS_TX_CS_WORDS * sizeof(uint16_t));
    /* C3 v0.4 silicon proved FORMAT=28 always emits HW DTM patterns; FORMAT=2
     * transmits arbitrary EM[TXDATAPTR] payloads and auto-ends cleanly. */
    cs[0] = (uint16_t)(C3_BIS_TX_FORMAT_CONN_MST |
                       ((ant_tx & 1u) << 7) |
                       ((ant_rx & 1u) << 6));
    cs[2] = (uint16_t)((tx_phy & 3u) | ((tx_phy & 3u) << 2)); /* 0x0005 for 2M TX+RX */
    cs[6] = (uint16_t)(access_address & 0xffffu);
    cs[7] = (uint16_t)((access_address >> 16) & 0xffffu);
    cs[8] = (uint16_t)(crc_init & 0xffffu);
    cs[9] = (uint16_t)((crc_init >> 16) & 0x00ffu);
    cs[11] = (uint16_t)(channel_idx & 0x3fu);
    cs[12] = (uint16_t)(tx_pwr_idx & 0x00ffu);
    cs[13] = C3_BIS_TX_RXWINSZDEF_SHORT;
    cs[14] = txdesc_em_off;
}

void TX_IRAM c3_bis_tx_build_txdesc(uint16_t txdesc[C3_BIS_TX_TXDESC_WORDS],
                                    uint8_t header_byte0,
                                    uint8_t payload_len,
                                    uint16_t data_em_off)
{
    memset(txdesc, 0, C3_BIS_TX_TXDESC_WORDS * sizeof(uint16_t));
    txdesc[0] = 0u; /* TXDONE (bit 15) cleared to arm TX */
    txdesc[1] = (uint16_t)header_byte0 | ((uint16_t)payload_len << 8);
    txdesc[2] = data_em_off;
}

void TX_IRAM c3_bis_tx_build_prog_desc(uint32_t prog[8],
                                       uint32_t frame_cbk,
                                       uint32_t coarse_hs,
                                       uint32_t fine_hus,
                                       uint32_t dur_hus,
                                       uint32_t token,
                                       uint8_t act_id)
{
    memset(prog, 0, 8u * sizeof(uint32_t));
    prog[0] = frame_cbk;
    prog[1] = coarse_hs & TX_HS_MASK;
    prog[2] = fine_hus;
    prog[3] = dur_hus;
    prog[4] = token;
    uint8_t *bytes = (uint8_t *)prog;
    bytes[20] = 5u;
    bytes[23] = 15u;
    bytes[24] = act_id;
    bytes[26] = 1u;
}

static unsigned count_used_channels(const uint8_t chmap[5])
{
    unsigned n = 0u;
    for (unsigned ch = 0u; ch < 37u; ++ch) {
        if (chmap[ch / 8u] & (1u << (ch % 8u))) {
            ++n;
        }
    }
    return n;
}

bool c3_bis_tx_engine_init(c3_bis_tx_engine_t *eng, const c3_bis_tx_config_t *cfg,
                           uint32_t first_anchor_hs, uint64_t first_payload_count)
{
    if (!eng || !cfg ||
        cfg->num_bis == 0u || cfg->num_bis > C3_BIS_TX_MAX_BIS ||
        cfg->nse == 0u || cfg->nse > C3_BIS_TX_MAX_SUBEVENTS ||
        cfg->irc == 0u || cfg->irc > cfg->nse ||
        cfg->phy > 1u ||
        cfg->max_pdu == 0u || cfg->max_pdu > C3_BIS_TX_MAX_PDU ||
        cfg->iso_interval == 0u || cfg->iso_interval >= 4096u ||
        (cfg->chmap[4] & 0xe0u) != 0u ||
        count_used_channels(cfg->chmap) < 2u ||
        cfg->act_id >= 10u) {
        return false;
    }

    memset(eng, 0, sizeof(*eng));
    for (unsigned b = 0u; b < C3_BIS_TX_MAX_BIS; ++b) {
        for (unsigned c = 0u; c < C3_BIS_TX_MAX_SUBEVENTS; ++c) {
            eng->min_lead_hus[b][c] = INT32_MAX;
        }
    }
    eng->cfg = *cfg;
    for (unsigned b = 0u; b < cfg->num_bis; ++b) {
        if (!c3_biginfo_radio_parameters(cfg->seed_aa, cfg->base_crc_init,
                                         (uint8_t)(b + 1u),
                                         &eng->bis_aa[b], &eng->bis_crc[b])) {
            return false;
        }
    }
    eng->next_anchor_hs = first_anchor_hs & TX_HS_MASK;
    eng->payload_count = first_payload_count & TX_PCNT_MASK;
    eng->evt_counter = (uint16_t)(first_payload_count & 0xffffu);
    eng->active = true;
    return true;
}

bool c3_bis_tx_engine_stage_bis(c3_bis_tx_engine_t *eng,
                                uint8_t bank_idx,
                                uint8_t bis_idx,
                                uint16_t evt_counter,
                                uint64_t payload_count,
                                uint32_t anchor_hs,
                                uint32_t anchor_fine_hus,
                                const uint8_t *sdu,
                                uint8_t sdu_len,
                                uint16_t seq_num,
                                bool has_sdu)
{
    if (!eng || !eng->active || bank_idx >= C3_BIS_TX_PING_PONG ||
        bis_idx >= eng->cfg.num_bis || anchor_fine_hus >= 625u) {
        return false;
    }
    if (has_sdu && sdu_len > eng->cfg.max_pdu) {
        return false;
    }

    c3_bis_tx_bank_t *bank = &eng->banks[bis_idx][bank_idx];
    memset(bank, 0, sizeof(*bank));

    c3_bis_channel_t ch_state = {0};
    uint8_t first_ch = 0u;
    if (!c3_bis_channel_event(&ch_state, eng->cfg.chmap,
                              eng->bis_aa[bis_idx], evt_counter, &first_ch)) {
        return false;
    }
    bank->channels[0] = first_ch;
    for (unsigned c = 1u; c < eng->cfg.nse; ++c) {
        if (!c3_bis_channel_next(&ch_state, &bank->channels[c])) {
            return false;
        }
    }

    if (has_sdu && sdu_len > 0u && sdu) {
        memcpy(bank->payload, sdu, sdu_len);
        bank->payload_len = sdu_len;
        bank->is_empty_pdu = false;
    } else {
        /* Empty unframed BIS Data PDU (LLID=00, CSSN=0, CSTF=0, Len=0). */
        bank->payload_len = 0u;
        bank->is_empty_pdu = true;
        ++eng->empty_pdus;
    }
    bank->header_byte0 = c3_bis_tx_pdu_header(C3_BIS_TX_LLID_DATA_CONT, 0u, 0u);
    bank->seq_num = seq_num;
    bank->payload_count = payload_count & TX_PCNT_MASK;
    bank->anchor_hs = anchor_hs & TX_HS_MASK;
    bank->anchor_fine_hus = anchor_fine_hus;
    bank->event_start_hus = (bank->anchor_hs * 625u + anchor_fine_hus);

    uint16_t txdesc_off = c3_bis_tx_txdesc_em_offset(eng->cfg.act_id);
    c3_bis_tx_build_cs(bank->cs_image, eng->cfg.phy, eng->cfg.ant_tx, eng->cfg.ant_rx,
                       eng->bis_aa[bis_idx], eng->bis_crc[bis_idx],
                       bank->channels[0], eng->cfg.tx_pwr_idx, txdesc_off);
    c3_bis_tx_build_txdesc(bank->txdesc_image, bank->header_byte0, bank->payload_len,
                           eng->cfg.em_bufs[bis_idx][bank_idx]);
    bank->staged = true;
    ++eng->events_staged;
    return true;
}

void c3_bis_tx_engine_advance_event(c3_bis_tx_engine_t *eng)
{
    if (!eng || !eng->active) return;
    eng->next_anchor_hs = (eng->next_anchor_hs + (uint32_t)eng->cfg.iso_interval * 4u) & TX_HS_MASK;
    eng->payload_count = (eng->payload_count + 1u) & TX_PCNT_MASK;
    eng->evt_counter = (uint16_t)(eng->evt_counter + 1u);
}

bool TX_IRAM c3_bis_tx_engine_next_subevent(c3_bis_tx_engine_t *eng,
                                            uint8_t *out_bank,
                                            uint8_t *out_bis,
                                            uint8_t *out_copy,
                                            uint32_t *out_hs,
                                            uint32_t *out_fine_hus,
                                            bool *out_bank_flipped)
{
    if (out_bank_flipped) {
        *out_bank_flipped = false;
    }
    if (!eng || !eng->active || eng->cfg.num_bis == 0u || eng->cfg.nse == 0u) {
        return false;
    }

    uint8_t bank = (uint8_t)(eng->active_bank & 1u);
    uint8_t bis = eng->cur_bis;
    uint8_t copy = eng->cur_copy;

    if (copy + 1u < eng->cfg.nse) {
        copy = (uint8_t)(copy + 1u);
    } else if (bis + 1u < eng->cfg.num_bis) {
        bis = (uint8_t)(bis + 1u);
        copy = 0u;
    } else {
        /* Finished all subevents of active_bank; release it for task re-staging. */
        for (unsigned b = 0u; b < eng->cfg.num_bis; ++b) {
            eng->banks[b][bank].staged = false;
        }
        uint8_t next_bank = (uint8_t)(bank ^ 1u);
        eng->active_bank = next_bank;
        eng->stage_bank = bank;
        eng->cur_bis = 0u;
        eng->cur_copy = 0u;
        if (out_bank_flipped) {
            *out_bank_flipped = true;
        }
        if (!eng->banks[0][next_bank].staged) {
            return false;
        }
        bank = next_bank;
        bis = 0u;
        copy = 0u;
    }

    eng->cur_bis = bis;
    eng->cur_copy = copy;
    if (!eng->banks[bis][bank].staged) {
        return false;
    }

    uint32_t ev_hs = eng->banks[0][bank].anchor_hs;
    uint32_t ev_fine = eng->banks[0][bank].anchor_fine_hus;
    uint32_t sub_hs = 0u, sub_fine = 0u;
    c3_bis_tx_subevent_anchor(ev_hs, ev_fine, bis, copy,
                              eng->cfg.sub_interval_us, eng->cfg.bis_spacing_us,
                              &sub_hs, &sub_fine);
    if (out_bank) *out_bank = bank;
    if (out_bis) *out_bis = bis;
    if (out_copy) *out_copy = copy;
    if (out_hs) *out_hs = sub_hs;
    if (out_fine_hus) *out_fine_hus = sub_fine;
    return true;
}

static void TX_IRAM push_completion(c3_bis_tx_engine_t *eng,
                                    uint8_t bis_idx,
                                    const c3_bis_tx_bank_t *bank,
                                    bool pkt_ok)
{
    uint32_t head = eng->comp_head;
    if (head - eng->comp_tail >= C3_BIS_TX_COMP_RING_CAP) {
        return;
    }
    uint32_t anchor_us = (uint32_t)(((uint64_t)bank->anchor_hs * 625u + bank->anchor_fine_hus) / 2u);
    uint32_t off_us = (uint32_t)bis_idx * eng->cfg.bis_spacing_us;
    eng->comp_ring[head % C3_BIS_TX_COMP_RING_CAP] = (c3_bis_tx_completion_t){
        .bis_idx = bis_idx,
        .seq_num = bank->seq_num,
        .anchor_ts_us = anchor_us,
        .offset_us = off_us,
        .empty_pdu = bank->is_empty_pdu,
        .pkt_ok = pkt_ok,
    };
    eng->comp_head = head + 1u;
}

bool TX_IRAM c3_bis_tx_engine_on_end(c3_bis_tx_engine_t *eng,
                                     uint8_t bank_idx,
                                     uint8_t bis_idx,
                                     uint8_t copy_idx,
                                     uint32_t frame_status,
                                     bool abort_fired,
                                     bool emit_completion)
{
    (void)copy_idx;
    if (!eng || bank_idx >= C3_BIS_TX_PING_PONG || bis_idx >= eng->cfg.num_bis) {
        return false;
    }
    c3_bis_tx_bank_t *bank = &eng->banks[bis_idx][bank_idx];
    /* FORMAT=2 auto-terminates without RFTEST_ABORT; clean end has status != 4
     * and watchdog abort not tripped. */
    bool ok = (frame_status != 4u && !abort_fired);
    if (ok) {
        ++eng->pkt_ok;
        ++bank->copies_pkt_ok;
    } else {
        ++eng->pkt_missing;
    }
    ++bank->copies_done;
    ++eng->subevents_ended;
    if (emit_completion) {
        push_completion(eng, bis_idx, bank, bank->copies_pkt_ok > 0u);
    }
    return ok;
}

void TX_IRAM c3_bis_tx_engine_on_skip(c3_bis_tx_engine_t *eng,
                                      uint8_t bank_idx,
                                      uint8_t bis_idx,
                                      uint8_t copy_idx)
{
    (void)copy_idx;
    if (!eng || bank_idx >= C3_BIS_TX_PING_PONG || bis_idx >= eng->cfg.num_bis) {
        return;
    }
    ++eng->subevents_skipped;
    ++eng->banks[bis_idx][bank_idx].copies_done;
}

bool c3_bis_tx_engine_pop_completion(c3_bis_tx_engine_t *eng,
                                     c3_bis_tx_completion_t *out)
{
    if (!eng || !out || eng->comp_head == eng->comp_tail) {
        return false;
    }
    *out = eng->comp_ring[eng->comp_tail % C3_BIS_TX_COMP_RING_CAP];
    eng->comp_tail += 1u;
    return true;
}

void c3_bis_tx_engine_build_biginfo(const c3_bis_tx_engine_t *eng,
                                    c3_biginfo_t *out)
{
    if (!eng || !out) return;
    memset(out, 0, sizeof(*out));
    out->iso_interval = eng->cfg.iso_interval;
    out->num_bis = eng->cfg.num_bis;
    out->nse = eng->cfg.nse;
    out->bn = 1u;
    out->sub_interval_us = eng->cfg.sub_interval_us;
    out->pto = 0u;
    out->bis_spacing_us = eng->cfg.bis_spacing_us;
    out->irc = eng->cfg.irc;
    out->max_pdu = eng->cfg.max_pdu;
    out->seed_access_address = eng->cfg.seed_aa;
    out->sdu_interval_us = eng->cfg.sdu_interval_us;
    out->max_sdu = eng->cfg.max_pdu;
    out->base_crc_init = eng->cfg.base_crc_init;
    memcpy(out->channel_map, eng->cfg.chmap, 5u);
    out->channel_map[4] &= 0x1fu;
    out->phy = eng->cfg.phy;
    out->payload_count = eng->payload_count;
    out->framed = 0u;
}

#if defined(ESP_PLATFORM) && defined(__riscv) && C3_CIS_RE_BIS_BROADCASTER_RF

static TX_DRAM c3_bis_tx_engine_t g_tx_eng;
static TX_DRAM _Alignas(4) uint32_t g_tx_node[33];
static TX_DRAM _Alignas(4) uint32_t g_tx_nodes[C3_BIS_TX_PING_PONG][C3_BIS_TX_MAX_BIS][C3_BIS_TX_MAX_SUBEVENTS][9];
static TX_DRAM uint8_t g_tx_bank_pending[C3_BIS_TX_PING_PONG];
static TX_DRAM uint32_t g_tx_prog_desc[8];
static TX_DRAM esp_ble_iso_chan_t *g_tx_chans[C3_BIS_TX_MAX_BIS];
static TX_DRAM uint16_t g_tx_seq[C3_BIS_TX_MAX_BIS];
static TX_DRAM uint32_t g_tx_token;
static TX_DRAM volatile bool g_tx_in_flight;
static TX_DRAM uintptr_t g_tx_deferred_elt;
static TX_DRAM uint8_t g_tx_slot_bank;
static TX_DRAM uint8_t g_tx_slot_bis;
static TX_DRAM uint8_t g_tx_slot_copy;
static TX_DRAM volatile bool g_tx_slot_abort_fired;
static TX_DRAM uint8_t g_tx_slot_act_id;
static TX_DRAM gptimer_handle_t g_tx_timer;
static TX_DRAM TaskHandle_t g_tx_task;
static TX_DRAM volatile bool g_tx_stopping;
static TX_DRAM volatile bool g_tx_chain_armed;
static TX_DRAM volatile uint32_t g_tx_bank_flips;
static TX_DRAM bool g_tx_soak_mode;
static TX_DRAM uint8_t g_tx_soak_len;
static TX_DRAM uint8_t g_tx_soak_payload[C3_BIS_TX_MAX_PDU];
static TX_DRAM volatile bool g_tx_bench_active;

static void tx_evt_start_cbk(uintptr_t elt);
static void tx_evt_canceled_cbk(uintptr_t elt);

static bool TX_IRAM tx_node_decode(uintptr_t node, uint8_t *out_bank, uint8_t *out_bis, uint8_t *out_copy)
{
    for (uint8_t b = 0u; b < C3_BIS_TX_PING_PONG; ++b) {
        for (uint8_t bis = 0u; bis < C3_BIS_TX_MAX_BIS; ++bis) {
            for (uint8_t c = 0u; c < C3_BIS_TX_MAX_SUBEVENTS; ++c) {
                if (node == (uintptr_t)g_tx_nodes[b][bis][c]) {
                    if (out_bank) *out_bank = b;
                    if (out_bis) *out_bis = bis;
                    if (out_copy) *out_copy = c;
                    return true;
                }
            }
        }
    }
    return false;
}

static void TX_IRAM tx_release_subevent_isr(uint8_t bank_idx, bool notify)
{
    bool wake = notify;
    if (bank_idx < C3_BIS_TX_PING_PONG && g_tx_bank_pending[bank_idx] > 0u) {
        --g_tx_bank_pending[bank_idx];
        if (g_tx_bank_pending[bank_idx] == 0u) {
            for (unsigned b = 0u; b < g_tx_eng.cfg.num_bis; ++b) {
                g_tx_eng.banks[b][bank_idx].staged = false;
            }
            g_tx_eng.active_bank = (uint8_t)(bank_idx ^ 1u);
            g_tx_eng.stage_bank = bank_idx;
            ++g_tx_bank_flips;
            wake = true;
        }
    }
    if (wake && g_tx_task) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(g_tx_task, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
    }
}

static void tx_remove_all_nodes(void)
{
    for (uint8_t b = 0u; b < C3_BIS_TX_PING_PONG; ++b) {
        for (uint8_t bis = 0u; bis < C3_BIS_TX_MAX_BIS; ++bis) {
            for (uint8_t c = 0u; c < C3_BIS_TX_MAX_SUBEVENTS; ++c) {
                (void)c3_rt_sched_remove((uintptr_t)g_tx_nodes[b][bis][c], 0u);
            }
        }
        g_tx_bank_pending[b] = 0u;
    }
    g_tx_deferred_elt = 0u;
}

static bool tx_insert_subevent_node(uint8_t bank_idx, uint8_t bis_idx, uint8_t copy_idx,
                                    uint32_t sub_hs, uint32_t sub_fine_hus)
{
    const c3_bis_tx_bank_t *bank = &g_tx_eng.banks[bis_idx][bank_idx];
    uint32_t *node = g_tx_nodes[bank_idx][bis_idx][copy_idx];
    uint32_t dur_hus = c3_bis_tx_airtime_hus(bank->payload_len, g_tx_eng.cfg.phy) + 400u;
    if (dur_hus < 1250u) {
        dur_hus = 1250u;
    }
    memset(node, 0, sizeof(g_tx_nodes[0][0][0]));
    node[1] = sub_hs & TX_HS_MASK;
    node[2] = sub_fine_hus;
    node[4] = dur_hus;
    *(uint16_t *)(&node[5]) = 0x0000u;
    ((uint8_t *)node)[22] = C3_BIS_TX_DEFAULT_PRIO;
    node[6] = (uint32_t)(uintptr_t)tx_evt_start_cbk;
    node[8] = (uint32_t)(uintptr_t)tx_evt_canceled_cbk;
    return c3_rt_sched_insert((uintptr_t)node) == 0u;
}

static TX_DRAM struct {
    uint8_t act_id;
    uint8_t phy;
    uint8_t payload_len;
    bool whitening_on;
    uint16_t em_buf;
    uint32_t abort_budget_us;
    uint16_t cs_image[C3_BIS_TX_CS_WORDS];
    uint16_t txdesc_image[C3_BIS_TX_TXDESC_WORDS];
    uint8_t payload[C3_BIS_TX_MAX_PDU];
} g_tx_bench_cfg;
static TX_DRAM volatile bool g_tx_bench_done;
static TX_DRAM volatile bool g_tx_bench_canceled;
static TX_DRAM volatile bool g_tx_bench_abort_fired;
static TX_DRAM volatile uint32_t g_tx_bench_status;
static TX_DRAM volatile uint16_t g_tx_bench_cs68;
static TX_DRAM volatile uint32_t g_tx_bench_d4;
static TX_DRAM volatile uint16_t g_tx_bench_txptr;
static TX_DRAM volatile uint16_t g_tx_bench_txphce;
static TX_DRAM volatile uint32_t g_tx_bench_rwble_armed;
static TX_DRAM volatile uint32_t g_tx_bench_rwble_after;
static TX_DRAM volatile uint32_t g_tx_bench_rftest_after;

static inline void *TX_IRAM tx_em_map(uint16_t em_off)
{
    typedef void *(*emi_map_fn_t)(uint16_t);
    return ((emi_map_fn_t)r_plf_funcs_p[188u / 4u])(em_off);
}

static inline uint16_t tx_acl_buf_alloc(uint16_t size)
{
    typedef uint16_t (*alloc_fn_t)(uint16_t);
    return ((alloc_fn_t)r_ip_funcs_p[0x0c4u / 4u])(size);
}

static inline void tx_acl_buf_free(uint16_t em_off)
{
    typedef void (*free_fn_t)(uint16_t);
    ((free_fn_t)r_ip_funcs_p[0x0ccu / 4u])(em_off);
}

static inline void TX_IRAM tx_hygiene_arm_mmio(bool whitening_on)
{
    volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
    volatile uint32_t *rftest = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RFTESTCNTL;
    if (whitening_on) {
        *rwble &= ~C3_BIS_TX_WHIT_DSB_BIT;
    } else {
        *rwble |= C3_BIS_TX_WHIT_DSB_BIT;
    }
    /* FORMAT=2 does not use RFTESTCNTL.TXPKTCNTEN; keep test register cleared. */
    *rftest = 0u;
}

static inline void TX_IRAM tx_hygiene_clear_mmio(c3_bis_tx_engine_t *eng)
{
    volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
    volatile uint32_t *rftest = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RFTESTCNTL;
    *rftest = 0u;
    *rwble &= ~C3_BIS_TX_WHIT_DSB_BIT;
    ++eng->whit_dsb_cleared_cnt;
    ++eng->rftestcntl_cleared_cnt;
}

static bool TX_IRAM tx_abort_deadline_isr(gptimer_handle_t t,
                                          const gptimer_alarm_event_data_t *d,
                                          void *arg)
{
    (void)t; (void)d; (void)arg;
    if (g_tx_in_flight) {
        volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
        uint32_t before = *rwble;
        if ((before & C3_BIS_TX_RFTEST_ABORT_BIT) == 0u) {
            *rwble = before | C3_BIS_TX_RFTEST_ABORT_BIT;
            ++g_tx_eng.abort_writes;
            g_tx_slot_abort_fired = true;
            g_tx_bench_abort_fired = true;
        }
    }
    return false;
}

static bool tx_timer_prepare(void)
{
    if (g_tx_timer) {
        return true;
    }
    gptimer_config_t cfg = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000u,
    };
#if C3_CIS_RE_IRQ_PRIORITY_SHAPING
    cfg.intr_priority = 3;
#endif
    if (gptimer_new_timer(&cfg, &g_tx_timer) != ESP_OK) {
        g_tx_timer = NULL;
        return false;
    }
    const gptimer_event_callbacks_t cb = {.on_alarm = tx_abort_deadline_isr};
    if (gptimer_register_event_callbacks(g_tx_timer, &cb, NULL) != ESP_OK ||
        gptimer_enable(g_tx_timer) != ESP_OK ||
        gptimer_start(g_tx_timer) != ESP_OK) {
        (void)gptimer_disable(g_tx_timer);
        (void)gptimer_del_timer(g_tx_timer);
        g_tx_timer = NULL;
        return false;
    }
    return true;
}

static void tx_timer_release(void)
{
    if (!g_tx_timer) {
        return;
    }
    (void)gptimer_set_alarm_action(g_tx_timer, NULL);
    (void)gptimer_stop(g_tx_timer);
    (void)gptimer_disable(g_tx_timer);
    (void)gptimer_del_timer(g_tx_timer);
    g_tx_timer = NULL;
}

static void TX_IRAM tx_frame_cbk(uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)coarse;
    if (token != g_tx_token) {
        g_tx_eng.fault = 0x20u;
        return;
    }
    if (g_tx_timer) {
        (void)gptimer_set_alarm_action(g_tx_timer, NULL);
    }

    uint16_t *cs = (uint16_t *)tx_em_map(c3_bis_tx_cs_em_offset(g_tx_slot_act_id));
    uint16_t *txdesc = (uint16_t *)tx_em_map(c3_bis_tx_txdesc_em_offset(g_tx_slot_act_id));
    uint16_t cs_pkt_count = cs ? cs[34] : 0u;
    uint32_t rftest_tx_stat = *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RFTESTTXSTAT;
    uint16_t txptr = txdesc ? txdesc[0] : 0u;
    uint16_t txphce = txdesc ? txdesc[1] : 0u;

    tx_hygiene_clear_mmio(&g_tx_eng);

    if (g_tx_bench_active) {
        g_tx_bench_cs68 = cs_pkt_count;
        g_tx_bench_d4 = rftest_tx_stat;
        g_tx_bench_txptr = txptr;
        g_tx_bench_txphce = txphce;
        g_tx_bench_rwble_after = *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
        g_tx_bench_rftest_after = *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RFTESTCNTL;
        g_tx_bench_status = status;
        g_tx_bench_done = true;
    } else {
        uint8_t sb = g_tx_slot_bank;
        uint8_t sbis = g_tx_slot_bis;
        uint8_t scopy = g_tx_slot_copy;
        bool abort_fired = g_tx_slot_abort_fired;
        bool is_last_copy = (scopy + 1u >= g_tx_eng.cfg.nse);
        g_tx_eng.last_cs_pkt_count = cs_pkt_count;
        g_tx_eng.last_rftest_tx_stat = rftest_tx_stat;
        if (status == 4u) {
            c3_bis_tx_engine_on_skip(&g_tx_eng, sb, sbis, scopy);
        } else {
            (void)c3_bis_tx_engine_on_end(&g_tx_eng, sb, sbis, scopy,
                                          status, abort_fired, is_last_copy);
        }
        g_tx_in_flight = false;
        (void)c3_rt_sched_remove((uintptr_t)g_tx_nodes[sb][sbis][scopy], 1u);
        tx_release_subevent_isr(sb, is_last_copy);
        if (g_tx_deferred_elt != 0u && !g_tx_stopping && g_tx_eng.active) {
            uintptr_t def = g_tx_deferred_elt;
            g_tx_deferred_elt = 0u;
            tx_evt_start_cbk(def);
        }
        return;
    }
    g_tx_in_flight = false;
    (void)c3_rt_sched_remove((uintptr_t)g_tx_node, 1u);
}

static bool TX_IRAM tx_arm_abort_timer(uint32_t anchor_hs, uint32_t anchor_fine, uint32_t budget_us)
{
    if (!g_tx_timer) {
        return false;
    }
    uint32_t now_c = 0u, now_f = 0u, delay_us = 0u;
    uint64_t count = 0u;
    c3_bt_probe_time_read(&now_c, &now_f);
    if (!c3_rx_deadline_delay_us(now_c, now_f, anchor_hs, anchor_fine, budget_us, &delay_us) ||
        gptimer_get_raw_count(g_tx_timer, &count) != ESP_OK) {
        return false;
    }
    gptimer_alarm_config_t alarm = {.alarm_count = count + delay_us};
    return gptimer_set_alarm_action(g_tx_timer, &alarm) == ESP_OK;
}

static void TX_IRAM tx_evt_start_cbk(uintptr_t elt)
{
    uint8_t nb = 0u, nbis = 0u, ncopy = 0u;
    bool is_bench = (elt == (uintptr_t)g_tx_node);
    bool is_pool = !is_bench && tx_node_decode(elt, &nb, &nbis, &ncopy);
    if (is_pool && g_tx_eng.active && g_tx_in_flight) {
        if (g_tx_deferred_elt == 0u) {
            g_tx_deferred_elt = elt;
            ++g_tx_eng.deferred_cnt[nbis][ncopy];
            return;
        }
        g_tx_eng.fault = 0x31u;
        return;
    }
    if ((!is_bench && !is_pool) || g_tx_in_flight ||
        (!g_tx_eng.active && !g_tx_bench_active)) {
        g_tx_eng.fault = 0x30u | (g_tx_in_flight ? 1u : 0u);
        return;
    }

    uint8_t act_id;
    uint8_t phy;
    uint8_t payload_len;
    bool whitening_on;
    uint32_t budget_us;
    uint16_t *cs;
    uint16_t *txdesc;
    uint8_t *buf;

    if (is_bench) {
        act_id = g_tx_bench_cfg.act_id;
        phy = g_tx_bench_cfg.phy;
        payload_len = g_tx_bench_cfg.payload_len;
        whitening_on = g_tx_bench_cfg.whitening_on;
        budget_us = g_tx_bench_cfg.abort_budget_us
                        ? g_tx_bench_cfg.abort_budget_us
                        : c3_bis_tx_abort_budget_us(payload_len, phy);
        cs = (uint16_t *)tx_em_map(c3_bis_tx_cs_em_offset(act_id));
        txdesc = (uint16_t *)tx_em_map(c3_bis_tx_txdesc_em_offset(act_id));
        buf = (uint8_t *)tx_em_map(g_tx_bench_cfg.em_buf);
        if (!cs || !txdesc || !buf) {
            g_tx_eng.fault = 1u;
            g_tx_bench_done = true;
            (void)c3_rt_sched_remove(elt, 1u);
            return;
        }
        memcpy(cs, g_tx_bench_cfg.cs_image, sizeof(g_tx_bench_cfg.cs_image));
        memcpy(txdesc, g_tx_bench_cfg.txdesc_image, sizeof(g_tx_bench_cfg.txdesc_image));
        if (payload_len > 0u) {
            memcpy(buf, g_tx_bench_cfg.payload, payload_len);
        }
    } else {
        c3_bis_tx_bank_t *bank = &g_tx_eng.banks[nbis][nb];
        if (!bank->staged) {
            (void)c3_rt_sched_remove(elt, 1u);
            tx_release_subevent_isr(nb, false);
            return;
        }
        act_id = g_tx_eng.cfg.act_id;
        phy = g_tx_eng.cfg.phy;
        payload_len = bank->payload_len;
        whitening_on = true;
        budget_us = c3_bis_tx_abort_budget_us(payload_len, phy);
        cs = (uint16_t *)tx_em_map(c3_bis_tx_cs_em_offset(act_id));
        txdesc = (uint16_t *)tx_em_map(c3_bis_tx_txdesc_em_offset(act_id));
        buf = (uint8_t *)tx_em_map(g_tx_eng.cfg.em_bufs[nbis][nb]);
        if (!cs || !txdesc || !buf) {
            g_tx_eng.fault = 0x40u | (nbis & 3u);
            (void)c3_rt_sched_remove(elt, 1u);
            tx_release_subevent_isr(nb, false);
            return;
        }
        bank->cs_image[11] = (uint16_t)(bank->channels[ncopy] & 0x3fu);
        memcpy(cs, bank->cs_image, sizeof(bank->cs_image));
        memcpy(txdesc, bank->txdesc_image, sizeof(bank->txdesc_image));
        if (payload_len > 0u) {
            memcpy(buf, bank->payload, payload_len);
        }
        g_tx_slot_bank = nb;
        g_tx_slot_bis = nbis;
        g_tx_slot_copy = ncopy;
    }

    g_tx_slot_act_id = act_id;
    g_tx_slot_abort_fired = false;
    tx_hygiene_arm_mmio(whitening_on);
    if (g_tx_bench_active) {
        g_tx_bench_rwble_armed = *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
    }

    const uint32_t *ev_node = (const uint32_t *)elt;
    uint32_t anchor_hs = ev_node[1];
    uint32_t anchor_fine = ev_node[2];
    ++g_tx_token;
    uint32_t dur_hus = c3_bis_tx_airtime_hus(payload_len, phy) + 400u;
    if (dur_hus < 1250u) {
        dur_hus = 1250u;
    }
    c3_bis_tx_build_prog_desc(g_tx_prog_desc, (uint32_t)(uintptr_t)tx_frame_cbk,
                              anchor_hs, anchor_fine, dur_hus, g_tx_token, act_id);
    if (is_pool) {
        uint32_t now_c = 0u, now_f = 0u;
        c3_bt_probe_time_read(&now_c, &now_f);
        int32_t diff_hs = (int32_t)((anchor_hs - now_c) & TX_HS_MASK);
        if (diff_hs >= (int32_t)((TX_HS_MASK + 1u) / 2u)) {
            diff_hs -= (int32_t)(TX_HS_MASK + 1u);
        }
        int32_t lead_hus = diff_hs * 625 + ((int32_t)anchor_fine - (int32_t)now_f);
        if (lead_hus < g_tx_eng.min_lead_hus[nbis][ncopy]) {
            g_tx_eng.min_lead_hus[nbis][ncopy] = lead_hus;
        }
        if (lead_hus < 625) {
            ++g_tx_eng.late_push[nbis][ncopy];
        }
    }
    if (!c3_rt_sched_prog_push(g_tx_prog_desc)) {
        tx_hygiene_clear_mmio(&g_tx_eng);
        g_tx_eng.fault = 0x50u | ((nb & 1u) << 3) | ((nbis & 1u) << 2) | (ncopy & 3u);
        if (g_tx_bench_active) {
            g_tx_bench_done = true;
        }
        (void)c3_rt_sched_remove(elt, 1u);
        if (is_pool) {
            tx_release_subevent_isr(nb, true);
        }
        return;
    }
    g_tx_in_flight = true;
    if (!tx_arm_abort_timer(anchor_hs, anchor_fine, budget_us)) {
        volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
        *rwble |= C3_BIS_TX_RFTEST_ABORT_BIT;
        ++g_tx_eng.abort_writes;
        g_tx_bench_abort_fired = true;
        g_tx_eng.fault = 0x60u | ((nb & 1u) << 3) | ((nbis & 1u) << 2) | (ncopy & 3u);
    }
    ++g_tx_eng.subevents_started;
}

static void TX_IRAM tx_evt_canceled_cbk(uintptr_t elt)
{
    uint8_t nb = 0u, nbis = 0u, ncopy = 0u;
    if (elt == (uintptr_t)g_tx_node) {
        ++g_tx_eng.subevents_skipped;
        if (g_tx_bench_active) {
            g_tx_bench_canceled = true;
            g_tx_bench_done = true;
        }
    } else if (tx_node_decode(elt, &nb, &nbis, &ncopy)) {
        c3_bis_tx_engine_on_skip(&g_tx_eng, nb, nbis, ncopy);
        tx_release_subevent_isr(nb, false);
    }
}

static bool TX_IRAM tx_is_node(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb)
{
    if (start_cb != (uint32_t)(uintptr_t)tx_evt_start_cbk ||
        cancel_cb != (uint32_t)(uintptr_t)tx_evt_canceled_cbk) {
        return false;
    }
    return node == (uintptr_t)g_tx_node || tx_node_decode(node, NULL, NULL, NULL);
}

static bool TX_IRAM tx_verify_frame(uint32_t cb, uint32_t token)
{
    return cb == (uint32_t)(uintptr_t)tx_frame_cbk && token == g_tx_token && g_tx_token != 0u;
}

static bool TX_IRAM tx_prepared_program(uintptr_t node, const void *desc)
{
    if (desc != (const void *)g_tx_prog_desc) {
        return false;
    }
    return node == (uintptr_t)g_tx_node || tx_node_decode(node, NULL, NULL, NULL);
}

static void free_em_buffers(void)
{
    for (unsigned b = 0u; b < C3_BIS_TX_MAX_BIS; ++b) {
        for (unsigned p = 0u; p < C3_BIS_TX_PING_PONG; ++p) {
            if (g_tx_eng.cfg.em_bufs[b][p]) {
                tx_acl_buf_free(g_tx_eng.cfg.em_bufs[b][p]);
                g_tx_eng.cfg.em_bufs[b][p] = 0u;
            }
        }
    }
}

static void tx_stage_bank(uint8_t bank_idx)
{
    if (!g_tx_eng.active || bank_idx >= C3_BIS_TX_PING_PONG) {
        return;
    }
    if (g_tx_eng.banks[0][bank_idx].staged || g_tx_bank_pending[bank_idx] > 0u) {
        return;
    }
    uint32_t ev_hs = g_tx_eng.next_anchor_hs;
    uint64_t ev_pcnt = g_tx_eng.payload_count;
    uint16_t ev_cnt = g_tx_eng.evt_counter;
    uint8_t inserted = 0u;
    for (unsigned b = 0u; b < g_tx_eng.cfg.num_bis; ++b) {
        uint32_t b_hs = 0u, b_fine = 0u;
        c3_bis_tx_subevent_anchor(ev_hs, 0u, (uint8_t)b, 0u,
                                  g_tx_eng.cfg.sub_interval_us, g_tx_eng.cfg.bis_spacing_us,
                                  &b_hs, &b_fine);
        if (g_tx_soak_mode) {
            (void)c3_bis_tx_engine_stage_bis(&g_tx_eng, bank_idx, (uint8_t)b,
                                             ev_cnt, ev_pcnt,
                                             b_hs, b_fine,
                                             g_tx_soak_payload, g_tx_soak_len,
                                             g_tx_seq[b]++, true);
        } else {
            c3_native_iso_tx_sdu_t sdu;
            bool has_sdu = g_tx_chans[b] && c3_native_iso_broadcaster_tx_pop(g_tx_chans[b], &sdu);
            (void)c3_bis_tx_engine_stage_bis(&g_tx_eng, bank_idx, (uint8_t)b,
                                             ev_cnt, ev_pcnt,
                                             b_hs, b_fine,
                                             has_sdu ? sdu.data : NULL,
                                             has_sdu ? (uint8_t)sdu.length : 0u,
                                             has_sdu ? sdu.seq_num : g_tx_seq[b]++,
                                             has_sdu);
        }
        /* Pre-insert all NSE copies for this BIS ahead of the BIG anchor
         * so consecutive 1200 us subevents bypass the 1437.5 us insert lead floor. */
        for (uint8_t c = 0u; c < g_tx_eng.cfg.nse; ++c) {
            uint32_t s_hs = 0u, s_fine = 0u;
            c3_bis_tx_subevent_anchor(ev_hs, 0u, (uint8_t)b, c,
                                      g_tx_eng.cfg.sub_interval_us, g_tx_eng.cfg.bis_spacing_us,
                                      &s_hs, &s_fine);
            if (tx_insert_subevent_node(bank_idx, (uint8_t)b, c, s_hs, s_fine)) {
                ++inserted;
            } else {
                ++g_tx_eng.subevents_skipped;
            }
        }
    }
    g_tx_bank_pending[bank_idx] = inserted;
    if (inserted == 0u) {
        for (unsigned b = 0u; b < g_tx_eng.cfg.num_bis; ++b) {
            g_tx_eng.banks[b][bank_idx].staged = false;
        }
    }
    c3_bis_tx_engine_advance_event(&g_tx_eng);
    c3_per_adv_biginfo_update_anchor(ev_hs, ev_pcnt);
}

static void tx_worker_task(void *arg)
{
    (void)arg;
    while (!g_tx_stopping) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
        if (!g_tx_stopping && g_tx_eng.active) {
            c3_bis_tx_driver_poll();
            tx_stage_bank(0u);
            tx_stage_bank(1u);
        }
    }
    g_tx_task = NULL;
    vTaskDelete(NULL);
}

static void on_sdu_queued(uint8_t bis_idx)
{
    (void)bis_idx;
    if (g_tx_task) {
        xTaskNotifyGive(g_tx_task);
    }
}

static esp_err_t on_big_create(uint8_t adv_handle,
                               const esp_ble_iso_big_create_param_t *param,
                               esp_ble_iso_chan_t *const *chans,
                               uint8_t num_bis)
{
    (void)adv_handle;
    if (!param || !chans || num_bis == 0u || num_bis > C3_BIS_TX_MAX_BIS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (param->encryption) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (g_tx_eng.active) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t act_id = 7u;
#if C3_CIS_RE_STANDALONE_STREAM
    if (!c3_activity_guard_acquire_standalone_slots(&act_id, 1u)) {
        return ESP_ERR_INVALID_STATE;
    }
#else
    uint8_t states[20];
    uint32_t table_raw = 0u;
    unsigned count = c3_sync_probe_manager_snapshot(states, &table_raw);
    if (count <= act_id || states[act_id] != 0u) {
        return ESP_ERR_INVALID_STATE;
    }
#endif

    c3_bis_tx_config_t cfg = {
        .num_bis = num_bis,
        .nse = 3u,
        .irc = 3u,
        .phy = 1u,
        .max_pdu = (uint8_t)(chans[0]->qos->tx->max_pdu ? chans[0]->qos->tx->max_pdu
                                                        : chans[0]->qos->tx->sdu),
        .tx_pwr_idx = 8u,
        .iso_interval = param->iso_interval ? param->iso_interval : 8u,
        .sub_interval_us = (num_bis >= 2u) ? 1100u : 1600u,
        .bis_spacing_us = (num_bis >= 2u) ? 3300u : 4800u,
        .sdu_interval_us = param->interval ? param->interval : 10000u,
        .seed_aa = 0x8e89bed6u ^ 0x12345678u,
        .base_crc_init = 0x5a3cu,
        .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .act_id = act_id,
    };

    for (unsigned b = 0u; b < num_bis; ++b) {
        for (unsigned p = 0u; p < C3_BIS_TX_PING_PONG; ++p) {
            uint16_t em = tx_acl_buf_alloc(255u);
            if (!em) {
                for (unsigned bb = 0u; bb <= b; ++bb) {
                    for (unsigned pp = 0u; pp < C3_BIS_TX_PING_PONG; ++pp) {
                        if (cfg.em_bufs[bb][pp]) tx_acl_buf_free(cfg.em_bufs[bb][pp]);
                    }
                }
#if C3_CIS_RE_STANDALONE_STREAM
                (void)c3_activity_guard_release_standalone();
#endif
                return ESP_ERR_NO_MEM;
            }
            cfg.em_bufs[b][p] = em;
        }
        g_tx_chans[b] = chans[b];
        g_tx_seq[b] = 0u;
    }

    uint32_t now_c = 0u, now_f = 0u;
    register uint32_t a0 __asm__("a0");
    register uint32_t a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0), "=r"(a1)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    now_c = a0;
    (void)now_f;
    uint32_t first_anchor_hs = (now_c + 64u) & TX_HS_MASK;

    if (!c3_bis_tx_engine_init(&g_tx_eng, &cfg, first_anchor_hs, 0u)) {
        free_em_buffers();
#if C3_CIS_RE_STANDALONE_STREAM
        (void)c3_activity_guard_release_standalone();
#endif
        return ESP_ERR_INVALID_ARG;
    }
    if (!tx_timer_prepare()) {
        g_tx_eng.active = false;
        free_em_buffers();
#if C3_CIS_RE_STANDALONE_STREAM
        (void)c3_activity_guard_release_standalone();
#endif
        return ESP_ERR_NO_MEM;
    }

    c3_rt_bis_tx_hooks_t hooks = {
        .is_node = tx_is_node,
        .verify_frame = tx_verify_frame,
        .prepared_program = tx_prepared_program,
    };
    c3_rt_sched_set_bis_tx_hooks(&hooks);
    g_tx_token = TX_TOKEN_BASE;
    g_tx_in_flight = false;
    g_tx_deferred_elt = 0u;

    c3_biginfo_t bi;
    c3_bis_tx_engine_build_biginfo(&g_tx_eng, &bi);
    (void)c3_per_adv_biginfo_configure_unenc(0u, &bi, first_anchor_hs);

    /* Pre-stage both ping-pong banks and start continuous 3-copy worker task. */
    g_tx_soak_mode = false;
    g_tx_stopping = false;
    g_tx_chain_armed = false;
    g_tx_bank_flips = 0u;
    tx_stage_bank(0u);
    tx_stage_bank(1u);
    if (xTaskCreate(tx_worker_task, "c3_bis_tx", 3072u, NULL,
                    configMAX_PRIORITIES - 3, &g_tx_task) != pdPASS) {
        g_tx_task = NULL;
        tx_remove_all_nodes();
        c3_per_adv_biginfo_disable();
        c3_rt_sched_set_bis_tx_hooks(NULL);
        tx_timer_release();
        g_tx_eng.active = false;
        free_em_buffers();
#if C3_CIS_RE_STANDALONE_STREAM
        (void)c3_activity_guard_release_standalone();
#endif
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void on_big_terminate(void)
{
    g_tx_stopping = true;
    if (g_tx_in_flight) {
        *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL |= C3_BIS_TX_RFTEST_ABORT_BIT;
    }
    if (g_tx_task) {
        xTaskNotifyGive(g_tx_task);
        for (unsigned i = 0u; i < 40u && g_tx_task; ++i) {
            vTaskDelay(1);
        }
    }
    tx_remove_all_nodes();
    g_tx_chain_armed = false;
    g_tx_in_flight = false;
    g_tx_deferred_elt = 0u;
    g_tx_soak_mode = false;
    c3_per_adv_biginfo_disable();
    c3_rt_sched_set_bis_tx_hooks(NULL);
    tx_timer_release();
    g_tx_eng.active = false;
    free_em_buffers();
    for (unsigned b = 0u; b < C3_BIS_TX_MAX_BIS; ++b) {
        g_tx_chans[b] = NULL;
    }
#if C3_CIS_RE_STANDALONE_STREAM
    (void)c3_activity_guard_release_standalone();
#endif
}

bool c3_bis_tx_driver_register_broadcaster_ops(void)
{
    c3_native_iso_broadcaster_rf_ops_t ops = {
        .on_big_create = on_big_create,
        .on_big_terminate = on_big_terminate,
        .on_sdu_queued = on_sdu_queued,
    };
    c3_native_iso_broadcaster_set_rf_ops(&ops);
    return true;
}

void c3_bis_tx_driver_unregister_broadcaster_ops(void)
{
    c3_native_iso_broadcaster_set_rf_ops(NULL);
}

void c3_bis_tx_driver_poll(void)
{
    c3_bis_tx_completion_t comp;
    while (c3_bis_tx_engine_pop_completion(&g_tx_eng, &comp)) {
        if (!g_tx_soak_mode && comp.bis_idx < g_tx_eng.cfg.num_bis && g_tx_chans[comp.bis_idx]) {
            (void)c3_native_iso_broadcaster_tx_complete(g_tx_chans[comp.bis_idx],
                                                        comp.seq_num,
                                                        comp.anchor_ts_us,
                                                        comp.offset_us);
        }
    }
    if (!g_tx_eng.active) {
        return;
    }
    uint8_t next_bank = (uint8_t)(g_tx_eng.stage_bank & 1u);
    tx_stage_bank(next_bank);
}

bool c3_bis_tx_driver_is_active(void)
{
    return g_tx_eng.active;
}

void c3_bis_tx_driver_get_engine_snapshot(c3_bis_tx_engine_t *out)
{
    if (out) {
        unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
        *out = g_tx_eng;
        RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    }
}

bool c3_bis_tx_bench_run_custom(uint8_t gate_id, uint8_t act_id, uint8_t channel_idx,
                                uint8_t phy, uint8_t tx_pwr_idx, uint8_t hdr0,
                                uint32_t aa, uint32_t crc_init, bool whitening_on,
                                const uint8_t *payload, uint8_t payload_len,
                                uint32_t abort_budget_us_override,
                                c3_bis_tx_bench_result_t *out)
{
    if (!out || act_id >= 10u || channel_idx > 39u || phy > 1u ||
        payload_len > C3_BIS_TX_MAX_PDU || (payload_len > 0u && !payload)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->gate_id = gate_id;

    if (g_tx_eng.active || g_tx_bench_active || g_tx_in_flight) {
        out->detail = 3u;
        return false;
    }

    uint16_t em_buf = tx_acl_buf_alloc(255u);
    if (!em_buf) {
        out->detail = 1u;
        return false;
    }
    bool owns_timer = (g_tx_timer == NULL);
    if (!tx_timer_prepare()) {
        tx_acl_buf_free(em_buf);
        out->detail = 4u;
        return false;
    }

    uint16_t td_off = c3_bis_tx_txdesc_em_offset(act_id);
    memset(&g_tx_bench_cfg, 0, sizeof(g_tx_bench_cfg));
    g_tx_bench_cfg.act_id = act_id;
    g_tx_bench_cfg.phy = phy;
    g_tx_bench_cfg.payload_len = payload_len;
    g_tx_bench_cfg.whitening_on = whitening_on;
    g_tx_bench_cfg.em_buf = em_buf;
    g_tx_bench_cfg.abort_budget_us = abort_budget_us_override;
    c3_bis_tx_build_cs(g_tx_bench_cfg.cs_image, phy, 0u, 0u, aa, crc_init,
                       channel_idx, tx_pwr_idx, td_off);
    c3_bis_tx_build_txdesc(g_tx_bench_cfg.txdesc_image, hdr0, payload_len, em_buf);
    if (payload_len > 0u) {
        memcpy(g_tx_bench_cfg.payload, payload, payload_len);
    }

    c3_rt_bis_tx_hooks_t hooks = {
        .is_node = tx_is_node,
        .verify_frame = tx_verify_frame,
        .prepared_program = tx_prepared_program,
    };
    c3_rt_sched_set_bis_tx_hooks(&hooks);

    uint32_t now_c = 0u, now_f = 0u;
    c3_bt_probe_time_read(&now_c, &now_f);
    uint32_t dur_hus = c3_bis_tx_airtime_hus(payload_len, phy) + 400u;
    if (dur_hus < 1250u) {
        dur_hus = 1250u;
    }
    memset(g_tx_node, 0, sizeof(g_tx_node));
    g_tx_node[1] = (now_c + 16u) & TX_HS_MASK; /* ~5 ms lead */
    g_tx_node[2] = 0u;
    g_tx_node[4] = dur_hus;
    *(uint16_t *)(&g_tx_node[5]) = 0x0000u; /* mode=0 (NO_ASAP), strict unmovable BIS timing */
    ((uint8_t *)g_tx_node)[22] = C3_BIS_TX_DEFAULT_PRIO;
    g_tx_node[6] = (uint32_t)(uintptr_t)tx_evt_start_cbk;
    g_tx_node[8] = (uint32_t)(uintptr_t)tx_evt_canceled_cbk;

    g_tx_token = (g_tx_token < TX_TOKEN_BASE) ? TX_TOKEN_BASE : g_tx_token;
    g_tx_bench_done = false;
    g_tx_bench_canceled = false;
    g_tx_bench_abort_fired = false;
    g_tx_bench_status = 0xffffffffu;
    g_tx_bench_cs68 = 0u;
    g_tx_bench_d4 = 0u;
    g_tx_bench_txptr = 0u;
    g_tx_bench_txphce = 0u;
    g_tx_bench_rwble_armed = 0u;
    g_tx_bench_rwble_after = 0u;
    g_tx_bench_rftest_after = 0u;
    g_tx_bench_active = true;

    uint32_t ins_rc = c3_rt_sched_insert((uintptr_t)g_tx_node);
    if (ins_rc != 0u) {
        g_tx_bench_active = false;
        c3_rt_sched_set_bis_tx_hooks(NULL);
        if (owns_timer) tx_timer_release();
        tx_acl_buf_free(em_buf);
        out->detail = 0x100u | ins_rc;
        return false;
    }

    bool timed_out = true;
    for (unsigned i = 0u; i < 40u; ++i) {
        if (g_tx_bench_done) {
            timed_out = false;
            break;
        }
        vTaskDelay(1);
    }

    if (timed_out) {
        volatile uint32_t *rwble = (volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL;
        *rwble |= C3_BIS_TX_RFTEST_ABORT_BIT;
        vTaskDelay(pdMS_TO_TICKS(2));
        (void)c3_rt_sched_remove((uintptr_t)g_tx_node, 0u);
        tx_hygiene_clear_mmio(&g_tx_eng);
    }

    g_tx_bench_active = false;
    g_tx_in_flight = false;
    g_tx_deferred_elt = 0u;
    c3_rt_sched_set_bis_tx_hooks(NULL);
    if (owns_timer) {
        tx_timer_release();
    }
    tx_acl_buf_free(em_buf);

    out->end_evt_fired = (!timed_out && !g_tx_bench_canceled && g_tx_bench_status != 4u);
    out->abort_fired = g_tx_bench_abort_fired;
    out->cs_pkt_count = g_tx_bench_cs68;
    out->rftest_tx_stat = g_tx_bench_d4;
    out->txptr_after = g_tx_bench_txptr;
    out->txphce_after = g_tx_bench_txphce;
    out->txdone_set = (g_tx_bench_txptr & C3_BIS_TX_TXDONE_BIT) != 0u;
    out->rwblecntl_armed = g_tx_bench_rwble_armed;
    out->rwblecntl_after = g_tx_bench_rwble_after;
    out->rftestcntl_after = g_tx_bench_rftest_after;
    out->detail = em_buf;
    out->passed = out->end_evt_fired &&
                  !out->abort_fired &&
                  out->rftestcntl_after == 0u &&
                  (out->rwblecntl_after & C3_BIS_TX_WHIT_DSB_BIT) == 0u;
    return out->passed;
}

static bool run_single_tx_bench(uint8_t gate_id, uint8_t act_id, uint8_t channel_idx,
                                uint8_t tx_pwr_idx, uint8_t hdr0, uint32_t aa,
                                uint32_t crc_init, bool whitening_on,
                                c3_bis_tx_bench_result_t *out)
{
    static const uint8_t pat[16] = {
        0xa1, 0xa2, 0xa3, 0xa4, 0x55, 0xaa, 0x0f, 0xf0,
        0x11, 0x22, 0x33, 0x44, 0x66, 0x77, 0x88, 0x99
    };
    return c3_bis_tx_bench_run_custom(gate_id, act_id, channel_idx, 1u, tx_pwr_idx,
                                      hdr0, aa, crc_init, whitening_on,
                                      pat, sizeof(pat), 0u, out);
}

bool c3_bis_tx_bench_gate1_single_shot(uint8_t act_id, uint8_t channel_idx,
                                       uint8_t tx_pwr_idx, c3_bis_tx_bench_result_t *out)
{
    return run_single_tx_bench(1u, act_id, channel_idx, tx_pwr_idx, 0x00u,
                               0x71764129u, 0x555555u, false, out);
}

bool c3_bis_tx_bench_gate2_header_passthrough(uint8_t act_id, uint8_t channel_idx,
                                              uint8_t header_byte0,
                                              c3_bis_tx_bench_result_t *out)
{
    return run_single_tx_bench(2u, act_id, channel_idx, 0u, header_byte0,
                               0x71764129u, 0x555555u, false, out);
}

bool c3_bis_tx_bench_gate3_whitening_custom_aa(uint8_t act_id, uint8_t channel_idx,
                                               uint32_t aa, uint32_t crc_init,
                                               c3_bis_tx_bench_result_t *out)
{
    return run_single_tx_bench(3u, act_id, channel_idx, 0u, 0x00u,
                               aa, crc_init, true, out);
}

bool c3_bis_tx_bench_gate4_nonzero_act_id(uint8_t act_id, uint8_t channel_idx,
                                          c3_bis_tx_bench_result_t *out)
{
    if (act_id == 0u) {
        return false;
    }
    return run_single_tx_bench(4u, act_id, channel_idx, 0u, 0x00u,
                               0x8e89bed6u, 0x5a3c01u, true, out);
}

bool c3_bis_tx_bench_gate5_biginfo_acad(uint8_t per_adv_act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs,
                                        c3_bis_tx_bench_result_t *out)
{
    if (!out || !info) return false;
    memset(out, 0, sizeof(*out));
    out->gate_id = 5u;
    if (!c3_per_adv_biginfo_install()) {
        out->detail = 1u;
        return false;
    }
    if (!c3_per_adv_biginfo_configure_unenc(per_adv_act_id, info, first_big_anchor_hs)) {
        out->detail = 2u;
        return false;
    }
    out->passed = true;
    return true;
}

bool c3_bis_tx_bench_continuous_soak(uint8_t act_id,
                                     uint8_t num_bis,
                                     uint8_t nse,
                                     uint8_t payload_len,
                                     uint32_t duration_ms,
                                     c3_bis_tx_soak_result_t *out)
{
    if (!out || num_bis == 0u || num_bis > C3_BIS_TX_MAX_BIS ||
        nse == 0u || nse > C3_BIS_TX_MAX_SUBEVENTS || payload_len > C3_BIS_TX_MAX_PDU) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->num_bis = num_bis;
    out->nse = nse;
    out->payload_len = payload_len;
    out->duration_ms = duration_ms;

    if (g_tx_eng.active || !c3_rt_sched_state()->active) {
        return false;
    }

    c3_bis_tx_config_t cfg = {
        .num_bis = num_bis,
        .nse = nse,
        .irc = nse,
        .phy = 1u,
        .max_pdu = payload_len ? payload_len : 1u,
        .tx_pwr_idx = 8u,
        .iso_interval = 8u, /* 10 ms */
        .sub_interval_us = (num_bis >= 2u) ? 1100u : 1600u,
        .bis_spacing_us = (num_bis >= 2u) ? 3300u : 4800u,
        .sdu_interval_us = 10000u,
        .seed_aa = 0x8e89bed6u ^ 0x12345678u,
        .base_crc_init = 0x5a3cu,
        .chmap = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .act_id = act_id,
    };

    for (unsigned b = 0u; b < num_bis; ++b) {
        for (unsigned p = 0u; p < C3_BIS_TX_PING_PONG; ++p) {
            uint16_t em = tx_acl_buf_alloc(255u);
            if (!em) {
                for (unsigned bb = 0u; bb <= b; ++bb) {
                    for (unsigned pp = 0u; pp < C3_BIS_TX_PING_PONG; ++pp) {
                        if (cfg.em_bufs[bb][pp]) tx_acl_buf_free(cfg.em_bufs[bb][pp]);
                    }
                }
                return false;
            }
            cfg.em_bufs[b][p] = em;
        }
        g_tx_seq[b] = 0u;
    }

    uint32_t now_c = 0u, now_f = 0u;
    c3_bt_probe_time_read(&now_c, &now_f);
    uint32_t first_anchor_hs = (now_c + 32u) & TX_HS_MASK;
    if (!c3_bis_tx_engine_init(&g_tx_eng, &cfg, first_anchor_hs, 0u) || !tx_timer_prepare()) {
        g_tx_eng.active = false;
        free_em_buffers();
        return false;
    }

    for (unsigned i = 0u; i < payload_len; ++i) {
        g_tx_soak_payload[i] = (uint8_t)(0x40u + (i & 0x3fu));
    }
    g_tx_soak_len = payload_len;
    g_tx_soak_mode = true;
    g_tx_bench_active = false;
    g_tx_stopping = false;
    g_tx_chain_armed = false;
    g_tx_in_flight = false;
    g_tx_deferred_elt = 0u;
    g_tx_bank_flips = 0u;
    g_tx_token = TX_TOKEN_BASE;

    c3_rt_bis_tx_hooks_t hooks = {
        .is_node = tx_is_node,
        .verify_frame = tx_verify_frame,
        .prepared_program = tx_prepared_program,
    };
    c3_rt_sched_set_bis_tx_hooks(&hooks);

    tx_stage_bank(0u);
    tx_stage_bank(1u);
    if (xTaskCreate(tx_worker_task, "c3_bis_tx", 3072u, NULL,
                    configMAX_PRIORITIES - 3, &g_tx_task) != pdPASS) {
        g_tx_task = NULL;
        tx_remove_all_nodes();
        g_tx_soak_mode = false;
        g_tx_eng.active = false;
        c3_rt_sched_set_bis_tx_hooks(NULL);
        tx_timer_release();
        free_em_buffers();
        return false;
    }

    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    g_tx_stopping = true;
    if (g_tx_in_flight) {
        *(volatile uint32_t *)(uintptr_t)C3_BIS_TX_MMIO_RWBLECNTL |= C3_BIS_TX_RFTEST_ABORT_BIT;
    }
    if (g_tx_task) {
        xTaskNotifyGive(g_tx_task);
        for (unsigned i = 0u; i < 40u && g_tx_task; ++i) {
            vTaskDelay(1);
        }
    }
    tx_remove_all_nodes();
    for (unsigned i = 0u; i < 20u && g_tx_in_flight; ++i) {
        vTaskDelay(1);
    }
    tx_hygiene_clear_mmio(&g_tx_eng);
    g_tx_chain_armed = false;
    g_tx_soak_mode = false;
    c3_rt_sched_set_bis_tx_hooks(NULL);
    tx_timer_release();
    free_em_buffers();
    g_tx_eng.active = false;

    out->events_staged = g_tx_eng.events_staged;
    out->subevents_started = g_tx_eng.subevents_started;
    out->subevents_ended = g_tx_eng.subevents_ended;
    out->subevents_skipped = g_tx_eng.subevents_skipped;
    out->pkt_ok = g_tx_eng.pkt_ok;
    out->pkt_missing = g_tx_eng.pkt_missing;
    out->pkt_overrun = g_tx_eng.pkt_overrun;
    out->abort_writes = g_tx_eng.abort_writes;
    out->bank_flips = g_tx_bank_flips;
    out->engine_fault = g_tx_eng.fault;
    out->sched_fault = c3_rt_sched_state()->fault;
    out->passed = (out->pkt_ok > 0u &&
                   out->pkt_overrun == 0u &&
                   out->engine_fault == 0u &&
                   out->sched_fault == 0u);
    return out->passed;
}

#else

bool c3_bis_tx_bench_continuous_soak(uint8_t act_id,
                                     uint8_t num_bis,
                                     uint8_t nse,
                                     uint8_t payload_len,
                                     uint32_t duration_ms,
                                     c3_bis_tx_soak_result_t *out)
{
    (void)act_id; (void)num_bis; (void)nse; (void)payload_len; (void)duration_ms;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}

bool c3_bis_tx_driver_register_broadcaster_ops(void) { return false; }
void c3_bis_tx_driver_unregister_broadcaster_ops(void) {}
void c3_bis_tx_driver_poll(void) {}
bool c3_bis_tx_driver_is_active(void) { return false; }
void c3_bis_tx_driver_get_engine_snapshot(c3_bis_tx_engine_t *out)
{
    if (out) memset(out, 0, sizeof(*out));
}
bool c3_bis_tx_bench_gate1_single_shot(uint8_t act_id, uint8_t channel_idx,
                                       uint8_t tx_pwr_idx, c3_bis_tx_bench_result_t *out)
{
    (void)act_id; (void)channel_idx; (void)tx_pwr_idx;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
bool c3_bis_tx_bench_gate2_header_passthrough(uint8_t act_id, uint8_t channel_idx,
                                              uint8_t header_byte0,
                                              c3_bis_tx_bench_result_t *out)
{
    (void)act_id; (void)channel_idx; (void)header_byte0;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
bool c3_bis_tx_bench_gate3_whitening_custom_aa(uint8_t act_id, uint8_t channel_idx,
                                               uint32_t aa, uint32_t crc_init,
                                               c3_bis_tx_bench_result_t *out)
{
    (void)act_id; (void)channel_idx; (void)aa; (void)crc_init;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
bool c3_bis_tx_bench_gate4_nonzero_act_id(uint8_t act_id, uint8_t channel_idx,
                                          c3_bis_tx_bench_result_t *out)
{
    (void)act_id; (void)channel_idx;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
bool c3_bis_tx_bench_gate5_biginfo_acad(uint8_t per_adv_act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs,
                                        c3_bis_tx_bench_result_t *out)
{
    (void)per_adv_act_id; (void)info; (void)first_big_anchor_hs;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}
bool c3_bis_tx_bench_run_custom(uint8_t gate_id, uint8_t act_id, uint8_t channel_idx,
                                uint8_t phy, uint8_t tx_pwr_idx, uint8_t header_byte0,
                                uint32_t aa, uint32_t crc_init, bool whitening_on,
                                const uint8_t *payload, uint8_t payload_len,
                                uint32_t abort_budget_us_override,
                                c3_bis_tx_bench_result_t *out)
{
    (void)gate_id; (void)act_id; (void)channel_idx; (void)phy; (void)tx_pwr_idx;
    (void)header_byte0; (void)aa; (void)crc_init; (void)whitening_on;
    (void)payload; (void)payload_len; (void)abort_budget_us_override;
    if (out) memset(out, 0, sizeof(*out));
    return false;
}

#endif
