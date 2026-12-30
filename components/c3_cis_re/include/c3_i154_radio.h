#pragma once

#include "c3_i154_mac.h"
#include "c3_i154_phy.h"
#include "esp_err.h"
#include "esp_ieee802154_types.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ESP32-C3 ECO3 IEEE 802.15.4 radio backend over RW-BLE 2M PHY (FORMAT=28/29)
 * scheduled by the V3 flat real-time scheduler (c3_rt_sched.c).
 *
 * Strict runtime discipline:
 *   - Plain C, fixed static pools/rings, zero heap allocation.
 *   - Zero logging in controller callbacks or ISRs.
 *   - Unconditional RWBLECNTL[14] (WHIT_DSB=0) and RFTESTCNTL=0 hygiene
 *     on event end, skip, abort, and disable.
 */

#define C3_I154_MMIO_RWBLECNTL          0x60031000u
#define C3_I154_WHIT_DSB_BIT            (1u << 14)
#define C3_I154_RFTEST_ABORT_BIT        (1u << 26)
#define C3_I154_MMIO_RFTESTCNTL         0x600310d0u
#define C3_I154_MMIO_RFTESTTXSTAT       0x600310d4u
#define C3_I154_MMIO_RFTESTRXSTAT       0x600310d8u
#define C3_I154_RFTEST_TXPKTCNTEN       (1u << 11)
#define C3_I154_RFTEST_TXLENGTHSRC      (1u << 14)
#define C3_I154_RFTEST_INFINITETX       (1u << 15)
#define C3_I154_RFTEST_RXPKTCNTEN       (1u << 27)
#define C3_I154_RFTEST_INFINITERX       (1u << 31)

#define C3_I154_FORMAT_CONN_MST         2u
#define C3_I154_FORMAT_TXTEST           28u
#define C3_I154_FORMAT_RXTEST           29u

#define C3_I154_EM_FT_BASE              0x0100u
#define C3_I154_CS_EM_BASE              0x0400u
#define C3_I154_CS_STRIDE               90u
#define C3_I154_TXDESC_EM_BASE          0x1400u
#define C3_I154_TXDESC_PER_ACT          9u
#define C3_I154_TXDESC_STRIDE           14u
#define C3_I154_RXDESC_EM_BASE          0x1000u
#define C3_I154_RXDESC_STRIDE           20u
#define C3_I154_RXDESC_COUNT            10u

#define C3_I154_RX_RAW_RING_CAP         4u
#define C3_I154_RX_RAW_MAX_BYTES        256u

typedef struct {
    uint32_t tx_ok;
    uint32_t tx_fail;
    uint32_t tx_aborts;
    uint32_t rx_raw_captured;
    uint32_t rx_raw_dropped;
    uint32_t rx_decoded_ok;
    uint32_t rx_crc_err;
    uint32_t rx_filter_drop;
    uint32_t rx_pool_full;
    uint32_t hygiene_clears;
    uint32_t last_cs68;
    uint32_t last_rftest_tx_stat;
} c3_i154_radio_stats_t;

/* Access shared software MAC/PIB state. */
c3_i154_mac_t *c3_i154_radio_mac(void);

/* Callback list registration (used by c3_i154_api.c). */
esp_err_t c3_i154_radio_set_cb_list(const esp_ieee802154_event_cb_list_t *cb_list, bool valid);

/* Lifecycle & radio state transitions. */
esp_err_t c3_i154_radio_enable(void);
esp_err_t c3_i154_radio_disable(void);
esp_ieee802154_state_t c3_i154_radio_get_state(void);
esp_err_t c3_i154_radio_sleep(void);
esp_err_t c3_i154_radio_set_channel(uint8_t channel);
esp_err_t c3_i154_radio_receive(void);
esp_err_t c3_i154_radio_transmit(const uint8_t *frame, bool cca);
esp_err_t c3_i154_radio_energy_detect(uint32_t duration);
esp_err_t c3_i154_radio_receive_handle_done(const uint8_t *frame);

/* Drain any captured raw RX frames (called from internal worker task). */
unsigned c3_i154_radio_drain_rx(void);

/* Diagnostics & TX power mapping helper. */
uint8_t c3_i154_radio_txpwr_dbm_to_idx(int8_t dbm);
void c3_i154_radio_get_stats(c3_i154_radio_stats_t *out);

#ifdef __cplusplus
}
#endif
