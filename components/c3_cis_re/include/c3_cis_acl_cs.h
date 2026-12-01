#pragma once
#include "c3_bis_channel.h"
#include <stdbool.h>
#include <stdint.h>

/*
 * Experimental Method 1 (Hijacked ACL Peripheral/Central Control Structure)
 * for hardware-timed 150 us T_IFS CIS acknowledgments on ESP32-C3.
 *
 * Raw EM byte/word offsets verified against esp32c3_rev3_rom.elf:
 *   r_lld_con_start (0x4001b64a..0x4001c062)
 *   r_lld_con_evt_start_cbk (0x4001acb2..0x4001b172)
 *   r_lld_con_tx_prog_new_packet (0x4001a8e2..0x4001ab98)
 */

#define C3_CIS_CS_WORDS 45u
#define C3_CIS_CS_MAX_ACT 12u

#define C3_CIS_CS_FMT_MASTER 0x02u
#define C3_CIS_CS_FMT_SLAVE 0x03u

#define C3_CIS_CS_LINKCNTL_BASE 0x0800u
#define C3_CIS_CS_THRCORR_BASE 0x1100u

#define C3_CIS_CS_PHY_1M 0u
#define C3_CIS_CS_PHY_2M 1u

/* Selector 0x400 Control Structure halfword indices (byte_off / 2). */
#define C3_CIS_CS_W_CNTL 0u
#define C3_CIS_CS_W_LINKCNTL 1u
#define C3_CIS_CS_W_THRCORR 2u
#define C3_CIS_CS_W_SYNCWL 6u
#define C3_CIS_CS_W_SYNCWH 7u
#define C3_CIS_CS_W_CRCINIT0 8u
#define C3_CIS_CS_W_CRCINIT1 9u
#define C3_CIS_CS_W_HOPCNTL 11u
#define C3_CIS_CS_W_TXRXCNTL 12u
#define C3_CIS_CS_W_RXWINSZDEF 13u
#define C3_CIS_CS_W_ACLTXDESCPTR 14u
#define C3_CIS_CS_W_CHMAP0 17u
#define C3_CIS_CS_W_CHMAP1 18u
#define C3_CIS_CS_W_CHMAP2 19u
#define C3_CIS_CS_W_RXMAXBUF 20u
#define C3_CIS_CS_W_RXMAXTIME 21u
#define C3_CIS_CS_W_EVTCNT 40u

/* Selector 0x1400 TX descriptor table constants. */
#define C3_CIS_TXDESC_BASE_OFF 0x1400u
#define C3_CIS_TXDESC_STRIDE_BYTES 14u
#define C3_CIS_TXDESC_WORDS 7u
#define C3_CIS_TXDESC_PER_ACT 9u
#define C3_CIS_TXDESC_ACT_STRIDE 126u /* 9 * 14 */

/* TX descriptor halfword indices. */
#define C3_CIS_TXDESC_W_TXPTR 0u
#define C3_CIS_TXDESC_W_TXPHCE 1u
#define C3_CIS_TXDESC_W_TXDATAPTR 2u
#define C3_CIS_TXDESC_W_TXCOEX 5u

#define C3_CIS_TXPTR_DONE_BIT 0x8000u
#define C3_CIS_TXPTR_ADDR_MASK 0x7FFFu

/* CIS PDU TXPHCE bit patterns. */
#define C3_CIS_TXPHCE_NULL_NPI 0x0041u /* LLID=01, NPI=1 (bit6), Len=0 */
#define C3_CIS_TXPHCE_ZERO_DATA 0x0000u /* LLID=00, NPI=0, Len=0 */
#define C3_CIS_TXPHCE_CIE_BIT 0x0010u /* Maps onto ACL MD bit4 */

typedef enum {
    C3_CIS_ACK_MODE_NULL_NPI = 0,
    C3_CIS_ACK_MODE_ZERO_DATA = 1,
    C3_CIS_ACK_MODE_DATA_PDU = 2,
} c3_cis_ack_mode_t;

typedef struct {
    uint8_t act_id;
    uint8_t role_peripheral; /* 1 = Peripheral (SLAVE=0x03), 0 = Central (MASTER=0x02) */
    uint8_t tx_phy;          /* C3_CIS_CS_PHY_1M or C3_CIS_CS_PHY_2M */
    uint8_t rx_phy;
    uint8_t nse;
    uint8_t bn_c_to_p;
    uint8_t bn_p_to_c;
    uint8_t ft_c_to_p;
    uint8_t ft_p_to_c;
    uint16_t max_pdu_c_to_p;
    uint16_t max_pdu_p_to_c;
    uint32_t access_address;
    uint32_t crc_init;
    uint32_t rx_win_us;
    uint32_t sub_interval_us;
    uint8_t chmap[5];
    c3_cis_ack_mode_t ack_mode;
} c3_cis_acl_cs_config_t;

typedef enum {
    C3_CIS_ACT_NONE = 0,
    C3_CIS_ACT_NEXT_SUBEVENT,
    C3_CIS_ACT_EVENT_DONE,
    C3_CIS_ACT_FAULT,
} c3_cis_subevent_action_t;

typedef struct {
    bool tx_armed;
    bool tx_done_observed;
    bool tx_npi_preserved;
    bool rx_llid0_seen;
    uint16_t txphce_before;
    uint16_t txphce_after;
    uint16_t txptr_after;
    uint8_t rx_hdr0;
    uint8_t rx_len;
} c3_cis_acl_cs_probe_result_t;

typedef struct {
    c3_cis_acl_cs_config_t cfg;
    c3_bis_channel_t ch_state;
    uint16_t cs_image[C3_CIS_CS_WORDS];
    uint16_t tx_ring[2][C3_CIS_TXDESC_WORDS];
    uint16_t cis_event_counter;
    uint8_t subevent_idx;
    uint8_t current_channel;
    uint8_t active_tx_slot;
    uint8_t rx_in_event;
    uint8_t expected_rx_sn;
    uint8_t tx_sn;
    bool event_active;
    bool event_closed;
    uint32_t events_started;
    uint32_t subevents_armed;
    uint32_t rx_valid_pdus;
    uint32_t rx_llid0_pdus;
    uint32_t acks_armed;
    uint32_t acks_txdone;
    uint32_t acks_missed_txdone;
    uint32_t em_verify_failures;
} c3_cis_acl_cs_ctx_t;

uint16_t c3_cis_acl_cs_encode_rxwin(uint32_t rx_win_us);
uint16_t c3_cis_acl_cs_txdesc_em_offset(uint8_t act_id, uint8_t slot);
uint16_t c3_cis_acl_cs_build_txphce(c3_cis_ack_mode_t mode, uint8_t llid,
                                    uint8_t payload_len, bool cie);

bool c3_cis_acl_cs_init(c3_cis_acl_cs_ctx_t *ctx,
                        const c3_cis_acl_cs_config_t *cfg,
                        const uint16_t template_cs[C3_CIS_CS_WORDS]);

bool c3_cis_acl_cs_begin_event(c3_cis_acl_cs_ctx_t *ctx,
                               uint16_t cis_event_counter,
                               uint8_t *out_channel);

bool c3_cis_acl_cs_stage_tx_ack(c3_cis_acl_cs_ctx_t *ctx,
                                uint8_t llid,
                                uint8_t payload_len,
                                uint16_t data_em_ptr,
                                bool cie);

bool c3_cis_acl_cs_apply_em(c3_cis_acl_cs_ctx_t *ctx,
                            volatile uint16_t cs_mmio[C3_CIS_CS_WORDS],
                            volatile uint16_t tx_ring_mmio[2][C3_CIS_TXDESC_WORDS]);

c3_cis_subevent_action_t c3_cis_acl_cs_on_subevent_eof(
    c3_cis_acl_cs_ctx_t *ctx,
    bool rx_crc_ok,
    uint8_t rx_hdr0,
    uint8_t rx_len,
    const volatile uint16_t tx_ring_mmio[2][C3_CIS_TXDESC_WORDS],
    uint8_t *out_next_channel,
    c3_cis_acl_cs_probe_result_t *out_probe);
