#include "c3_cis.h"

#include <assert.h>
#include <string.h>

static c3_cis_req_params_t supported_request(void)
{
    c3_cis_req_params_t req;
    memset(&req, 0, sizeof(req));
    req.cig_id = 1;
    req.cis_id = 0;
    req.phy_c_to_p = 2;
    req.phy_p_to_c = 2;
    req.max_sdu_c_to_p = 120;
    req.sdu_interval_c_to_p = 10000;
    req.sdu_interval_p_to_c = 10000;
    req.max_pdu_c_to_p = 120;
    req.nse = 1;
    req.bn_c_to_p = 1;
    req.ft_c_to_p = 1;
    req.ft_p_to_c = 1;
    req.iso_interval = 8;
    req.cis_offset_min_us = 500;
    req.cis_offset_max_us = 4000;
    req.framed = 0;
    return req;
}

static c3_cis_ind_params_t matching_indication(void)
{
    c3_cis_ind_params_t ind;
    memset(&ind, 0, sizeof(ind));
    ind.cig_id = 1;
    ind.cis_id = 0;
    ind.access_address = 0x12345678;
    ind.nse = 1;
    ind.bn_c_to_p = 1;
    ind.ft_c_to_p = 1;
    ind.ft_p_to_c = 1;
    ind.iso_interval = 8;
    ind.cis_offset_us = 1000;
    return ind;
}

int main(void)
{
    c3_cis_state_t state;
    c3_cis_req_params_t req = supported_request();
    c3_cis_ind_params_t ind = matching_indication();
    c3_cis_terminate_params_t term;
    c3_cis_ind_params_t parsed_ind;
    c3_cis_req_params_t parsed_req;
    uint8_t req_ctr_data[35] = {
        0x02, 0x03, 0x02, 0x02, 0x28, 0x00, 0x00, 0x00,
        0x10, 0x27, 0x00, 0x10, 0x27, 0x00, 0x28, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x01,
        0x01, 0x08, 0x00, 0xe8, 0x03, 0x00, 0xdc, 0x05,
        0x00, 0x34, 0x12
    };
    const uint8_t ind_bytes[15] = {
        0x78, 0x56, 0x34, 0x12, 0xe8, 0x03, 0x00, 0x10,
        0x27, 0x00, 0x20, 0x4e, 0x00, 0x56, 0x34,
    };
    const uint8_t term_bytes[3] = { 1, 0, 0x13 };

    c3_cis_state_reset(&state);
    assert(state.phase == C3_CIS_IDLE);

    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data),
                                &parsed_req) == C3_CIS_OK);
    assert(parsed_req.cig_id == 2u && parsed_req.cis_id == 3u);
    assert(parsed_req.phy_c_to_p == 2u && parsed_req.phy_p_to_c == 2u);
    assert(parsed_req.max_sdu_c_to_p == 40u && parsed_req.max_sdu_p_to_c == 0u);
    assert(parsed_req.sdu_interval_c_to_p == 10000u &&
           parsed_req.sdu_interval_p_to_c == 10000u);
    assert(parsed_req.max_pdu_c_to_p == 40u && parsed_req.max_pdu_p_to_c == 0u);
    assert(parsed_req.nse == 1u && parsed_req.sub_interval_us == 0u);
    assert(parsed_req.bn_c_to_p == 1u && parsed_req.bn_p_to_c == 0u);
    assert(parsed_req.ft_c_to_p == 1u && parsed_req.ft_p_to_c == 1u);
    assert(parsed_req.iso_interval == 8u && parsed_req.framed == 0u &&
           parsed_req.framing_mode == 0u);
    assert(parsed_req.cis_offset_min_us == 1000u &&
           parsed_req.cis_offset_max_us == 1500u &&
           parsed_req.conn_event_count == 0x1234u);
    assert(c3_cis_validate_request(&parsed_req) == C3_CIS_OK);
    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data) - 1u,
                                &parsed_req) == C3_CIS_ERR_LENGTH);
    assert(c3_cis_parse_request(req_ctr_data, 42u, &parsed_req) ==
           C3_CIS_ERR_LENGTH);
    assert(c3_cis_parse_request(NULL, 35u, &parsed_req) == C3_CIS_ERR_ARGUMENT);
    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data), NULL) ==
           C3_CIS_ERR_ARGUMENT);
    req_ctr_data[5] = 0x10; /* RFU bit in the C-to-P Max_SDU word. */
    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data),
                                &parsed_req) == C3_CIS_ERR_UNSUPPORTED);
    req_ctr_data[5] = 0;
    req_ctr_data[7] = 0x10; /* RFU bit in the P-to-C Max_SDU word. */
    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data),
                                &parsed_req) == C3_CIS_ERR_UNSUPPORTED);
    req_ctr_data[7] = 0;
    req_ctr_data[5] = 0xc0; /* Core 6.1 Framing_Mode and Framed bits. */
    assert(c3_cis_parse_request(req_ctr_data, sizeof(req_ctr_data),
                                &parsed_req) == C3_CIS_OK);
    assert(parsed_req.framed == 1u && parsed_req.framing_mode == 1u);
    assert(c3_cis_validate_request(&parsed_req) == C3_CIS_ERR_UNSUPPORTED);
    req_ctr_data[5] = 0;

    assert(c3_cis_validate_request(&req) == C3_CIS_OK);
    assert(c3_cis_parse_indication(&req, ind_bytes, sizeof(ind_bytes),
                                   &parsed_ind) == C3_CIS_OK);
    assert(parsed_ind.cig_id == req.cig_id && parsed_ind.cis_id == req.cis_id);
    assert(parsed_ind.access_address == 0x12345678u);
    assert(parsed_ind.cis_offset_us == 1000u);
    assert(parsed_ind.cig_sync_delay_us == 10000u);
    assert(parsed_ind.cis_sync_delay_us == 20000u);
    assert(parsed_ind.conn_event_count == 0x3456u);
    assert(c3_cis_parse_indication(&req, ind_bytes, sizeof(ind_bytes) - 1,
                                   &parsed_ind) == C3_CIS_ERR_LENGTH);
    assert(c3_cis_parse_terminate_indication(term_bytes, sizeof(term_bytes),
                                             &term) == C3_CIS_OK);
    assert(term.cig_id == 1 && term.cis_id == 0 && term.error_code == 0x13);
    assert(c3_cis_parse_terminate_indication(term_bytes, 2, &term) ==
           C3_CIS_ERR_LENGTH);
    assert(c3_cis_accept_request(&state, &req) == C3_CIS_OK);
    assert(state.phase == C3_CIS_REQ_ACCEPTED);
    assert(state.accepted_requests == 1);
    assert(c3_cis_accept_request(&state, &req) == C3_CIS_ERR_BUSY);

    ind.cis_id = 2;
    assert(c3_cis_accept_indication(&state, &ind) == C3_CIS_ERR_MISMATCH);
    ind = parsed_ind;
    assert(c3_cis_accept_indication(&state, &ind) == C3_CIS_OK);
    assert(state.phase == C3_CIS_IND_ACCEPTED);
    assert(state.cis_event_counter == 0);
    assert(state.sequence_number == 0);
    assert(state.received_indications == 1);
    assert(state.received_iso_pdus == 0);
    assert(c3_cis_record_valid_rx_pdu(&state) == C3_CIS_OK);
    assert(state.phase == C3_CIS_ESTABLISHED);
    assert(state.received_iso_pdus == 1);

    assert(c3_cis_terminate(&state, 1, 1) == C3_CIS_ERR_MISMATCH);
    assert(c3_cis_terminate(&state, 1, 0) == C3_CIS_OK);
    assert(state.phase == C3_CIS_IDLE);
    assert(state.terminations == 1);
    assert(c3_cis_terminate(&state, 1, 0) == C3_CIS_ERR_STATE);

    req = supported_request();
    req.bn_p_to_c = 1;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);
    req = supported_request();
    req.iso_interval = 7;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);
    req = supported_request();
    req.sdu_interval_c_to_p = 5000;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);
    req = supported_request();
    req.phy_c_to_p = 1;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);
    req = supported_request();
    req.max_pdu_c_to_p = C3_CIS_MAX_PDU_OCTETS + 1;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);

    req = supported_request();
    req.framed = 1;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);

    req = supported_request();
    req.max_pdu_c_to_p = 119;
    assert(c3_cis_validate_request(&req) == C3_CIS_ERR_UNSUPPORTED);

    req = supported_request();
    c3_cis_state_reset(&state);
    assert(c3_cis_accept_request(&state, &req) == C3_CIS_OK);
    ind = matching_indication();
    ind.access_address = 0;
    assert(c3_cis_accept_indication(&state, &ind) == C3_CIS_ERR_MISMATCH);
    return 0;
}
