#pragma once

#include "c3_bis_channel.h"
#include "c3_cis_crypto.h"
#include "c3_cis_llcp_central.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * ESP32-C3 ECO3 BLE 5.2+ CIS Central RF Driver (Stage 1 PoC: FORMAT=2 Master).
 *
 * Implements:
 *   - Pure-C BLE 5.2+ CIS Central ARQ / SN / NESN / NPI / CIE / FT state machine
 *     + CSA#2 subevent channel hopping (Vol 6 Part B §4.5.8.3.6 & §4.5.13.4).
 *   - Unencrypted and encrypted CIS data plane (CRYPT_EN=0 + task-context HW-AES
 *     CCM via c3_cis_crypto, 52.5 us @ 120B).
 *   - Full LLCP Central handshake (LL_CIS_REQ -> LL_CIS_RSP -> LL_CIS_IND ->
 *     ESTABLISHED -> LL_CIS_TERMINATE_IND) via c3_cis_llcp_central 4-hook shim.
 *   - Official ESP-IDF esp_ble_iso_cig_* / esp_ble_iso_chan_* wiring through
 *     c3_native_iso_cig_rf_ops_t.
 *   - Strict RW-BLE 5.0 silicon discipline: MAXEVTIME=1, RXDESC error bit filter
 *     (0x001f incl. RXCRCERR 0x0008 before ARQ/CCM; RXLLIDERR/RXSNERR ignored),
 *     scoped RWBLECNTL[18:19] (NESN_DSB|SN_DSB) & WHIT_DSB=0, static pools only.
 */

#define C3_CIS_CENTRAL_MAX_CIS            2u
#define C3_CIS_CENTRAL_MAX_NSE            4u
#define C3_CIS_CENTRAL_MAX_WIRE           251u
#define C3_CIS_CENTRAL_RX_RING_CAP        8u
#define C3_CIS_CENTRAL_TX_COMP_CAP        8u
#define C3_CIS_CENTRAL_DEFAULT_SUB_US     1600u /* >= 1500 us Central rearm floor */
#define C3_CIS_CENTRAL_CS_WORDS           45u
#define C3_CIS_CENTRAL_TXDESC_WORDS       7u

#define C3_CIS_CENTRAL_RXDESC_ERR_MASK    0x001fu /* SYNC|TIME|LEN|CRC(0x08)|MIC; ignore LLID/SN */
#define C3_CIS_CENTRAL_LLID_UNFRAMED_END  0x00u
#define C3_CIS_CENTRAL_LLID_UNFRAMED_CONT 0x01u
#define C3_CIS_CENTRAL_LLID_FRAMED        0x02u

typedef enum {
    C3_CIS_LINK_IDLE = 0,
    C3_CIS_LINK_WAIT_RSP = 1,
    C3_CIS_LINK_IND_SENT = 2,
    C3_CIS_LINK_ESTABLISHED = 3,
    C3_CIS_LINK_TERMINATING = 4,
} c3_cis_link_phase_t;

typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint8_t acl_link_id;
    uint8_t act_id;                /* Dedicated CS slot leased via c3_activity_guard */
    uint8_t phy;                   /* 1 = 2M (target), 0 = 1M */
    uint8_t tx_pwr_idx;
    uint8_t nse;                   /* 1..4 */
    uint8_t bn_c_to_p;             /* 0..1 (Stage 1 unframed BN<=1) */
    uint8_t bn_p_to_c;             /* 0..1 */
    uint8_t ft_c_to_p;             /* >= 1 */
    uint8_t ft_p_to_c;             /* >= 1 */
    uint8_t max_pdu_c_to_p;        /* 0..247 plaintext (or 251 unenc) */
    uint8_t max_pdu_p_to_c;        /* 0..247 */
    uint16_t iso_interval;         /* 1.25 ms units (10 ms = 8) */
    uint32_t sub_interval_us;      /* >= 1500 us when nse > 1 */
    uint32_t cis_offset_us;
    uint32_t access_address;
    uint32_t crc_init;             /* Inherited from parent ACL connection */
    uint8_t chmap[5];
    bool encrypted;
    uint8_t sk_msb[16];
    uint8_t iv_acl_le[8];
    uint16_t em_tx_buf;
    uint32_t first_anchor_hs;
    uint32_t first_anchor_fine_hus;
    uint16_t supervision_events;   /* Miss threshold before disconnect (default 100) */
} c3_cis_central_cfg_t;

typedef struct {
    uint32_t coarse_hs;
    uint32_t fine_hus;
    uint32_t dur_hus;
    uint8_t channel;
    uint8_t header_byte0;
    uint8_t wire_len;
    uint8_t subevent_idx;
    bool is_null_pdu;
    bool local_cie;
    uint8_t tx_sn;
    uint8_t rx_nesn;
    uint16_t cs_image[C3_CIS_CENTRAL_CS_WORDS];
    uint16_t txdesc_image[C3_CIS_CENTRAL_TXDESC_WORDS];
} c3_cis_subevent_tx_t;

typedef struct {
    uint64_t payload_count;
    uint32_t anchor_ts_us;
    uint16_t seq_num;
    uint8_t header_byte0;
    uint8_t wire_len;
    uint8_t wire[C3_CIS_CENTRAL_MAX_WIRE];
} c3_cis_rx_raw_t;

typedef struct {
    uint16_t seq_num;
    uint32_t anchor_ts_us;
    uint32_t offset_us;
    bool flushed;
} c3_cis_tx_comp_t;

typedef struct {
    bool active;
    c3_cis_link_phase_t phase;
    c3_cis_central_cfg_t cfg;
    c3_cis_crypto_t crypto;

    /* Event timing & channel state. */
    uint32_t anchor_hs;
    uint32_t anchor_fine_hus;
    uint16_t cis_event_counter;
    uint8_t channels[C3_CIS_CENTRAL_MAX_NSE];

    /* Authoritative CIS ARQ state (owned by SW between subevents). */
    uint8_t tx_sn;
    uint8_t rx_nesn;
    uint64_t tx_payload_count;
    uint64_t rx_payload_count;

    /* Current event / SDU state. */
    uint8_t subevent_idx;
    uint8_t tx_acked_in_event;
    uint8_t rx_done_in_event;
    bool event_closed;
    bool peer_cie;
    bool any_rx_in_event;
    uint16_t supervision_miss;

    /* Pending C->P SDU (retained across retries / FT events until ACK or flush). */
    bool tx_pending;
    uint8_t tx_ft_age;
    uint16_t tx_seq_num;
    uint8_t tx_wire_len;
    uint8_t tx_wire[C3_CIS_CENTRAL_MAX_WIRE];
    uint16_t rx_seq_num;

    /* Lock-free rings (single ISR producer, single task consumer). */
    c3_cis_rx_raw_t rx_ring[C3_CIS_CENTRAL_RX_RING_CAP];
    volatile uint32_t rx_head;
    volatile uint32_t rx_tail;

    c3_cis_tx_comp_t tx_comp[C3_CIS_CENTRAL_TX_COMP_CAP];
    volatile uint32_t tx_comp_head;
    volatile uint32_t tx_comp_tail;

    /* Counters & telemetry. */
    uint32_t events_run;
    uint32_t subevents_tx;
    uint32_t subevents_skipped;
    uint32_t rx_valid_cnt;
    uint32_t rx_crc_err_cnt;
    uint32_t rx_dup_cnt;
    uint32_t rx_null_cnt;
    uint32_t tx_acked_cnt;
    uint32_t tx_flushed_cnt;
    uint32_t crypto_err_cnt;
    uint32_t fault;
} c3_cis_central_chan_t;

/* Pure-C CIS Central state machine (host-testable and used on ESP32-C3). */
bool c3_cis_central_chan_init(c3_cis_central_chan_t *ch,
                              const c3_cis_central_cfg_t *cfg);

void c3_cis_central_chan_reset(c3_cis_central_chan_t *ch);

/* Prepare a CIS event in task context: loads/pre-encrypts TX SDU if needed,
 * computes CSA#2 subevent channels, resets per-event counters. */
bool c3_cis_central_chan_begin_event(c3_cis_central_chan_t *ch,
                                     const uint8_t *sdu,
                                     uint8_t sdu_len,
                                     uint16_t seq_num,
                                     bool has_sdu);

/* Build next subevent's FORMAT=2 CS, TXDESC, and timing (IRAM-safe).
 * Returns false if event is closed or all NSE subevents are exhausted. */
bool c3_cis_central_chan_prepare_subevent(const c3_cis_central_chan_t *ch,
                                          c3_cis_subevent_tx_t *out);

/* Process completed subevent RX (IRAM-safe). Filters RXDESC error bits before ARQ. */
void c3_cis_central_chan_on_subevent_rx(c3_cis_central_chan_t *ch,
                                        bool tx_was_null,
                                        bool has_rx,
                                        uint16_t rx_status_word,
                                        uint16_t rx_header_word,
                                        const uint8_t *rx_payload,
                                        uint8_t rx_len);

/* Advance to next CIS event (handles FT flush, supervision count, anchor advance).
 * Returns false if supervision timeout tripped. */
bool c3_cis_central_chan_end_event(c3_cis_central_chan_t *ch);

bool c3_cis_central_chan_pop_rx(c3_cis_central_chan_t *ch,
                                c3_cis_rx_raw_t *out);

bool c3_cis_central_chan_pop_tx_comp(c3_cis_central_chan_t *ch,
                                     c3_cis_tx_comp_t *out);

/* ESP32-C3 runtime backend lifecycle wired to official esp_ble_iso_cig_* API. */
bool c3_cis_central_driver_register_cig_ops(void);
void c3_cis_central_driver_unregister_cig_ops(void);
void c3_cis_central_driver_poll(void);
bool c3_cis_central_driver_is_active(void);
bool c3_cis_central_driver_get_snapshot(uint8_t cis_idx,
                                        c3_cis_central_chan_t *out);
