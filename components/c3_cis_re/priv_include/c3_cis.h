#ifndef C3_CIS_H
#define C3_CIS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Controller-independent CIS parameter model.
 *
 * These are decoded Bluetooth Link Layer fields, not ESP controller ABI
 * declarations. Callers must not pass radio/controller-owned structs here.
 */

#define C3_CIS_SUPPORTED_ISO_INTERVAL 8u /* 8 * 1.25 ms = 10 ms */
#define C3_CIS_SUPPORTED_NSE 1u
#define C3_CIS_SUPPORTED_BN_C_TO_P 1u
#define C3_CIS_SUPPORTED_FT_C_TO_P 1u
#define C3_CIS_MAX_PDU_OCTETS 251u

typedef enum {
    C3_CIS_IDLE = 0,
    C3_CIS_REQ_ACCEPTED,
    C3_CIS_IND_ACCEPTED,
    C3_CIS_ESTABLISHED,
} c3_cis_phase_t;

typedef enum {
    C3_CIS_OK = 0,
    C3_CIS_ERR_ARGUMENT,
    C3_CIS_ERR_BUSY,
    C3_CIS_ERR_UNSUPPORTED,
    C3_CIS_ERR_STATE,
    C3_CIS_ERR_MISMATCH,
    C3_CIS_ERR_LENGTH,
} c3_cis_result_t;

/* LL_CIS_REQ/RSP fields after decoding the wire representation. */
typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint8_t phy_c_to_p;
    uint8_t phy_p_to_c;
    uint16_t max_sdu_c_to_p;
    uint16_t max_sdu_p_to_c;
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
    uint8_t framed;
    uint8_t framing_mode;
} c3_cis_req_params_t;

/* LL_CIS_IND wire fields plus request context inherited by the procedure. */
typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint32_t access_address;
    uint8_t nse;
    uint32_t sub_interval_us;
    uint8_t bn_c_to_p;
    uint8_t bn_p_to_c;
    uint8_t ft_c_to_p;
    uint8_t ft_p_to_c;
    uint16_t iso_interval;
    uint32_t cis_offset_us;
    uint32_t cig_sync_delay_us;
    uint32_t cis_sync_delay_us;
    uint16_t conn_event_count;
} c3_cis_ind_params_t;

/* LL_CIS_TERMINATE_IND fields after decoding the wire representation. */
typedef struct {
    uint8_t cig_id;
    uint8_t cis_id;
    uint8_t error_code;
} c3_cis_terminate_params_t;

/* Fixed storage for one peripheral CIS; no heap or controller-owned pointers. */
typedef struct {
    c3_cis_phase_t phase;
    c3_cis_req_params_t req;
    c3_cis_ind_params_t ind;
    uint32_t cis_event_counter;
    uint32_t sequence_number;
    uint32_t accepted_requests;
    uint32_t rejected_requests;
    uint32_t received_indications;
    uint32_t received_iso_pdus;
    uint32_t terminations;
} c3_cis_state_t;

void c3_cis_state_reset(c3_cis_state_t *state);
c3_cis_result_t c3_cis_parse_request(const uint8_t *ctr_data, size_t length,
                                     c3_cis_req_params_t *out);
c3_cis_result_t c3_cis_validate_request(const c3_cis_req_params_t *request);
c3_cis_result_t c3_cis_parse_indication(const c3_cis_req_params_t *request,
                                        const uint8_t *ctr_data, size_t length,
                                        c3_cis_ind_params_t *out);
c3_cis_result_t c3_cis_parse_terminate_indication(const uint8_t *ctr_data,
                                                  size_t length,
                                                  c3_cis_terminate_params_t *out);
c3_cis_result_t c3_cis_accept_request(c3_cis_state_t *state,
                                      const c3_cis_req_params_t *request);
c3_cis_result_t c3_cis_accept_indication(c3_cis_state_t *state,
                                          const c3_cis_ind_params_t *indication);
c3_cis_result_t c3_cis_terminate(c3_cis_state_t *state,
                                 uint8_t cig_id,
                                 uint8_t cis_id);
c3_cis_result_t c3_cis_record_valid_rx_pdu(c3_cis_state_t *state);

#endif
