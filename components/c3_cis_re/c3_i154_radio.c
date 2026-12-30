#include "c3_i154_radio.h"
#include "esp_ieee802154.h"

#include <string.h>

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "sdkconfig.h"
#include "c3_rt_sched.h"
#include "c3_rx_deadline.h"
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_bt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"

#define R_IRAM IRAM_ATTR
#define R_DRAM DRAM_ATTR

extern uintptr_t *r_ip_funcs_p;
extern uintptr_t *r_plf_funcs_p;
extern uint8_t *p_lld_env;

/* Official weak callbacks resolved when no cb_list is registered. */
#else
#define R_IRAM
#define R_DRAM
#endif

#define I154_HS_MASK         0x0fffffffu
#define I154_TOKEN_BASE      0x515400u
#define I154_DEFAULT_ACT_ID  7u
#define I154_DEFAULT_PRIO    250u
#define I154_TX_ABORT_MARGIN 100u

typedef struct {
    uint8_t valid;
    uint8_t len;
    int8_t rssi;
    uint16_t rxstat;
    uint64_t timestamp_us;
    uint8_t data[C3_I154_RX_RAW_MAX_BYTES];
} i154_raw_rx_t;

static R_DRAM c3_i154_mac_t s_mac;
static R_DRAM esp_ieee802154_event_cb_list_t s_cb_list;
static R_DRAM bool s_cb_list_valid;
static R_DRAM volatile esp_ieee802154_state_t s_state = ESP_IEEE802154_RADIO_DISABLE;
static R_DRAM c3_i154_radio_stats_t s_stats;

static R_DRAM i154_raw_rx_t s_rx_ring[C3_I154_RX_RAW_RING_CAP];
static R_DRAM volatile uint32_t s_rx_head;
static R_DRAM volatile uint32_t s_rx_tail;

c3_i154_mac_t *c3_i154_radio_mac(void)
{
    return &s_mac;
}

esp_ieee802154_state_t R_IRAM c3_i154_radio_get_state(void)
{
    return s_state;
}

void c3_i154_radio_get_stats(c3_i154_radio_stats_t *out)
{
    if (out) *out = s_stats;
}

esp_err_t c3_i154_radio_set_cb_list(const esp_ieee802154_event_cb_list_t *cb_list, bool valid)
{
    if (s_state != ESP_IEEE802154_RADIO_DISABLE) {
        return ESP_FAIL;
    }
    if (valid && cb_list) {
        s_cb_list = *cb_list;
        s_cb_list_valid = true;
    } else {
        memset(&s_cb_list, 0, sizeof(s_cb_list));
        s_cb_list_valid = false;
    }
    return ESP_OK;
}

uint8_t R_IRAM c3_i154_radio_txpwr_dbm_to_idx(int8_t dbm)
{
    /* Verified 9-entry ROM fallback table: [-12, -9, -6, -3, 0, +3, +6, +9, +12] dBm. */
    static const R_DRAM int8_t tbl[9] = {-12, -9, -6, -3, 0, 3, 6, 9, 12};
    uint8_t best = 4u; /* 0 dBm */
    int best_diff = 127;
    for (uint8_t i = 0u; i < 9u; ++i) {
        int d = (int)dbm - (int)tbl[i];
        if (d < 0) d = -d;
        if (d < best_diff) {
            best_diff = d;
            best = i;
        }
    }
    return best;
}

static inline void R_IRAM dispatch_rx_done(uint8_t *frame, esp_ieee802154_frame_info_t *info)
{
    if (s_cb_list_valid && s_cb_list.rx_done_cb) {
        s_cb_list.rx_done_cb(frame, info);
    } else {
        esp_ieee802154_receive_done(frame, info);
    }
}

static inline void R_IRAM dispatch_tx_done(const uint8_t *frame,
                                           const uint8_t *ack,
                                           esp_ieee802154_frame_info_t *ack_info)
{
    if (s_cb_list_valid && s_cb_list.tx_done_cb) {
        s_cb_list.tx_done_cb(frame, ack, ack_info);
    } else {
        esp_ieee802154_transmit_done(frame, ack, ack_info);
    }
}

static inline void R_IRAM dispatch_tx_failed(const uint8_t *frame,
                                             esp_ieee802154_tx_error_t err)
{
    if (s_cb_list_valid && s_cb_list.tx_failed_cb) {
        s_cb_list.tx_failed_cb(frame, err);
    } else {
        esp_ieee802154_transmit_failed(frame, err);
    }
}

unsigned c3_i154_radio_drain_rx(void)
{
    unsigned delivered = 0u;
    while (s_rx_tail != s_rx_head) {
        uint32_t idx = s_rx_tail & (C3_I154_RX_RAW_RING_CAP - 1u);
        i154_raw_rx_t *raw = &s_rx_ring[idx];
        uint8_t decoded[128];
        c3_i154_rx_meta_t meta;
        bool ok = c3_i154_phy_decode_ble_rx(raw->data, raw->len, s_mac.polarity,
                                            raw->rssi, decoded, &meta);
        uint64_t ts = raw->timestamp_us;
        int8_t rssi = raw->rssi;
        raw->valid = 0u;
        __asm__ volatile("" ::: "memory");
        ++s_rx_tail;

        if (!ok) {
            ++s_stats.rx_crc_err;
            continue;
        }
        ++s_stats.rx_decoded_ok;
        s_mac.recent_rssi = rssi;
        s_mac.recent_lqi = meta.lqi;

        bool pending = false;
        if (!c3_i154_mac_filter_frame(&s_mac, decoded, &pending)) {
            ++s_stats.rx_filter_drop;
            continue;
        }

        uint8_t *slot = c3_i154_mac_rx_alloc(&s_mac);
        if (!slot) {
            ++s_stats.rx_pool_full;
            continue;
        }
        memcpy(slot, decoded, (size_t)meta.psdu_len + 1u);
        esp_ieee802154_frame_info_t info = {
            .pending = pending,
            .process = true,
            .channel = s_mac.channel,
            .rssi = rssi,
            .lqi = meta.lqi,
            .timestamp = ts,
            .mpf_index = ESP_IEEE802154_MULTIPAN_MAX,
        };
        dispatch_rx_done(slot, &info);
        ++delivered;
    }
    return delivered;
}

esp_err_t c3_i154_radio_receive_handle_done(const uint8_t *frame)
{
    return c3_i154_mac_rx_release(&s_mac, frame) ? ESP_OK : ESP_FAIL;
}

esp_err_t c3_i154_radio_energy_detect(uint32_t duration)
{
    (void)duration;
    /* Fail closed until BT-BB CCA / 0x60031360 trigger lifecycle is qualified on silicon. */
    return ESP_ERR_NOT_SUPPORTED;
}

#if defined(ESP_PLATFORM) && defined(__riscv)

static R_DRAM uint32_t s_node[9];
static R_DRAM uint32_t s_prog_desc[8];
static R_DRAM uint32_t s_active_token;
static R_DRAM uint8_t s_act_id = I154_DEFAULT_ACT_ID;
static R_DRAM bool s_sched_owned;
static R_DRAM uint8_t s_rx_active_channel;
static R_DRAM uint8_t *s_em_ft_base;
static R_DRAM bool s_em_ft_patched;
static R_DRAM uint8_t s_em_ft_patch_idx;
static R_DRAM volatile bool s_op_tx;
static R_DRAM volatile bool s_op_rx;
static R_DRAM volatile bool s_op_in_flight;
static R_DRAM volatile bool s_op_done;
static R_DRAM volatile bool s_op_canceled;
static R_DRAM volatile bool s_op_stop_req;
static R_DRAM volatile uint32_t s_op_status;
static R_DRAM uint16_t s_tx_em_buf;
static R_DRAM bool s_tx_em_is_adv;
static R_DRAM uint16_t s_tx_len;
static R_DRAM const uint8_t *s_tx_user_frame;
static R_DRAM uint8_t s_tx_encoded[C3_I154_PHY_MAX_TX_BYTES];
static R_DRAM gptimer_handle_t s_abort_timer;
static R_DRAM TaskHandle_t s_rx_task;
static R_DRAM volatile bool s_rx_task_stop;

static inline uintptr_t R_IRAM em_map(uint16_t offset)
{
    uintptr_t fn = r_plf_funcs_p[0xbcu / 4u];
    register uintptr_t a0 __asm__("a0") = (uintptr_t)offset;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0;
}

static inline void R_IRAM rwip_time_read(uint32_t *coarse, uint32_t *fine)
{
    register uint32_t a0 __asm__("a0");
    register uint32_t a1 __asm__("a1");
    __asm__ volatile("call r_rwip_time_get" : "=r"(a0), "=r"(a1)
                     : : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
                         "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    *coarse = a0;
    *fine = a1;
}

static uint16_t alloc_acl_tx_buf(uint16_t len)
{
    uintptr_t fn = r_ip_funcs_p[0xc4u / 4u];
    register uintptr_t a0 __asm__("a0") = len;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return (uint16_t)a0;
}

static void free_acl_tx_buf(uint16_t buf)
{
    if (!buf) return;
    uintptr_t fn = r_ip_funcs_p[0xccu / 4u];
    register uintptr_t a0 __asm__("a0") = buf;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
}

static uint16_t alloc_adv_tx_buf(uint16_t len)
{
    uintptr_t fn = r_ip_funcs_p[0xd4u / 4u];
    register uintptr_t a0 __asm__("a0") = len;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return (uint16_t)a0;
}

static void free_adv_tx_buf(uint16_t buf)
{
    if (!buf) return;
    uintptr_t fn = r_ip_funcs_p[0xd8u / 4u];
    register uintptr_t a0 __asm__("a0") = buf;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
}

static uint8_t R_IRAM rxdesc_check(uint8_t act_id)
{
    uintptr_t fn = r_ip_funcs_p[0x2a4u / 4u];
    register uintptr_t a0 __asm__("a0") = act_id;
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%1)" : "+r"(a0) : "r"(f)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return (uint8_t)a0;
}

static void R_IRAM i154_rxdesc_release(void)
{
    uintptr_t fn = r_ip_funcs_p[0x2a8u / 4u];
    register uintptr_t f __asm__("t0") = fn;
    __asm__ volatile("jalr ra, 0(%0)" : : "r"(f)
                     : "ra", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t1", "t2", "t3", "t4", "t5", "t6", "memory");
}

static inline void R_IRAM i154_hygiene_clear_hw(void)
{
    *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RFTESTCNTL = 0u;
    *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL &= ~C3_I154_WHIT_DSB_BIT;
    if (s_em_ft_patched && s_em_ft_base) {
        s_em_ft_base[s_em_ft_patch_idx] = (uint8_t)(s_em_ft_patch_idx * 2u);
        s_em_ft_patched = false;
    }
}

static void R_IRAM i154_on_end_hygiene(void)
{
    i154_hygiene_clear_hw();
    ++s_stats.hygiene_clears;
}

static bool R_IRAM i154_abort_timer_cb(gptimer_handle_t timer,
                                       const gptimer_alarm_event_data_t *edata,
                                       void *user_ctx)
{
    (void)timer;
    (void)edata;
    (void)user_ctx;
    /* Keep s_abort_timer continuously running while enabled; auto_reload_on_alarm=false
     * already makes each alarm one-shot. Calling gptimer_stop() here breaks 2nd+ TX. */
    if (s_op_in_flight) {
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_RFTEST_ABORT_BIT;
        ++s_stats.tx_aborts;
    }
    return false;
}

static void R_IRAM i154_capture_rx_descs(void)
{
    /* Live C3 v0.4 Gate A confirmed FORMAT=29 stamps RXDESC act_id=0 (chk0=1, chk7=0). */
    while (rxdesc_check(0u)) {
        uint8_t cursor = p_lld_env ? p_lld_env[216] : 0u;
        if (cursor < C3_I154_RXDESC_COUNT) {
            const uint16_t *d = (const uint16_t *)em_map(
                (uint16_t)(C3_I154_RXDESC_EM_BASE + cursor * C3_I154_RXDESC_STRIDE));
            if (d) {
                uint16_t rxstat = d[1];
                uint16_t rxph = d[2];
                uint8_t rxlen = (uint8_t)((rxph >> 8) & 0xffu);
                int8_t rssi = (int8_t)(d[3] & 0xffu);
                uint16_t dataptr = d[9];
                uint32_t head = s_rx_head;
                if (dataptr && rxlen > 0u &&
                    (head - s_rx_tail) < C3_I154_RX_RAW_RING_CAP) {
                    const uint8_t *payload = (const uint8_t *)em_map(dataptr);
                    if (payload) {
                        i154_raw_rx_t *slot = &s_rx_ring[head & (C3_I154_RX_RAW_RING_CAP - 1u)];
                        slot->rxstat = rxstat;
                        slot->rssi = rssi;
                        slot->len = rxlen;
                        uint32_t c = 0u, f = 0u;
                        rwip_time_read(&c, &f);
                        slot->timestamp_us = ((uint64_t)c * 625u + f) / 2u;
                        /* Copy unconditionally even when CRC_ERR (d[1] & 0x0008) is set. */
                        memcpy(slot->data, payload, rxlen);
                        slot->valid = 1u;
                        __asm__ volatile("" ::: "memory");
                        s_rx_head = head + 1u;
                        ++s_stats.rx_raw_captured;
                    }
                } else {
                    ++s_stats.rx_raw_dropped;
                }
            }
        }
        i154_rxdesc_release();
    }
}

static void R_IRAM i154_frame_cbk(uint32_t coarse, uint32_t token, uint32_t status)
{
    (void)coarse;
    if (token != s_active_token) {
        return;
    }
    if (status == 2u) {
        /* RXINT: drain completed RX descriptors (including CRC_ERR) without stopping. */
        if (s_op_rx) {
            i154_capture_rx_descs();
            if (s_rx_task) {
                BaseType_t woken = pdFALSE;
                vTaskNotifyGiveFromISR(s_rx_task, &woken);
                if (woken) portYIELD_FROM_ISR();
            }
        }
        return;
    }
    if (s_abort_timer) {
        (void)gptimer_set_alarm_action(s_abort_timer, NULL);
    }
    if (s_op_tx) {
        const uint16_t *cs = (const uint16_t *)em_map(
            (uint16_t)(C3_I154_CS_EM_BASE + s_act_id * C3_I154_CS_STRIDE));
        s_stats.last_cs68 = cs ? cs[34] : 0u;
        s_stats.last_rftest_tx_stat = *(volatile const uint32_t *)(uintptr_t)C3_I154_MMIO_RFTESTTXSTAT;
    }
    i154_hygiene_clear_hw();
    s_op_status = status;
    s_op_in_flight = false;
    __asm__ volatile("" ::: "memory");
    s_op_done = true;
    (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
}

static void R_IRAM i154_evt_start_cbk(uintptr_t elt)
{
    if (elt != (uintptr_t)s_node) {
        return;
    }
    if (s_op_stop_req) {
        (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
        s_op_canceled = true;
        __asm__ volatile("" ::: "memory");
        s_op_done = true;
        return;
    }
    uint8_t ble_chnl = 0u, linear_k = 0u, em_ft_val = 0u;
    if (!c3_i154_channel_to_ble_rf(s_mac.channel, &ble_chnl, &linear_k, &em_ft_val)) {
        (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
        s_op_canceled = true;
        __asm__ volatile("" ::: "memory");
        s_op_done = true;
        return;
    }
    if ((em_ft_val & 1u) != 0u) {
        if (!s_em_ft_base) {
            (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
            s_op_canceled = true;
            __asm__ volatile("" ::: "memory");
            s_op_done = true;
            return;
        }
        if (s_em_ft_patched && s_em_ft_patch_idx != linear_k) {
            s_em_ft_base[s_em_ft_patch_idx] = (uint8_t)(s_em_ft_patch_idx * 2u);
        }
        s_em_ft_base[linear_k] = em_ft_val;
        s_em_ft_patch_idx = linear_k;
        s_em_ft_patched = true;
    } else if (s_em_ft_patched && s_em_ft_base) {
        s_em_ft_base[s_em_ft_patch_idx] = (uint8_t)(s_em_ft_patch_idx * 2u);
        s_em_ft_patched = false;
    }

    uint16_t *cs = (uint16_t *)em_map(
        (uint16_t)(C3_I154_CS_EM_BASE + s_act_id * C3_I154_CS_STRIDE));
    if (!cs) {
        (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
        s_op_canceled = true;
        __asm__ volatile("" ::: "memory");
        s_op_done = true;
        return;
    }
    memset(cs, 0, C3_I154_CS_STRIDE);

    if (s_op_tx) {
        uint16_t td_off = (uint16_t)(C3_I154_TXDESC_EM_BASE +
                                     s_act_id * C3_I154_TXDESC_PER_ACT * C3_I154_TXDESC_STRIDE);
        uint16_t *td = (uint16_t *)em_map(td_off);
        uint8_t *buf = (uint8_t *)em_map(s_tx_em_buf);
        if (!td || !buf) {
            (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
            s_op_canceled = true;
            __asm__ volatile("" ::: "memory");
            s_op_done = true;
            return;
        }
        memcpy(buf, s_tx_encoded, s_tx_len);
        memset(td, 0, C3_I154_TXDESC_STRIDE);
        td[0] = 0u;
        td[1] = (uint16_t)((s_tx_len & 0xffu) << 8) | 0x02u;
        td[2] = s_tx_em_buf;

        uint8_t pwr_idx = c3_i154_radio_txpwr_dbm_to_idx(s_mac.txpower_table[s_mac.channel - 11u]);
        /* C3 v0.4 silicon proved FORMAT=28 (TXTEST) always emits hardware DTM
         * patterns (never EM[TXDATAPTR]); FORMAT=2 transmits arbitrary EM payloads
         * and auto-terminates cleanly without RFTEST_ABORT. */
        cs[0] = C3_I154_FORMAT_CONN_MST;
        cs[2] = 0x0005u; /* 2M PHY TX+RX */
        cs[6] = 0x4129u;
        cs[7] = 0x7176u;
        cs[8] = 0x5555u;
        cs[9] = 0x0055u;
        cs[11] = (uint16_t)(ble_chnl & 0x3fu);
        cs[12] = pwr_idx;
        cs[13] = 0x0010u; /* short RX window */
        cs[14] = td_off;

        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_WHIT_DSB_BIT;
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RFTESTCNTL = 0u;
    } else if (s_op_rx) {
        uint32_t aa = 0u;
        c3_i154_phy_aa_params(s_mac.polarity, &aa, NULL, NULL, NULL);
        cs[0] = C3_I154_FORMAT_RXTEST;
        cs[2] = 0x1004u; /* 2M PHY RX */
        cs[6] = (uint16_t)(aa & 0xffffu);
        cs[7] = (uint16_t)(aa >> 16);
        cs[8] = 0x5555u;
        cs[9] = 0x0055u;
        cs[11] = (uint16_t)(ble_chnl & 0x3fu);
        cs[13] = 0x8026u;
        cs[20] = 255u;
        cs[21] = 0u;

        /* Mode A packetized RX must keep INFINITERX=0 (0x08000000); C3 v0.4 silicon
         * halts descriptor capture after 1 packet when INFINITERX=1 (0x88000000). */
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_WHIT_DSB_BIT;
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RFTESTCNTL =
            C3_I154_RFTEST_RXPKTCNTEN;
    }

    s_active_token = (s_active_token < I154_TOKEN_BASE) ? I154_TOKEN_BASE : (s_active_token + 1u);
    memset(s_prog_desc, 0, sizeof(s_prog_desc));
    s_prog_desc[0] = (uint32_t)(uintptr_t)i154_frame_cbk;
    s_prog_desc[1] = s_node[1];
    s_prog_desc[2] = s_node[2];
    s_prog_desc[3] = s_node[4];
    s_prog_desc[4] = s_active_token;
    uint8_t *pb = (uint8_t *)s_prog_desc;
    pb[20] = 5u;
    pb[23] = 15u;
    pb[24] = s_act_id;
    pb[26] = 1u;

    s_op_in_flight = true;
    __asm__ volatile("" ::: "memory");
    if (!c3_rt_sched_prog_push(s_prog_desc)) {
        s_op_in_flight = false;
        i154_hygiene_clear_hw();
        (void)c3_rt_sched_remove((uintptr_t)s_node, 1u);
        s_op_canceled = true;
        __asm__ volatile("" ::: "memory");
        s_op_done = true;
        return;
    }

    if (s_op_tx && s_abort_timer) {
        uint32_t now_c = 0u, now_f = 0u, delay_us = 0u;
        uint64_t count = 0u;
        uint32_t budget_us = (11u + (uint32_t)s_tx_len) * 4u + I154_TX_ABORT_MARGIN;
        rwip_time_read(&now_c, &now_f);
        if (c3_rx_deadline_delay_us(now_c, now_f, s_node[1], s_node[2], budget_us, &delay_us) &&
            gptimer_get_raw_count(s_abort_timer, &count) == ESP_OK) {
            gptimer_alarm_config_t acfg = {
                .alarm_count = count + delay_us,
                .reload_count = 0u,
                .flags.auto_reload_on_alarm = false,
            };
            (void)gptimer_set_alarm_action(s_abort_timer, &acfg);
        } else {
            *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_RFTEST_ABORT_BIT;
            ++s_stats.tx_aborts;
        }
    }
}

static void R_IRAM i154_evt_canceled_cbk(uintptr_t elt)
{
    if (elt != (uintptr_t)s_node) {
        return;
    }
    i154_on_end_hygiene();
    s_op_in_flight = false;
    s_op_canceled = true;
    __asm__ volatile("" ::: "memory");
    s_op_done = true;
}

static bool R_IRAM i154_is_node(uintptr_t node, uint32_t start_cb, uint32_t cancel_cb)
{
    return node == (uintptr_t)s_node &&
           start_cb == (uint32_t)(uintptr_t)i154_evt_start_cbk &&
           cancel_cb == (uint32_t)(uintptr_t)i154_evt_canceled_cbk;
}

static bool R_IRAM i154_verify_frame(uint32_t cb, uint32_t token)
{
    return cb == (uint32_t)(uintptr_t)i154_frame_cbk && token == s_active_token;
}

static bool R_IRAM i154_prepared_program(uintptr_t node, const void *descriptor)
{
    return node == (uintptr_t)s_node && descriptor == (const void *)s_prog_desc;
}

static void i154_rx_worker(void *arg)
{
    (void)arg;
    while (!s_rx_task_stop) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
        (void)c3_i154_radio_drain_rx();
    }
    s_rx_task = NULL;
    vTaskDelete(NULL);
}

static void stop_rx_if_running(void)
{
    if (!s_op_rx) return;
    s_op_stop_req = true;
    __asm__ volatile("" ::: "memory");
    if (!s_op_in_flight && !s_op_done) {
        uint32_t rc = c3_rt_sched_remove((uintptr_t)s_node, 0u);
        __asm__ volatile("" ::: "memory");
        /* rt_arb_remove also returns 0 if s_node just moved into ARB_CURR. */
        if (rc == 0u && !s_op_in_flight) {
            s_op_done = true;
        }
    }
    if (!s_op_done) {
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_RFTEST_ABORT_BIT;
        for (unsigned i = 0u; i < 20u && !s_op_done; ++i) {
            vTaskDelay(1);
        }
        __asm__ volatile("" ::: "memory");
        if (!s_op_done) {
            (void)c3_rt_sched_remove((uintptr_t)s_node, 0u);
        }
    }
    i154_hygiene_clear_hw();
    s_op_stop_req = false;
    s_op_rx = false;
    s_op_in_flight = false;
    s_rx_active_channel = 0u;
}

esp_err_t c3_i154_radio_enable(void)
{
    if (s_state != ESP_IEEE802154_RADIO_DISABLE) {
        return ESP_OK;
    }
    c3_i154_mac_init(&s_mac);
    memset(&s_stats, 0, sizeof(s_stats));
    s_rx_head = 0u;
    s_rx_tail = 0u;
    s_rx_active_channel = 0u;
    s_em_ft_base = (uint8_t *)em_map(C3_I154_EM_FT_BASE);
    s_em_ft_patched = false;
    s_em_ft_patch_idx = 0u;
    s_op_stop_req = false;

    gptimer_config_t tcfg = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000u,
    };
    if (gptimer_new_timer(&tcfg, &s_abort_timer) != ESP_OK) {
        s_abort_timer = NULL;
        return ESP_FAIL;
    }
    gptimer_event_callbacks_t cbs = {.on_alarm = i154_abort_timer_cb};
    if (gptimer_register_event_callbacks(s_abort_timer, &cbs, NULL) != ESP_OK ||
        gptimer_enable(s_abort_timer) != ESP_OK ||
        gptimer_start(s_abort_timer) != ESP_OK) {
        (void)gptimer_del_timer(s_abort_timer);
        s_abort_timer = NULL;
        return ESP_FAIL;
    }

    if (!c3_rt_sched_state()->active) {
        if (!c3_rt_sched_activate(NULL, NULL)) {
            (void)gptimer_disable(s_abort_timer);
            (void)gptimer_del_timer(s_abort_timer);
            s_abort_timer = NULL;
            return ESP_FAIL;
        }
        s_sched_owned = true;
    }

    c3_rt_i154_hooks_t hooks = {
        .is_node = i154_is_node,
        .verify_frame = i154_verify_frame,
        .prepared_program = i154_prepared_program,
        .on_end_hygiene = i154_on_end_hygiene,
    };
    c3_rt_sched_set_i154_hooks(&hooks);

    s_rx_task_stop = false;
    if (xTaskCreate(i154_rx_worker, "c3_i154_rx", 3072u, NULL,
                    configMAX_PRIORITIES - 4, &s_rx_task) != pdPASS) {
        s_rx_task = NULL;
        c3_rt_sched_set_i154_hooks(NULL);
        if (s_sched_owned) {
            (void)c3_rt_sched_retire(NULL);
            s_sched_owned = false;
        }
        (void)gptimer_disable(s_abort_timer);
        (void)gptimer_del_timer(s_abort_timer);
        s_abort_timer = NULL;
        return ESP_FAIL;
    }

    s_state = ESP_IEEE802154_RADIO_IDLE;
    return ESP_OK;
}

esp_err_t c3_i154_radio_disable(void)
{
    if (s_state == ESP_IEEE802154_RADIO_DISABLE) {
        return ESP_OK;
    }
    stop_rx_if_running();
    if (s_op_in_flight) {
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_RFTEST_ABORT_BIT;
        for (unsigned i = 0u; i < 20u && s_op_in_flight; ++i) {
            vTaskDelay(1);
        }
    }
    i154_hygiene_clear_hw();
    s_rx_active_channel = 0u;

    if (s_rx_task) {
        s_rx_task_stop = true;
        xTaskNotifyGive(s_rx_task);
        for (unsigned i = 0u; i < 50u && s_rx_task; ++i) {
            vTaskDelay(1);
        }
    }

    c3_rt_sched_set_i154_hooks(NULL);
    if (s_sched_owned) {
        (void)c3_rt_sched_retire(NULL);
        s_sched_owned = false;
    }

    if (s_abort_timer) {
        (void)gptimer_stop(s_abort_timer);
        (void)gptimer_disable(s_abort_timer);
        (void)gptimer_del_timer(s_abort_timer);
        s_abort_timer = NULL;
    }

    s_state = ESP_IEEE802154_RADIO_DISABLE;
    return ESP_OK;
}

esp_err_t c3_i154_radio_sleep(void)
{
    if (s_state == ESP_IEEE802154_RADIO_DISABLE) {
        return ESP_FAIL;
    }
    stop_rx_if_running();
    s_state = ESP_IEEE802154_RADIO_SLEEP;
    return ESP_OK;
}

esp_err_t c3_i154_radio_set_channel(uint8_t channel)
{
    if (channel < 11u || channel > 26u) {
        return ESP_ERR_INVALID_ARG;
    }
    s_mac.channel = channel;
    if (s_state == ESP_IEEE802154_RADIO_RECEIVE && s_op_rx && s_rx_active_channel != channel) {
        stop_rx_if_running();
        return c3_i154_radio_receive();
    }
    return ESP_OK;
}

esp_err_t c3_i154_radio_receive(void)
{
    if (s_state == ESP_IEEE802154_RADIO_DISABLE ||
        s_state == ESP_IEEE802154_RADIO_TRANSMIT) {
        return ESP_FAIL;
    }
    if (c3_i154_channel_to_ble_chnl(s_mac.channel) < 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (s_op_rx) {
        if (s_rx_active_channel == s_mac.channel) {
            s_state = ESP_IEEE802154_RADIO_RECEIVE;
            return ESP_OK;
        }
        stop_rx_if_running();
    }

    uint32_t now_c = 0u, now_f = 0u;
    rwip_time_read(&now_c, &now_f);
    memset(s_node, 0, sizeof(s_node));
    s_node[1] = (now_c + 8u) & I154_HS_MASK;
    s_node[2] = 0u;
    s_node[4] = 16000u; /* 8 ms nominal reservation; continuous until abort */
    *(uint16_t *)(&s_node[5]) = 0x0000u;
    ((uint8_t *)s_node)[22] = I154_DEFAULT_PRIO;
    s_node[6] = (uint32_t)(uintptr_t)i154_evt_start_cbk;
    s_node[8] = (uint32_t)(uintptr_t)i154_evt_canceled_cbk;

    s_op_tx = false;
    s_op_rx = true;
    s_op_done = false;
    s_op_canceled = false;
    s_op_stop_req = false;
    s_rx_active_channel = s_mac.channel;
    s_state = ESP_IEEE802154_RADIO_RECEIVE;
    __asm__ volatile("" ::: "memory");

    if (c3_rt_sched_insert((uintptr_t)s_node) != 0u) {
        s_op_rx = false;
        s_rx_active_channel = 0u;
        s_state = ESP_IEEE802154_RADIO_IDLE;
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t c3_i154_radio_transmit(const uint8_t *frame, bool cca)
{
    if (!frame) return ESP_ERR_INVALID_ARG;
    if (s_state == ESP_IEEE802154_RADIO_DISABLE ||
        s_state == ESP_IEEE802154_RADIO_TRANSMIT) {
        return ESP_FAIL;
    }
    if (cca) {
        /* CCA trigger lifecycle not yet silicon-qualified. */
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (c3_i154_channel_to_ble_chnl(s_mac.channel) < 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    size_t enc_len = 0u;
    if (!c3_i154_phy_encode_tx(frame, s_mac.polarity, s_tx_encoded,
                               sizeof(s_tx_encoded), &enc_len)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (enc_len > 255u) {
        /* Single-shot FORMAT=2 EM TX ceiling is 255 B (25 B max 802.15.4 PSDU). */
        return ESP_ERR_NOT_SUPPORTED;
    }

    stop_rx_if_running();

    s_tx_em_buf = alloc_acl_tx_buf(255u);
    s_tx_em_is_adv = false;
    if (!s_tx_em_buf) {
        return ESP_ERR_NO_MEM;
    }

    s_tx_len = (uint16_t)enc_len;
    s_tx_user_frame = frame;

    uint32_t now_c = 0u, now_f = 0u;
    rwip_time_read(&now_c, &now_f);
    uint32_t dur_hus = (11u + (uint32_t)enc_len) * 8u + 400u;
    if (dur_hus < 1250u) dur_hus = 1250u;

    memset(s_node, 0, sizeof(s_node));
    s_node[1] = (now_c + 8u) & I154_HS_MASK;
    s_node[2] = 0u;
    s_node[4] = dur_hus;
    *(uint16_t *)(&s_node[5]) = 0x0000u;
    ((uint8_t *)s_node)[22] = I154_DEFAULT_PRIO;
    s_node[6] = (uint32_t)(uintptr_t)i154_evt_start_cbk;
    s_node[8] = (uint32_t)(uintptr_t)i154_evt_canceled_cbk;

    s_op_tx = true;
    s_op_rx = false;
    s_op_done = false;
    s_op_canceled = false;
    s_op_stop_req = false;
    s_state = ESP_IEEE802154_RADIO_TRANSMIT;
    __asm__ volatile("" ::: "memory");

    if (c3_rt_sched_insert((uintptr_t)s_node) != 0u) {
        if (s_tx_em_is_adv) free_adv_tx_buf(s_tx_em_buf);
        else free_acl_tx_buf(s_tx_em_buf);
        s_tx_em_buf = 0u;
        s_op_tx = false;
        s_state = ESP_IEEE802154_RADIO_IDLE;
        return ESP_FAIL;
    }

    bool timed_out = true;
    for (unsigned i = 0u; i < 40u; ++i) {
        if (s_op_done) {
            __asm__ volatile("" ::: "memory");
            timed_out = false;
            break;
        }
        vTaskDelay(1);
    }
    if (timed_out) {
        if (s_abort_timer) {
            (void)gptimer_set_alarm_action(s_abort_timer, NULL);
        }
        *(volatile uint32_t *)(uintptr_t)C3_I154_MMIO_RWBLECNTL |= C3_I154_RFTEST_ABORT_BIT;
        vTaskDelay(pdMS_TO_TICKS(2));
        (void)c3_rt_sched_remove((uintptr_t)s_node, 0u);
    }
    i154_hygiene_clear_hw();
    if (s_tx_em_is_adv) free_adv_tx_buf(s_tx_em_buf);
    else free_acl_tx_buf(s_tx_em_buf);
    s_tx_em_buf = 0u;
    s_op_tx = false;
    s_op_in_flight = false;

    bool ok = !timed_out && !s_op_canceled && s_op_status != 4u;
    s_state = ESP_IEEE802154_RADIO_IDLE;
    if (ok) {
        ++s_stats.tx_ok;
        dispatch_tx_done(s_tx_user_frame, NULL, NULL);
    } else {
        ++s_stats.tx_fail;
        dispatch_tx_failed(s_tx_user_frame, ESP_IEEE802154_TX_ERR_ABORT);
    }
    if (s_mac.rx_when_idle && s_state == ESP_IEEE802154_RADIO_IDLE) {
        (void)c3_i154_radio_receive();
    }
    return ESP_OK;
}

#else /* Host stub build */

esp_err_t c3_i154_radio_enable(void)
{
    c3_i154_mac_init(&s_mac);
    s_state = ESP_IEEE802154_RADIO_IDLE;
    return ESP_OK;
}

esp_err_t c3_i154_radio_disable(void)
{
    s_state = ESP_IEEE802154_RADIO_DISABLE;
    return ESP_OK;
}

esp_err_t c3_i154_radio_sleep(void)
{
    if (s_state == ESP_IEEE802154_RADIO_DISABLE) return ESP_FAIL;
    s_state = ESP_IEEE802154_RADIO_SLEEP;
    return ESP_OK;
}

esp_err_t c3_i154_radio_set_channel(uint8_t channel)
{
    if (channel < 11u || channel > 26u) return ESP_ERR_INVALID_ARG;
    if (c3_i154_channel_to_ble_chnl(channel) < 0) return ESP_ERR_NOT_SUPPORTED;
    s_mac.channel = channel;
    return ESP_OK;
}

esp_err_t c3_i154_radio_receive(void)
{
    if (s_state == ESP_IEEE802154_RADIO_DISABLE) return ESP_FAIL;
    s_state = ESP_IEEE802154_RADIO_RECEIVE;
    return ESP_OK;
}

esp_err_t c3_i154_radio_transmit(const uint8_t *frame, bool cca)
{
    (void)cca;
    if (!frame) return ESP_ERR_INVALID_ARG;
    if (s_state == ESP_IEEE802154_RADIO_DISABLE) return ESP_FAIL;
    dispatch_tx_done(frame, NULL, NULL);
    return ESP_OK;
}

#endif
