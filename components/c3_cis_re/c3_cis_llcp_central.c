#include "c3_cis_llcp_central.h"
#include <string.h>

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "hal/efuse_hal.h"
#include "riscv/csr.h"
#define LLCP_IRAM IRAM_ATTR
#define LLCP_DRAM DRAM_ATTR
extern uintptr_t *r_ip_funcs_p;
extern uintptr_t *r_plf_funcs_p;
extern uint8_t *p_lld_env;
extern uintptr_t lld_con_env[];
#else
#define LLCP_IRAM
#define LLCP_DRAM
#endif

#define LLCP_HS_MASK         0x0fffffffu
#define LLCP_BT_WRAP_HUS     (UINT64_C(0x10000000) * 625u)
#define LLCP_OFFSET_MIN_US   500u
#define LLCP_OFFSET_MAX_US   0x00ffffffu
#define LLCP_TX_SLOTS        4u

/* Pinned ESP32-C3 ECO3 ROM trampoline addresses verified in esp32c3_rev3_rom.elf. */
#define IP_OFF_ACL_TX_ALLOC      (0x0c4u / 4u)
#define IP_OFF_ACL_TX_FREE       (0x0ccu / 4u)
#define IP_OFF_ACL_TX_FREE_ISR   (0x0d0u / 4u)
#define IP_OFF_LLCP_TX_FREE      (0x0f8u / 4u)
#define IP_OFF_LLD_CON_LLCP_TX   (0x368u / 4u)
#define IP_OFF_LLD_CON_RX_LLCP   (0x394u / 4u)
#define IP_OFF_LLM_LE_FEATS_GET  (0x4e4u / 4u)

#define PINNED_LLCP_TX_FREE_ADDR 0x40000b70u
#define PINNED_LLCP_TX_ADDR      0x400010dcu
#define PINNED_RX_LLCP_ADDR      0x40001110u

static inline void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static inline void put_le24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
}

static inline void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static inline uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t get_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

bool LLCP_IRAM c3_cis_llcp_is_cis_rx_pdu(const uint8_t *pdu, uint8_t len)
{
    if (!pdu || len == 0u) {
        return false;
    }
    uint8_t op = pdu[0];
    if (op >= C3_CIS_LLCP_OP_REQ && op <= C3_CIS_LLCP_OP_TERMINATE_IND) {
        return true;
    }
    if (op == C3_CIS_LLCP_OP_REJECT_EXT_IND && len >= 3u) {
        return pdu[1] >= C3_CIS_LLCP_OP_REQ && pdu[1] <= C3_CIS_LLCP_OP_TERMINATE_IND;
    }
    if (op == C3_CIS_LLCP_OP_UNKNOWN_RSP && len >= 2u) {
        return pdu[1] >= C3_CIS_LLCP_OP_REQ && pdu[1] <= C3_CIS_LLCP_OP_TERMINATE_IND;
    }
    return false;
}

bool c3_cis_llcp_encode_req(const c3_cis_llcp_req_t *req,
                            uint8_t out[C3_CIS_LLCP_REQ_LEN])
{
    if (!req || !out ||
        req->phy_c_to_p == 0u || req->phy_p_to_c == 0u ||
        req->max_sdu_c_to_p > 0x0fffu || req->max_sdu_p_to_c > 0x0fffu ||
        req->framed > 1u || req->framing_mode > 1u ||
        req->sdu_interval_c_to_p > 0x000fffffu ||
        req->sdu_interval_p_to_c > 0x000fffffu ||
        req->nse == 0u || req->nse > 31u ||
        req->sub_interval_us > 0x00ffffffu ||
        req->bn_c_to_p > 15u || req->bn_p_to_c > 15u ||
        req->iso_interval < 4u || req->iso_interval > 3200u ||
        req->cis_offset_min_us < LLCP_OFFSET_MIN_US ||
        req->cis_offset_max_us < req->cis_offset_min_us ||
        req->cis_offset_max_us > LLCP_OFFSET_MAX_US) {
        return false;
    }

    uint16_t max_sdu_cp = (uint16_t)((req->max_sdu_c_to_p & 0x0fffu) |
                                     ((uint16_t)(req->framing_mode & 1u) << 14) |
                                     ((uint16_t)(req->framed & 1u) << 15));
    uint16_t max_sdu_pc = (uint16_t)(req->max_sdu_p_to_c & 0x0fffu);

    out[0] = C3_CIS_LLCP_OP_REQ;
    out[1] = req->cig_id;
    out[2] = req->cis_id;
    out[3] = req->phy_c_to_p;
    out[4] = req->phy_p_to_c;
    put_le16(&out[5], max_sdu_cp);
    put_le16(&out[7], max_sdu_pc);
    put_le24(&out[9], req->sdu_interval_c_to_p);
    put_le24(&out[12], req->sdu_interval_p_to_c);
    put_le16(&out[15], req->max_pdu_c_to_p);
    put_le16(&out[17], req->max_pdu_p_to_c);
    out[19] = req->nse;
    put_le24(&out[20], req->sub_interval_us);
    out[23] = (uint8_t)((req->bn_c_to_p & 0x0fu) | ((req->bn_p_to_c & 0x0fu) << 4));
    out[24] = req->ft_c_to_p;
    out[25] = req->ft_p_to_c;
    put_le16(&out[26], req->iso_interval);
    put_le24(&out[28], req->cis_offset_min_us);
    put_le24(&out[31], req->cis_offset_max_us);
    put_le16(&out[34], req->conn_event_count);
    return true;
}

bool c3_cis_llcp_decode_rsp(const uint8_t *pdu,
                            size_t len,
                            c3_cis_llcp_rsp_t *out)
{
    if (!pdu || !out || len != C3_CIS_LLCP_RSP_LEN || pdu[0] != C3_CIS_LLCP_OP_RSP) {
        return false;
    }
    c3_cis_llcp_rsp_t r = {
        .cis_offset_min_us = get_le24(&pdu[1]),
        .cis_offset_max_us = get_le24(&pdu[4]),
        .conn_event_count = get_le16(&pdu[7]),
    };
    if (r.cis_offset_min_us < LLCP_OFFSET_MIN_US ||
        r.cis_offset_max_us < r.cis_offset_min_us ||
        r.cis_offset_max_us > LLCP_OFFSET_MAX_US) {
        return false;
    }
    *out = r;
    return true;
}

bool c3_cis_llcp_encode_ind(const c3_cis_llcp_ind_t *ind,
                            uint8_t out[C3_CIS_LLCP_IND_LEN])
{
    if (!ind || !out ||
        ind->access_address == 0u ||
        ind->cis_offset_us > LLCP_OFFSET_MAX_US ||
        ind->cig_sync_delay_us > LLCP_OFFSET_MAX_US ||
        ind->cis_sync_delay_us > LLCP_OFFSET_MAX_US) {
        return false;
    }
    out[0] = C3_CIS_LLCP_OP_IND;
    put_le32(&out[1], ind->access_address);
    put_le24(&out[5], ind->cis_offset_us);
    put_le24(&out[8], ind->cig_sync_delay_us);
    put_le24(&out[11], ind->cis_sync_delay_us);
    put_le16(&out[14], ind->conn_event_count);
    return true;
}

bool c3_cis_llcp_encode_terminate_ind(uint8_t cig_id,
                                      uint8_t cis_id,
                                      uint8_t reason,
                                      uint8_t out[C3_CIS_LLCP_TERMINATE_IND_LEN])
{
    if (!out) {
        return false;
    }
    out[0] = C3_CIS_LLCP_OP_TERMINATE_IND;
    out[1] = cig_id;
    out[2] = cis_id;
    out[3] = reason;
    return true;
}

bool c3_cis_llcp_compute_cis_anchor(uint32_t acl_anchor_hs,
                                    uint32_t acl_anchor_fine_hus,
                                    uint16_t acl_evt_cnt,
                                    uint32_t acl_itvl_hs,
                                    uint16_t ref_evt_cnt,
                                    uint32_t cis_offset_us,
                                    uint32_t *out_hs,
                                    uint32_t *out_fine_hus)
{
    if (!out_hs || !out_fine_hus ||
        acl_anchor_fine_hus >= 625u || acl_itvl_hs == 0u ||
        cis_offset_us > LLCP_OFFSET_MAX_US) {
        return false;
    }
    int16_t delta_evt = (int16_t)(ref_evt_cnt - acl_evt_cnt);
    int64_t ref_hs = (int64_t)(acl_anchor_hs & LLCP_HS_MASK) +
                     (int64_t)delta_evt * (int64_t)acl_itvl_hs;
    int64_t total_hus = ref_hs * 625 + (int64_t)acl_anchor_fine_hus +
                        (int64_t)cis_offset_us * 2;
    int64_t wrap = (int64_t)LLCP_BT_WRAP_HUS;
    int64_t mod = total_hus % wrap;
    if (mod < 0) {
        mod += wrap;
    }
    *out_hs = (uint32_t)((uint64_t)mod / 625u) & LLCP_HS_MASK;
    *out_fine_hus = (uint32_t)((uint64_t)mod % 625u);
    return true;
}

/* Lock-free SPSC RX ring (ISR producer, CIS worker task consumer). */
static LLCP_DRAM c3_cis_llcp_rx_msg_t g_rx_ring[C3_CIS_LLCP_RX_RING_CAP];
static LLCP_DRAM volatile uint32_t g_rx_head;
static LLCP_DRAM volatile uint32_t g_rx_tail;
static LLCP_DRAM c3_cis_llcp_rx_notify_isr_t g_rx_notify_isr;
static LLCP_DRAM c3_cis_llcp_stats_t g_llcp_stats;

static bool LLCP_IRAM rx_ring_push_isr(uint8_t link_id,
                                       uint16_t conn_event_count,
                                       const uint8_t *pdu,
                                       uint8_t len)
{
    uint32_t head = g_rx_head;
    if ((head - g_rx_tail) >= C3_CIS_LLCP_RX_RING_CAP ||
        len == 0u || len > C3_CIS_LLCP_RX_MAX_PDU || !pdu) {
        ++g_llcp_stats.rx_dropped;
        return false;
    }
    c3_cis_llcp_rx_msg_t *slot = &g_rx_ring[head % C3_CIS_LLCP_RX_RING_CAP];
    slot->link_id = link_id;
    slot->length = len;
    slot->conn_event_count = conn_event_count;
    for (unsigned i = 0u; i < len; ++i) {
        slot->pdu[i] = pdu[i];
    }
    __asm__ volatile("" ::: "memory");
    g_rx_head = head + 1u;
    ++g_llcp_stats.rx_intercepted;
    if (g_rx_notify_isr) {
        g_rx_notify_isr();
    }
    return true;
}

bool c3_cis_llcp_central_pop_rx(c3_cis_llcp_rx_msg_t *out)
{
    if (!out || g_rx_head == g_rx_tail) {
        return false;
    }
    *out = g_rx_ring[g_rx_tail % C3_CIS_LLCP_RX_RING_CAP];
    __asm__ volatile("" ::: "memory");
    g_rx_tail = g_rx_tail + 1u;
    return true;
}

bool c3_cis_llcp_central_test_push_rx(uint8_t link_id,
                                      uint16_t conn_event_count,
                                      const uint8_t *pdu,
                                      uint8_t len)
{
    return rx_ring_push_isr(link_id, conn_event_count, pdu, len);
}

void c3_cis_llcp_central_get_stats(c3_cis_llcp_stats_t *out)
{
    if (out) {
        *out = g_llcp_stats;
    }
}

#if defined(ESP_PLATFORM) && defined(__riscv)

/* Exact ROM struct lld_con_tx_elt layout verified in r_lld_con_tx_prog_new_packet (0x4001a99c):
 *   +0: next (uint32_t)
 *   +4: buf_ptr (uint16_t EM offset)
 *   +6: length (uint8_t) */
typedef struct {
    uint32_t next;
    uint16_t buf_ptr;
    uint8_t length;
    uint8_t in_use;
} llcp_tx_elt_t;

static LLCP_DRAM llcp_tx_elt_t g_tx_elts[LLCP_TX_SLOTS];
static LLCP_DRAM uint8_t g_le_feats_buf[8];
static LLCP_DRAM uintptr_t g_orig_le_feats_get;
static LLCP_DRAM uintptr_t g_orig_rx_llcp_check;
static LLCP_DRAM uintptr_t g_orig_llcp_tx_free;

static inline void *LLCP_IRAM llcp_em_map(uint16_t em_off)
{
    typedef void *(*emi_map_fn_t)(uint16_t);
    return ((emi_map_fn_t)r_plf_funcs_p[188u / 4u])(em_off);
}

/* Hook for IP+0x4e4 (r_llm_le_features_get_hack): advertise LE bit 28 (CIS Central). */
static const uint8_t *hook_llm_le_features_get(void)
{
    typedef const uint8_t *(*feats_fn_t)(void);
    const uint8_t *base = ((feats_fn_t)g_orig_le_feats_get)();
    if (!base) {
        return base;
    }
    for (unsigned i = 0u; i < 8u; ++i) {
        g_le_feats_buf[i] = base[i];
    }
    g_le_feats_buf[3] |= 0x10u; /* Bit 28: Connected Isochronous Stream - Central */
    return g_le_feats_buf;
}

/* Hook for IP+0x394 (r_lld_con_rx_llcp_check): intercept LLID=3 CIS opcodes 0x1F..0x22
 * plus CIS-targeted LL_REJECT_EXT_IND (0x11) and LL_UNKNOWN_RSP (0x07). */
static uint8_t LLCP_IRAM hook_lld_con_rx_llcp_check(uint8_t link_id,
                                                    uint8_t *con_par,
                                                    uint8_t llid,
                                                    uint8_t rxlen)
{
    if (llid == 3u && rxlen >= 1u && rxlen <= C3_CIS_LLCP_RX_MAX_PDU &&
        con_par && p_lld_env && r_plf_funcs_p) {
        uint8_t cursor = p_lld_env[216u];
        if (cursor < 10u) {
            const volatile uint16_t *rxd =
                (const volatile uint16_t *)((uintptr_t)llcp_em_map(0x1000u) + 20u * cursor);
            uint16_t buf_ptr = rxd[9]; /* RXDESC+18: RXDATAPTR */
            if (buf_ptr != 0u) {
                const volatile uint8_t *pdu = (const volatile uint8_t *)llcp_em_map(buf_ptr);
                uint8_t tmp[C3_CIS_LLCP_RX_MAX_PDU];
                tmp[0] = pdu[0];
                if (rxlen >= 2u) tmp[1] = pdu[1];
                if (c3_cis_llcp_is_cis_rx_pdu(tmp, rxlen)) {
                    for (unsigned i = 2u; i < rxlen; ++i) {
                        tmp[i] = pdu[i];
                    }
                    uint16_t evt_cnt = (uint16_t)con_par[124] | ((uint16_t)con_par[125] << 8);
                    (void)rx_ring_push_isr(link_id, evt_cnt, tmp, rxlen);
                    /* Return 1: r_lld_con_rx (0x4001a37c) keeps RXDESC+18 intact so
                     * r_lld_rxdesc_free() releases the EM RX buffer automatically. */
                    return 1u;
                }
            }
        }
    }
    typedef uint8_t (*rx_llcp_fn_t)(uint8_t, uint8_t *, uint8_t, uint8_t);
    return ((rx_llcp_fn_t)g_orig_rx_llcp_check)(link_id, con_par, llid, rxlen);
}

/* Hook for IP+0x0f8 (r_ble_util_buf_llcp_tx_free): release injected 0x9C00+ ACL TX EM buffers. */
static void LLCP_IRAM hook_llcp_tx_buf_release(uint16_t buf_ptr)
{
    for (unsigned i = 0u; i < LLCP_TX_SLOTS; ++i) {
        if (g_tx_elts[i].in_use && g_tx_elts[i].buf_ptr == buf_ptr) {
            g_tx_elts[i].in_use = 0u;
            g_tx_elts[i].buf_ptr = 0u;
            ++g_llcp_stats.tx_freed;
            typedef void (*acl_free_fn_t)(uint16_t);
            uintptr_t fn = xPortInIsrContext()
                               ? r_ip_funcs_p[IP_OFF_ACL_TX_FREE_ISR]
                               : r_ip_funcs_p[IP_OFF_ACL_TX_FREE];
            ((acl_free_fn_t)fn)(buf_ptr);
            return;
        }
    }
    typedef void (*llcp_free_fn_t)(uint16_t);
    ((llcp_free_fn_t)g_orig_llcp_tx_free)(buf_ptr);
}

bool c3_cis_llcp_central_install(c3_cis_llcp_rx_notify_isr_t rx_notify_isr)
{
    if (g_llcp_stats.installed) {
        g_rx_notify_isr = rx_notify_isr;
        return true;
    }
    if (!r_ip_funcs_p || !esp_ptr_in_dram(r_ip_funcs_p)) {
        return false;
    }
    /* Guard pinned ECO3 ROM trampoline addresses against pre-ECO3 ESP32-C3 silicon. */
    if (efuse_hal_chip_revision() < 3u) {
        return false;
    }
    /* Pin baseline ROM trampoline addresses before patching. */
    if (r_ip_funcs_p[IP_OFF_LLCP_TX_FREE] != PINNED_LLCP_TX_FREE_ADDR ||
        r_ip_funcs_p[IP_OFF_LLD_CON_LLCP_TX] != PINNED_LLCP_TX_ADDR ||
        r_ip_funcs_p[IP_OFF_LLD_CON_RX_LLCP] != PINNED_RX_LLCP_ADDR ||
        r_ip_funcs_p[IP_OFF_LLM_LE_FEATS_GET] == 0u) {
        return false;
    }

    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    memset(g_tx_elts, 0, sizeof(g_tx_elts));
    memset(&g_llcp_stats, 0, sizeof(g_llcp_stats));
    g_rx_head = 0u;
    g_rx_tail = 0u;
    g_rx_notify_isr = rx_notify_isr;

    g_orig_le_feats_get = r_ip_funcs_p[IP_OFF_LLM_LE_FEATS_GET];
    g_orig_rx_llcp_check = r_ip_funcs_p[IP_OFF_LLD_CON_RX_LLCP];
    g_orig_llcp_tx_free = r_ip_funcs_p[IP_OFF_LLCP_TX_FREE];

    r_ip_funcs_p[IP_OFF_LLM_LE_FEATS_GET] = (uintptr_t)hook_llm_le_features_get;
    r_ip_funcs_p[IP_OFF_LLD_CON_RX_LLCP] = (uintptr_t)hook_lld_con_rx_llcp_check;
    r_ip_funcs_p[IP_OFF_LLCP_TX_FREE] = (uintptr_t)hook_llcp_tx_buf_release;
    g_llcp_stats.installed = true;
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return true;
}

bool c3_cis_llcp_central_uninstall(void)
{
    if (!g_llcp_stats.installed) {
        return true;
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    for (unsigned i = 0u; i < LLCP_TX_SLOTS; ++i) {
        if (g_tx_elts[i].in_use) {
            RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
            return false; /* Keep IP+0x0f8 hook armed while an injected ACL buf is in flight. */
        }
    }
    r_ip_funcs_p[IP_OFF_LLM_LE_FEATS_GET] = g_orig_le_feats_get;
    r_ip_funcs_p[IP_OFF_LLD_CON_RX_LLCP] = g_orig_rx_llcp_check;
    r_ip_funcs_p[IP_OFF_LLCP_TX_FREE] = g_orig_llcp_tx_free;
    g_rx_notify_isr = NULL;
    g_llcp_stats.installed = false;
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return true;
}

bool c3_cis_llcp_central_is_installed(void)
{
    return g_llcp_stats.installed;
}

bool c3_cis_llcp_central_tx(uint8_t link_id, const uint8_t *pdu, uint8_t len)
{
    if (!g_llcp_stats.installed || link_id >= 10u || !pdu || len == 0u || len > 251u) {
        return false;
    }
    /* Guard against ROM r_lld_con_llcp_tx (0x4001c206) ASSERT_ERR if con_par+36
     * already holds a pending stock LLCP TX element. */
    uintptr_t env = lld_con_env[link_id];
    if (!env || !esp_ptr_in_dram((const void *)env) ||
        *(const volatile uint32_t *)(env + 36u) != 0u) {
        return false;
    }
    llcp_tx_elt_t *slot = NULL;
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    for (unsigned i = 0u; i < LLCP_TX_SLOTS; ++i) {
        if (!g_tx_elts[i].in_use) {
            slot = &g_tx_elts[i];
            slot->in_use = 1u;
            slot->buf_ptr = 0u;
            break;
        }
    }
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    if (!slot) {
        ++g_llcp_stats.tx_alloc_fail;
        return false;
    }

    typedef uint16_t (*acl_alloc_fn_t)(uint16_t);
    uint16_t em_buf = ((acl_alloc_fn_t)r_ip_funcs_p[IP_OFF_ACL_TX_ALLOC])(255u);
    if (!em_buf) {
        slot->in_use = 0u;
        ++g_llcp_stats.tx_alloc_fail;
        return false;
    }
    uint8_t *em_ptr = (uint8_t *)llcp_em_map(em_buf);
    if (!em_ptr) {
        typedef void (*acl_free_fn_t)(uint16_t);
        ((acl_free_fn_t)r_ip_funcs_p[IP_OFF_ACL_TX_FREE])(em_buf);
        slot->in_use = 0u;
        ++g_llcp_stats.tx_alloc_fail;
        return false;
    }
    memcpy(em_ptr, pdu, len);
    slot->next = 0u;
    slot->buf_ptr = em_buf;
    slot->length = len;

    typedef uint8_t (*llcp_tx_fn_t)(uint8_t, void *);
    uint8_t rc = ((llcp_tx_fn_t)r_ip_funcs_p[IP_OFF_LLD_CON_LLCP_TX])(link_id, slot);
    if (rc != 0u) {
        slot->in_use = 0u;
        slot->buf_ptr = 0u;
        typedef void (*acl_free_fn_t)(uint16_t);
        ((acl_free_fn_t)r_ip_funcs_p[IP_OFF_ACL_TX_FREE])(em_buf);
        return false;
    }
    ++g_llcp_stats.tx_submitted;
    return true;
}

bool c3_cis_llcp_central_read_acl_anchor(uint8_t link_id,
                                         c3_cis_llcp_acl_anchor_t *out)
{
    if (!out || link_id >= 10u) {
        return false;
    }
    uintptr_t env = lld_con_env[link_id];
    if (!env || !esp_ptr_in_dram((const void *)env) ||
        !esp_ptr_in_dram((const void *)(env + 141u))) {
        return false;
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    const volatile uint8_t *p = (const volatile uint8_t *)env;
    uint32_t anchor_hs = *(const volatile uint32_t *)(p + 4u) & LLCP_HS_MASK;
    uint32_t anchor_fine = *(const volatile uint32_t *)(p + 8u);
    uint32_t last_hs = *(const volatile uint32_t *)(p + 72u) & LLCP_HS_MASK;
    uint32_t itvl_hs = *(const volatile uint32_t *)(p + 100u);
    uint16_t evt_cnt = *(const volatile uint16_t *)(p + 124u);
    uint16_t flags = *(const volatile uint16_t *)(p + 132u);
    uint8_t eff_tx_octets = p[140]; /* Verified at r_lld_con_tx_prog_new_packet 0x4001ab72 */
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);

    if (anchor_fine >= 625u || itvl_hs == 0u) {
        return false;
    }
    *out = (c3_cis_llcp_acl_anchor_t){
        .anchor_hs = anchor_hs,
        .anchor_fine_hus = anchor_fine,
        .last_anchor_hs = last_hs,
        .interval_hs = itvl_hs,
        .event_counter = evt_cnt,
        .flags = flags,
        .eff_max_tx_octets = eff_tx_octets,
        .tx_encrypted = (flags & 0x0040u) != 0u,
        .rx_encrypted = (flags & 0x0020u) != 0u,
    };
    return true;
}

#else

bool c3_cis_llcp_central_install(c3_cis_llcp_rx_notify_isr_t rx_notify_isr)
{
    g_rx_notify_isr = rx_notify_isr;
    g_rx_head = 0u;
    g_rx_tail = 0u;
    memset(&g_llcp_stats, 0, sizeof(g_llcp_stats));
    g_llcp_stats.installed = true;
    return true;
}

bool c3_cis_llcp_central_uninstall(void)
{
    g_rx_notify_isr = NULL;
    g_llcp_stats.installed = false;
    return true;
}

bool c3_cis_llcp_central_is_installed(void)
{
    return g_llcp_stats.installed;
}

bool c3_cis_llcp_central_tx(uint8_t link_id, const uint8_t *pdu, uint8_t len)
{
    (void)link_id;
    if (!g_llcp_stats.installed || !pdu || len == 0u || len > 251u) {
        return false;
    }
    ++g_llcp_stats.tx_submitted;
    ++g_llcp_stats.tx_freed;
    return true;
}

bool c3_cis_llcp_central_read_acl_anchor(uint8_t link_id,
                                         c3_cis_llcp_acl_anchor_t *out)
{
    (void)link_id;
    (void)out;
    return false;
}

#endif
