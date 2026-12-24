#pragma once

#include "c3_i154_phy.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure-C IEEE 802.15.4 software MAC state, PIB, address filter,
 * pending source-match table, and fixed static RX frame pool.
 *
 * Strictly zero heap allocation and zero logging.
 */

#define C3_I154_RX_POOL_SLOTS       8u
#define C3_I154_RX_POOL_SLOT_BYTES  128u
#define C3_I154_PENDING_SHORT_MAX   16u
#define C3_I154_PENDING_EXT_MAX     16u

#define C3_I154_DEFAULT_CHANNEL     20u
#define C3_I154_DEFAULT_TXPWR_DBM   0
#define C3_I154_DEFAULT_ACK_TIMEOUT 1728u
#define C3_I154_DEFAULT_CCA_THRESH  (-75)

typedef struct {
    uint8_t channel;
    int8_t txpower_table[16]; /* index 0 = ch 11 .. index 15 = ch 26 */
    bool promiscuous;
    uint16_t panid;
    uint16_t short_addr;
    uint8_t ext_addr[8];
    bool coordinator;
    uint32_t ack_timeout_us;
    bool rx_when_idle;
    uint8_t cca_mode;         /* mirrors esp_ieee802154_cca_mode_t */
    int8_t cca_threshold_dbm;
    uint8_t pending_mode;     /* mirrors esp_ieee802154_pending_mode_t */
    int8_t recent_rssi;
    uint8_t recent_lqi;
    c3_i154_polarity_t polarity;

    /* Fixed source-match pending tables. */
    uint16_t pending_short[C3_I154_PENDING_SHORT_MAX];
    uint8_t pending_short_used[C3_I154_PENDING_SHORT_MAX];
    uint8_t pending_ext[C3_I154_PENDING_EXT_MAX][8];
    uint8_t pending_ext_used[C3_I154_PENDING_EXT_MAX];

    /* Fixed RX frame pool enforcing receive_handle_done() ownership. */
    uint8_t rx_pool[C3_I154_RX_POOL_SLOTS][C3_I154_RX_POOL_SLOT_BYTES];
    uint32_t rx_in_use; /* atomic bitmask for 8 slots */
} c3_i154_mac_t;

void c3_i154_mac_init(c3_i154_mac_t *mac);

/* Pending address table helpers (0=OK, -1=INVALID, -2=NO_MEM, -3=NOT_FOUND). */
int c3_i154_mac_add_pending(c3_i154_mac_t *mac, const uint8_t *addr, bool is_short);
int c3_i154_mac_clear_pending(c3_i154_mac_t *mac, const uint8_t *addr, bool is_short);
void c3_i154_mac_reset_pending(c3_i154_mac_t *mac, bool is_short);
bool c3_i154_mac_match_pending_short(const c3_i154_mac_t *mac, uint16_t addr);
bool c3_i154_mac_match_pending_ext(const c3_i154_mac_t *mac, const uint8_t addr[8]);

/* Fixed RX buffer pool ownership. */
uint8_t *c3_i154_mac_rx_alloc(c3_i154_mac_t *mac);
bool c3_i154_mac_rx_release(c3_i154_mac_t *mac, const uint8_t *frame);
unsigned c3_i154_mac_rx_in_use_count(const c3_i154_mac_t *mac);

/*
 * Software IEEE 802.15.4 frame filter.
 *   frame[0] = psdu_len (including 2-byte FCS).
 *   frame[1..] = MHR + payload.
 * Returns true if the frame should be delivered to the upper layer.
 * Sets *out_pending if the source address matches the pending table.
 */
bool c3_i154_mac_filter_frame(const c3_i154_mac_t *mac,
                              const uint8_t *frame,
                              bool *out_pending);

#ifdef __cplusplus
}
#endif
