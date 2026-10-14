#include "c3_cis_llcp.h"

#include <stdint.h>

enum {
    CIS_OFFSET_MIN_US = 500u,
    CIS_OFFSET_MAX_US = 0x00ffffffu,
};

static void write_le24(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
}

bool c3_cis_encode_rsp_ctr_data(const c3_cis_rsp_params_t *params,
                                uint8_t *out, size_t out_size)
{
    if (params == NULL || out == NULL || out_size < C3_CIS_RSP_CTR_DATA_SIZE ||
        params->cis_offset_min_us < CIS_OFFSET_MIN_US ||
        params->cis_offset_min_us > CIS_OFFSET_MAX_US ||
        params->cis_offset_max_us < params->cis_offset_min_us ||
        params->cis_offset_max_us > CIS_OFFSET_MAX_US) {
        return false;
    }

    write_le24(&out[0], params->cis_offset_min_us);
    write_le24(&out[3], params->cis_offset_max_us);
    out[6] = (uint8_t)params->conn_event_count;
    out[7] = (uint8_t)(params->conn_event_count >> 8);
    return true;
}

bool c3_cis_rsp_window_within_request(const c3_cis_req_params_t *request,
                                     const c3_cis_rsp_params_t *response,
                                     uint32_t conn_interval_us)
{
    uint16_t event_delta_u16;
    int32_t event_delta;
    int64_t response_min_absolute_us;
    int64_t response_max_absolute_us;
    int64_t iso_interval_us;
    int64_t first_equivalent_index;
    int64_t last_equivalent_index;

    if (request == NULL || response == NULL ||
        conn_interval_us < 7500u || conn_interval_us > 4000000u ||
        conn_interval_us % 1250u != 0u ||
        request->iso_interval < 4u || request->iso_interval > 3200u ||
        request->cis_offset_min_us < CIS_OFFSET_MIN_US ||
        request->cis_offset_max_us < request->cis_offset_min_us ||
        request->cis_offset_max_us >= conn_interval_us ||
        request->cis_offset_max_us > CIS_OFFSET_MAX_US ||
        response->cis_offset_min_us < CIS_OFFSET_MIN_US ||
        response->cis_offset_max_us < response->cis_offset_min_us ||
        response->cis_offset_max_us >= conn_interval_us ||
        response->cis_offset_max_us > CIS_OFFSET_MAX_US) {
        return false;
    }

    event_delta_u16 = (uint16_t)(response->conn_event_count -
                                 request->conn_event_count);
    event_delta = event_delta_u16 < 0x8000u
                      ? (int32_t)event_delta_u16
                      : (int32_t)event_delta_u16 - 0x10000;
    response_min_absolute_us = (int64_t)event_delta * conn_interval_us +
                               response->cis_offset_min_us;
    response_max_absolute_us = (int64_t)event_delta * conn_interval_us +
                               response->cis_offset_max_us;
    iso_interval_us = (int64_t)request->iso_interval * 1250;

    /* Find integer k with request_min+k*ISO <= response_min and
     * response_max <= request_max+k*ISO. The division helpers below use
     * mathematical floor/ceiling for negative event-counter deltas too. */
    {
        int64_t min_k_numerator = response_max_absolute_us -
                                  request->cis_offset_max_us;
        int64_t max_k_numerator = response_min_absolute_us -
                                  request->cis_offset_min_us;
        int64_t min_k_quotient = min_k_numerator / iso_interval_us;
        int64_t min_k_remainder = min_k_numerator % iso_interval_us;
        int64_t max_k_quotient = max_k_numerator / iso_interval_us;
        int64_t max_k_remainder = max_k_numerator % iso_interval_us;

        if (min_k_remainder > 0) {
            ++min_k_quotient;
        }
        if (min_k_remainder < 0) {
            /* C division truncates toward zero; that is ceil for negatives. */
        }
        if (max_k_remainder < 0) {
            --max_k_quotient;
        }
        first_equivalent_index = min_k_quotient;
        last_equivalent_index = max_k_quotient;
    }

    return first_equivalent_index <= last_equivalent_index;
}

static bool reference_in_range(uint16_t reference, uint16_t current)
{
    uint16_t distance = (uint16_t)(reference - current);
    return distance < 0x4000u || distance > 0xc000u;
}

bool c3_cis_rsp_admission_check(const c3_cis_req_params_t *request,
                                const c3_cis_rsp_params_t *response,
                                uint32_t conn_interval_us,
                                uint16_t current_event,
                                uint16_t maximum_queue_events)
{
    if (maximum_queue_events >= 0x4000u ||
        !c3_cis_rsp_window_within_request(request, response, conn_interval_us)) {
        return false;
    }
    /* For a horizon shorter than a quarter of the counter cycle, both
     * endpoints within this half-cycle imply the intervening events fit. */
    return reference_in_range(response->conn_event_count, current_event) &&
           reference_in_range(response->conn_event_count,
                              (uint16_t)(current_event + maximum_queue_events));
}
