#include "c3_cis_isoal_rx.h"

#include <string.h>

#define ISO_INTERVAL_UNIT_US 1250u
#define ISOAL_LLID_UNFRAMED_COMPLETE_END 0u
#define ISOAL_MAX_PDU_LENGTH 251u

static bool config_supported(const c3_cis_isoal_rx_config_t *config)
{
    uint32_t iso_interval_us;

    if (config->framed || config->bn_c_to_p != 1u ||
        config->iso_interval == 0u ||
        config->max_sdu_c_to_p == 0u ||
        config->max_pdu_c_to_p == 0u ||
        config->max_sdu_c_to_p > C3_CIS_ISOAL_RX_MAX_SDU ||
        config->max_pdu_c_to_p > C3_CIS_ISOAL_RX_MAX_SDU ||
        config->max_sdu_c_to_p > config->max_pdu_c_to_p) {
        return false;
    }

    iso_interval_us = (uint32_t)config->iso_interval * ISO_INTERVAL_UNIT_US;
    if (iso_interval_us != config->sdu_interval_c_to_p_us) {
        return false;
    }

    return true;
}

void c3_cis_isoal_rx_init(c3_cis_isoal_rx_t *rx)
{
    if (rx != NULL) {
        memset(rx, 0, sizeof(*rx));
    }
}

c3_cis_isoal_rx_result_t c3_cis_isoal_rx_process(
    c3_cis_isoal_rx_t *rx, const c3_cis_isoal_rx_config_t *config,
    bool data_pdu_present, uint8_t llid, const uint8_t *payload,
    size_t payload_length, uint64_t rx_event_timestamp,
    uint8_t *sdu_buffer, size_t sdu_capacity, c3_cis_isoal_rx_sdu_t *out)
{
    c3_cis_isoal_rx_result_t result = C3_CIS_ISOAL_RX_LOST;
    uint16_t sdu_length = 0u;
    bool valid = false;

    if (rx == NULL || config == NULL || out == NULL ||
        (sdu_capacity != 0u && sdu_buffer == NULL) ||
        (payload_length != 0u && payload == NULL)) {
        return C3_CIS_ISOAL_RX_BAD_ARGUMENT;
    }
    if (!config_supported(config)) {
        return C3_CIS_ISOAL_RX_UNSUPPORTED_CONFIG;
    }

    if (data_pdu_present &&
        (payload_length > ISOAL_MAX_PDU_LENGTH ||
         payload_length > config->max_pdu_c_to_p)) {
        result = C3_CIS_ISOAL_RX_TOO_LARGE;
    } else if (data_pdu_present) {
        if (llid == ISOAL_LLID_UNFRAMED_COMPLETE_END) {
            if (payload_length <= config->max_sdu_c_to_p) {
                sdu_length = (uint16_t)payload_length;
                valid = true;
            } else {
                result = C3_CIS_ISOAL_RX_TOO_LARGE;
            }
        } else {
            result = C3_CIS_ISOAL_RX_BAD_FORMAT;
        }
    }

    if (valid && sdu_length > sdu_capacity) {
        valid = false;
        result = C3_CIS_ISOAL_RX_TOO_LARGE;
    }

    memset(out, 0, sizeof(*out));
    out->packet_sequence_number = rx->next_sdu_sequence_number;
    out->rx_event_timestamp = rx_event_timestamp;
    out->valid = valid;
    if (valid) {
        if (sdu_length != 0u) {
            memcpy(sdu_buffer, payload, sdu_length);
        }
        out->sdu_length = sdu_length;
        rx->valid_sdus++;
        result = C3_CIS_ISOAL_RX_VALID;
    } else {
        rx->lost_sdus++;
    }
    rx->next_sdu_sequence_number++;
    return result;
}
