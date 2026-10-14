#ifndef C3_CIS_ISOAL_RX_H
#define C3_CIS_ISOAL_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define C3_CIS_ISOAL_RX_MAX_SDU 251u

typedef struct {
    bool framed;
    uint8_t bn_c_to_p;
    uint16_t iso_interval;
    uint32_t sdu_interval_c_to_p_us;
    uint16_t max_sdu_c_to_p;
    uint16_t max_pdu_c_to_p;
} c3_cis_isoal_rx_config_t;

typedef enum {
    C3_CIS_ISOAL_RX_VALID = 0,
    C3_CIS_ISOAL_RX_LOST,
    C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG,
    C3_CIS_ISOAL_RX_BAD_ARGUMENT,
    C3_CIS_ISOAL_RX_BAD_FORMAT,
    C3_CIS_ISOAL_RX_TOO_LARGE,
} c3_cis_isoal_rx_result_t;

typedef struct {
    uint16_t packet_sequence_number;
    uint16_t sdu_length;
    uint64_t rx_event_timestamp;
    bool valid;
} c3_cis_isoal_rx_sdu_t;

typedef struct {
    uint16_t next_sdu_sequence_number;
    uint32_t valid_sdus;
    uint32_t lost_sdus;
} c3_cis_isoal_rx_t;

void c3_cis_isoal_rx_init(c3_cis_isoal_rx_t *rx);

/*
 * Consume one expected SDU interval for the fixed BN=1 configuration.
 * `payload` is the CIS Data PDU payload after LL header/MIC removal; LLID is
 * already decoded. `rx_event_timestamp` remains opaque controller time.
 * The output bytes are copied into caller-owned fixed storage. Every call with
 * a supported config advances the ISOAL 16-bit SDU sequence, including losses.
 */
c3_cis_isoal_rx_result_t c3_cis_isoal_rx_process(
    c3_cis_isoal_rx_t *rx, const c3_cis_isoal_rx_config_t *config,
    bool data_pdu_present, uint8_t llid, const uint8_t *payload,
    size_t payload_length, uint64_t rx_event_timestamp,
    uint8_t *sdu_buffer, size_t sdu_capacity, c3_cis_isoal_rx_sdu_t *out);

#endif
