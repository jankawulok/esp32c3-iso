#include "c3_cis_llcp.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    const c3_cis_rsp_params_t params = {
        .cis_offset_min_us = 0x123456u,
        .cis_offset_max_us = 0xabcdefu,
        .conn_event_count = 0x789au,
    };
    const uint8_t expected[C3_CIS_RSP_CTR_DATA_SIZE] = {
        0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x9a, 0x78,
    };
    uint8_t output[C3_CIS_RSP_CTR_DATA_SIZE];
    c3_cis_rsp_params_t invalid = params;
    c3_cis_req_params_t request = {
        .cis_offset_min_us = 700u,
        .cis_offset_max_us = 2200u,
        .iso_interval = 8u,
        .conn_event_count = 0x1234u,
    };
    c3_cis_rsp_params_t contained = {
        .cis_offset_min_us = 900u,
        .cis_offset_max_us = 1800u,
        .conn_event_count = 0x1234u,
    };

    memset(output, 0, sizeof(output));
    assert(c3_cis_encode_rsp_ctr_data(&params, output, sizeof(output)));
    assert(memcmp(output, expected, sizeof(expected)) == 0);
    assert(!c3_cis_encode_rsp_ctr_data(&params, output, sizeof(output) - 1u));
    assert(!c3_cis_encode_rsp_ctr_data(NULL, output, sizeof(output)));
    assert(!c3_cis_encode_rsp_ctr_data(&params, NULL, sizeof(output)));

    invalid.cis_offset_min_us = 499u;
    assert(!c3_cis_encode_rsp_ctr_data(&invalid, output, sizeof(output)));
    invalid = params;
    invalid.cis_offset_min_us = 0x01000000u;
    assert(!c3_cis_encode_rsp_ctr_data(&invalid, output, sizeof(output)));
    invalid = params;
    invalid.cis_offset_max_us = invalid.cis_offset_min_us - 1u;
    assert(!c3_cis_encode_rsp_ctr_data(&invalid, output, sizeof(output)));
    invalid = params;
    invalid.cis_offset_max_us = 0x01000000u;
    assert(!c3_cis_encode_rsp_ctr_data(&invalid, output, sizeof(output)));

    assert(c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained.cis_offset_min_us = request.cis_offset_min_us;
    contained.cis_offset_max_us = request.cis_offset_max_us;
    assert(c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained.conn_event_count++;
    assert(!c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained = (c3_cis_rsp_params_t){
        .cis_offset_min_us = 3200u,
        .cis_offset_max_us = 4700u,
        .conn_event_count = (uint16_t)(request.conn_event_count + 1u),
    };
    assert(c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained.cis_offset_max_us++;
    assert(!c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained = (c3_cis_rsp_params_t){
        .cis_offset_min_us = 6000u,
        .cis_offset_max_us = 7500u,
        .conn_event_count = request.conn_event_count,
    };
    assert(!c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    assert(!c3_cis_rsp_window_within_request(&request, &contained, 8000u));
    assert(!c3_cis_rsp_window_within_request(NULL, &contained, 7500u));
    assert(!c3_cis_rsp_window_within_request(&request, NULL, 7500u));

    /* Wraparound and negative event delta use modulo-65536 arithmetic. */
    request.conn_event_count = 0xffffu;
    contained = (c3_cis_rsp_params_t){
        .cis_offset_min_us = 3200u,
        .cis_offset_max_us = 4700u,
        .conn_event_count = 0u,
    };
    assert(c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained.conn_event_count = 3u; /* +4 events across counter wrap = 3 ISO intervals */
    contained.cis_offset_min_us = request.cis_offset_min_us;
    contained.cis_offset_max_us = request.cis_offset_max_us;
    assert(c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    contained.conn_event_count = 0xfffeu;
    contained.cis_offset_min_us = 5700u;
    contained.cis_offset_max_us = 7200u;
    assert(!c3_cis_rsp_window_within_request(&request, &contained, 7500u));
    request.conn_event_count = 0xffffu;
    contained = (c3_cis_rsp_params_t){700u, 2200u, 0xffffu};
    assert(c3_cis_rsp_admission_check(&request, &contained, 7500u, 0xffffu, 4u));
    assert(!c3_cis_rsp_admission_check(&request, &contained, 7500u, 0xffffu, 0x4000u));
    assert(!c3_cis_rsp_admission_check(NULL, &contained, 7500u, 0u, 0u));
    assert(!c3_cis_rsp_admission_check(&request, NULL, 7500u, 0u, 0u));
    /* Exhaust all current counters, including strict endpoints and wrap.
     * Oracle uses signed mathematical delta independent of implementation. */
    for (uint32_t current = 0u; current < 65536u; ++current) {
        for (unsigned horizon = 0u; horizon <= 4u; ++horizon) {
            bool expected_valid = true;
            for (unsigned step = 0u; step <= horizon; ++step) {
                uint32_t distance = (uint16_t)(contained.conn_event_count -
                                               (uint16_t)(current + step));
                int32_t delta = distance < 32768u ? (int32_t)distance :
                                                        (int32_t)distance - 65536;
                if (delta <= -16384 || delta >= 16384) expected_valid = false;
            }
            assert(c3_cis_rsp_admission_check(&request, &contained, 7500u,
                                              (uint16_t)current, (uint16_t)horizon)
                   == expected_valid);
        }
    }
    return 0;
}
