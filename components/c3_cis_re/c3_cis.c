#include "c3_cis.h"

#include <string.h>

#define PHY_LE_2M_BIT (1u << 1)
#define SDU_INTERVAL_MIN_US 255u
#define SDU_INTERVAL_MAX_US 1048575u
#define CIS_OFFSET_MIN_US 500u
#define CIS_OFFSET_MAX_US 0x00ffffffu
#define SYNC_DELAY_MAX_US 0x00ffffffu
#define C3_CIS_SUPPORTED_SDU_INTERVAL_US 10000u
#define LL_CIS_REQ_CTR_DATA_LEN 35u
#define LL_CIS_IND_CTR_DATA_LEN 15u
#define LL_CIS_TERMINATE_IND_CTR_DATA_LEN 3u

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_le24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool one_supported_phy(uint8_t phy)
{
    return phy == PHY_LE_2M_BIT;
}

void c3_cis_state_reset(c3_cis_state_t *state)
{
    if (state != NULL) {
        memset(state, 0, sizeof(*state));
    }
}

c3_cis_result_t c3_cis_parse_request(const uint8_t *ctr_data, size_t length,
                                     c3_cis_req_params_t *out)
{
    c3_cis_req_params_t parsed;
    uint16_t max_sdu_c_to_p;
    uint16_t max_sdu_p_to_c;

    if (ctr_data == NULL || out == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (length != LL_CIS_REQ_CTR_DATA_LEN) {
        return C3_CIS_ERR_LENGTH;
    }

    memset(&parsed, 0, sizeof(parsed));
    parsed.cig_id = ctr_data[0];
    parsed.cis_id = ctr_data[1];
    parsed.phy_c_to_p = ctr_data[2];
    parsed.phy_p_to_c = ctr_data[3];

    max_sdu_c_to_p = read_le16(&ctr_data[4]);
    max_sdu_p_to_c = read_le16(&ctr_data[6]);
    if ((max_sdu_c_to_p & 0x3000u) != 0u ||
        (max_sdu_p_to_c & 0xf000u) != 0u) {
        return C3_CIS_ERR_UNSUPPORTED;
    }
    parsed.max_sdu_c_to_p = max_sdu_c_to_p & 0x0fffu;
    parsed.framing_mode = (uint8_t)((max_sdu_c_to_p >> 14) & 1u);
    parsed.framed = (uint8_t)((max_sdu_c_to_p >> 15) & 1u);
    parsed.max_sdu_p_to_c = max_sdu_p_to_c & 0x0fffu;
    parsed.sdu_interval_c_to_p = read_le24(&ctr_data[8]);
    parsed.sdu_interval_p_to_c = read_le24(&ctr_data[11]);
    parsed.max_pdu_c_to_p = read_le16(&ctr_data[14]);
    parsed.max_pdu_p_to_c = read_le16(&ctr_data[16]);
    parsed.nse = ctr_data[18];
    parsed.sub_interval_us = read_le24(&ctr_data[19]);
    parsed.bn_c_to_p = ctr_data[22] & 0x0fu;
    parsed.bn_p_to_c = (ctr_data[22] >> 4) & 0x0fu;
    parsed.ft_c_to_p = ctr_data[23];
    parsed.ft_p_to_c = ctr_data[24];
    parsed.iso_interval = read_le16(&ctr_data[25]);
    parsed.cis_offset_min_us = read_le24(&ctr_data[27]);
    parsed.cis_offset_max_us = read_le24(&ctr_data[30]);
    parsed.conn_event_count = read_le16(&ctr_data[33]);

    *out = parsed;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_validate_request(const c3_cis_req_params_t *request)
{
    if (request == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }

    if (!one_supported_phy(request->phy_c_to_p) ||
        !one_supported_phy(request->phy_p_to_c) ||
        request->framed != 0u ||
        request->framing_mode != 0u ||
        request->sdu_interval_c_to_p < SDU_INTERVAL_MIN_US ||
        request->sdu_interval_c_to_p > SDU_INTERVAL_MAX_US ||
        request->sdu_interval_c_to_p != C3_CIS_SUPPORTED_SDU_INTERVAL_US ||
        request->sdu_interval_p_to_c < SDU_INTERVAL_MIN_US ||
        request->sdu_interval_p_to_c > SDU_INTERVAL_MAX_US ||
        request->max_sdu_c_to_p == 0u ||
        request->max_sdu_c_to_p > C3_CIS_MAX_PDU_OCTETS ||
        request->max_sdu_p_to_c != 0u ||
        request->max_pdu_c_to_p == 0u ||
        request->max_pdu_c_to_p > C3_CIS_MAX_PDU_OCTETS ||
        request->max_pdu_p_to_c != 0u ||
        request->max_sdu_c_to_p > request->max_pdu_c_to_p ||
        request->nse != C3_CIS_SUPPORTED_NSE ||
        request->sub_interval_us != 0u ||
        request->bn_c_to_p != C3_CIS_SUPPORTED_BN_C_TO_P ||
        request->bn_p_to_c != 0u ||
        request->ft_c_to_p != C3_CIS_SUPPORTED_FT_C_TO_P ||
        request->ft_p_to_c == 0u ||
        request->iso_interval != C3_CIS_SUPPORTED_ISO_INTERVAL ||
        request->cis_offset_min_us < CIS_OFFSET_MIN_US ||
        request->cis_offset_max_us < request->cis_offset_min_us ||
        request->cis_offset_max_us > CIS_OFFSET_MAX_US) {
        return C3_CIS_ERR_UNSUPPORTED;
    }

    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_parse_indication(const c3_cis_req_params_t *request,
                                        const uint8_t *ctr_data, size_t length,
                                        c3_cis_ind_params_t *out)
{
    c3_cis_ind_params_t parsed;

    if (request == NULL || ctr_data == NULL || out == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (length != LL_CIS_IND_CTR_DATA_LEN) {
        return C3_CIS_ERR_LENGTH;
    }

    memset(&parsed, 0, sizeof(parsed));
    parsed.cig_id = request->cig_id;
    parsed.cis_id = request->cis_id;
    parsed.nse = request->nse;
    parsed.sub_interval_us = request->sub_interval_us;
    parsed.bn_c_to_p = request->bn_c_to_p;
    parsed.bn_p_to_c = request->bn_p_to_c;
    parsed.ft_c_to_p = request->ft_c_to_p;
    parsed.ft_p_to_c = request->ft_p_to_c;
    parsed.iso_interval = request->iso_interval;

    /* LL_CIS_IND CtrData is AA(4), Offset(3), CIG delay(3), CIS delay(3),
     * and connection event count(2), all little-endian multi-octet values. */
    parsed.access_address = read_le32(&ctr_data[0]);
    parsed.cis_offset_us = read_le24(&ctr_data[4]);
    parsed.cig_sync_delay_us = read_le24(&ctr_data[7]);
    parsed.cis_sync_delay_us = read_le24(&ctr_data[10]);
    parsed.conn_event_count = read_le16(&ctr_data[13]);
    *out = parsed;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_parse_terminate_indication(const uint8_t *ctr_data,
                                                  size_t length,
                                                  c3_cis_terminate_params_t *out)
{
    c3_cis_terminate_params_t parsed;

    if (ctr_data == NULL || out == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (length != LL_CIS_TERMINATE_IND_CTR_DATA_LEN) {
        return C3_CIS_ERR_LENGTH;
    }

    parsed.cig_id = ctr_data[0];
    parsed.cis_id = ctr_data[1];
    parsed.error_code = ctr_data[2];
    *out = parsed;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_accept_request(c3_cis_state_t *state,
                                      const c3_cis_req_params_t *request)
{
    c3_cis_result_t result;

    if (state == NULL || request == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (state->phase != C3_CIS_IDLE) {
        return C3_CIS_ERR_BUSY;
    }

    result = c3_cis_validate_request(request);
    if (result != C3_CIS_OK) {
        state->rejected_requests++;
        return result;
    }

    state->req = *request;
    state->phase = C3_CIS_REQ_ACCEPTED;
    state->accepted_requests++;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_accept_indication(c3_cis_state_t *state,
                                          const c3_cis_ind_params_t *indication)
{
    if (state == NULL || indication == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (state->phase != C3_CIS_REQ_ACCEPTED) {
        return C3_CIS_ERR_STATE;
    }
    if (indication->cig_id != state->req.cig_id ||
        indication->cis_id != state->req.cis_id ||
        indication->nse != state->req.nse ||
        indication->sub_interval_us != state->req.sub_interval_us ||
        indication->bn_c_to_p != state->req.bn_c_to_p ||
        indication->bn_p_to_c != state->req.bn_p_to_c ||
        indication->ft_c_to_p != state->req.ft_c_to_p ||
        indication->ft_p_to_c != state->req.ft_p_to_c ||
        indication->iso_interval != state->req.iso_interval ||
        indication->access_address == 0u ||
        indication->cis_offset_us > CIS_OFFSET_MAX_US ||
        indication->cig_sync_delay_us > SYNC_DELAY_MAX_US ||
        indication->cis_sync_delay_us > SYNC_DELAY_MAX_US) {
        return C3_CIS_ERR_MISMATCH;
    }

    state->ind = *indication;
    state->cis_event_counter = 0u;
    state->sequence_number = 0u;
    state->phase = C3_CIS_IND_ACCEPTED;
    state->received_indications++;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_record_valid_rx_pdu(c3_cis_state_t *state)
{
    if (state == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (state->phase != C3_CIS_IND_ACCEPTED &&
        state->phase != C3_CIS_ESTABLISHED) {
        return C3_CIS_ERR_STATE;
    }

    state->phase = C3_CIS_ESTABLISHED;
    state->received_iso_pdus++;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_terminate(c3_cis_state_t *state,
                                 uint8_t cig_id,
                                 uint8_t cis_id)
{
    if (state == NULL) {
        return C3_CIS_ERR_ARGUMENT;
    }
    if (state->phase == C3_CIS_IDLE) {
        return C3_CIS_ERR_STATE;
    }
    if (state->req.cig_id != cig_id || state->req.cis_id != cis_id) {
        return C3_CIS_ERR_MISMATCH;
    }

    state->phase = C3_CIS_IDLE;
    state->terminations++;
    return C3_CIS_OK;
}
