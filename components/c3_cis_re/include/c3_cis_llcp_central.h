#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * BLE 5.2+ CIS Central LLCP Wire Codecs & ESP32-C3 ECO3 Controller Shim.
 *
 * Anchored against pinned esp32c3_rev3_rom.elf + libbtdm_app.a:
 *   - IP+0x4e4 (r_llm_le_features_get_hack / 0x400013b0): advertises LE bit 28 (CIS Central).
 *   - IP+0x394 (0x40001110, r_lld_con_rx_llcp_check): intercepts full decrypted LLID=3
 *     CIS LLCP PDUs (0x1F..0x22) into a static SPSC ring and returns 1 so r_lld_con_rx
 *     frees the EM RX buffer cleanly without posting LLD_LLCP_RX_IND / LL_UNKNOWN_RSP.
 *   - IP+0x368 (0x400010dc, r_lld_con_llcp_tx): transmits arbitrary-length (incl. 36B
 *     LL_CIS_REQ) LLCP PDUs via 255B ACL TX EM buffers (IP+0x0c4) with automatic inline
 *     ACL encryption when TXCRYPT_EN is active.
 *   - IP+0x0f8 (0x40000b70, r_ble_util_buf_llcp_tx_free): redirects our injected ACL TX
 *     EM buffers to r_ble_util_buf_acl_tx_free[_in_isr] (IP+0x0cc / IP+0x0d0).
 *
 * Plain C, static rings/pools, zero heap allocation, zero logging in ISRs.
 */

#define C3_CIS_LLCP_OP_UNKNOWN_RSP    0x07u
#define C3_CIS_LLCP_OP_REJECT_EXT_IND 0x11u
#define C3_CIS_LLCP_OP_REQ            0x1fu
#define C3_CIS_LLCP_OP_RSP            0x20u
#define C3_CIS_LLCP_OP_IND            0x21u
#define C3_CIS_LLCP_OP_TERMINATE_IND  0x22u

#define C3_CIS_LLCP_REQ_LEN           36u
#define C3_CIS_LLCP_RSP_LEN           9u
#define C3_CIS_LLCP_IND_LEN           16u
#define C3_CIS_LLCP_TERMINATE_IND_LEN 4u

#define C3_CIS_LLCP_PHY_1M_BIT        0x01u
#define C3_CIS_LLCP_PHY_2M_BIT        0x02u

#define C3_CIS_LLCP_RX_MAX_PDU        48u
#define C3_CIS_LLCP_RX_RING_CAP       16u

typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint8_t phy_c_to_p;
    uint8_t phy_p_to_c;
    uint16_t max_sdu_c_to_p;
    uint16_t max_sdu_p_to_c;
    uint8_t framed;
    uint8_t framing_mode;
    uint32_t sdu_interval_c_to_p;
    uint32_t sdu_interval_p_to_c;
    uint16_t max_pdu_c_to_p;
    uint16_t max_pdu_p_to_c;
    uint8_t nse;
    uint32_t sub_interval_us;
    uint8_t bn_c_to_p;
    uint8_t bn_p_to_c;
    uint8_t ft_c_to_p;
    uint8_t ft_p_to_c;
    uint16_t iso_interval;
    uint32_t cis_offset_min_us;
    uint32_t cis_offset_max_us;
    uint16_t conn_event_count;
} c3_cis_llcp_req_t;

typedef struct {
    uint32_t cis_offset_min_us;
    uint32_t cis_offset_max_us;
    uint16_t conn_event_count;
} c3_cis_llcp_rsp_t;

typedef struct {
    uint32_t access_address;
    uint32_t cis_offset_us;
    uint32_t cig_sync_delay_us;
    uint32_t cis_sync_delay_us;
    uint16_t conn_event_count;
} c3_cis_llcp_ind_t;

typedef struct {
    uint8_t link_id;
    uint8_t length;
    uint16_t conn_event_count;
    uint8_t pdu[C3_CIS_LLCP_RX_MAX_PDU];
} c3_cis_llcp_rx_msg_t;

typedef struct {
    uint32_t anchor_hs;
    uint32_t anchor_fine_hus;
    uint32_t last_anchor_hs;
    uint32_t interval_hs;
    uint16_t event_counter;
    uint16_t flags;
    uint8_t eff_max_tx_octets; /* lld_con_env[link_id]+140 (must be >= 36 for LL_CIS_REQ) */
    bool tx_encrypted;
    bool rx_encrypted;
} c3_cis_llcp_acl_anchor_t;

typedef struct {
    bool installed;
    uint32_t rx_intercepted;
    uint32_t rx_dropped;
    uint32_t tx_submitted;
    uint32_t tx_freed;
    uint32_t tx_alloc_fail;
} c3_cis_llcp_stats_t;

typedef void (*c3_cis_llcp_rx_notify_isr_t)(void);

/* Pure-C wire codecs, RX intercept classifier & anchor math (host-testable). */
bool c3_cis_llcp_is_cis_rx_pdu(const uint8_t *pdu, uint8_t len);

bool c3_cis_llcp_encode_req(const c3_cis_llcp_req_t *req,
                            uint8_t out[C3_CIS_LLCP_REQ_LEN]);

bool c3_cis_llcp_decode_rsp(const uint8_t *pdu,
                            size_t len,
                            c3_cis_llcp_rsp_t *out);

bool c3_cis_llcp_encode_ind(const c3_cis_llcp_ind_t *ind,
                            uint8_t out[C3_CIS_LLCP_IND_LEN]);

bool c3_cis_llcp_encode_terminate_ind(uint8_t cig_id,
                                      uint8_t cis_id,
                                      uint8_t reason,
                                      uint8_t out[C3_CIS_LLCP_TERMINATE_IND_LEN]);

bool c3_cis_llcp_compute_cis_anchor(uint32_t acl_anchor_hs,
                                    uint32_t acl_anchor_fine_hus,
                                    uint16_t acl_evt_cnt,
                                    uint32_t acl_itvl_hs,
                                    uint16_t ref_evt_cnt,
                                    uint32_t cis_offset_us,
                                    uint32_t *out_hs,
                                    uint32_t *out_fine_hus);

/* ESP32-C3 controller LLCP shim lifecycle (host builds provide no-op / ring stubs). */
bool c3_cis_llcp_central_install(c3_cis_llcp_rx_notify_isr_t rx_notify_isr);
bool c3_cis_llcp_central_uninstall(void);
bool c3_cis_llcp_central_is_installed(void);
bool c3_cis_llcp_central_tx(uint8_t link_id, const uint8_t *pdu, uint8_t len);
bool c3_cis_llcp_central_pop_rx(c3_cis_llcp_rx_msg_t *out);
bool c3_cis_llcp_central_read_acl_anchor(uint8_t link_id,
                                         c3_cis_llcp_acl_anchor_t *out);
void c3_cis_llcp_central_get_stats(c3_cis_llcp_stats_t *out);

/* Host test helper: inject a synthetic RX LLCP PDU into the SPSC ring. */
bool c3_cis_llcp_central_test_push_rx(uint8_t link_id,
                                      uint16_t conn_event_count,
                                      const uint8_t *pdu,
                                      uint8_t len);
