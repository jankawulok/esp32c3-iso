#ifndef C3_CIS_LLCP_H
#define C3_CIS_LLCP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c3_cis.h"

#define C3_CIS_RSP_CTR_DATA_SIZE 8u

/* Bluetooth wire fields; these are not controller ABI structures. */
typedef struct {
    uint32_t cis_offset_min_us;
    uint32_t cis_offset_max_us;
    uint16_t conn_event_count;
} c3_cis_rsp_params_t;

/*
 * Encode only LL_CIS_RSP CtrData (opcode excluded) into caller-owned storage.
 * This checks field encoding/range, not equivalence to the LL_CIS_REQ window,
 * event-counter freshness, controller timing, or procedure state.
 */
bool c3_cis_encode_rsp_ctr_data(const c3_cis_rsp_params_t *params,
                                uint8_t *out, size_t out_size);

/*
 * Check that the response window lies inside some window equivalent to the
 * request window. ACL event counters are modulo 65536; conn_interval_us is a
 * decoded connection interval, not a controller ABI value.
 */
bool c3_cis_rsp_window_within_request(const c3_cis_req_params_t *request,
                                     const c3_cis_rsp_params_t *response,
                                     uint32_t conn_interval_us);

/* Conservative admission over a caller-enforced queue/retransmission horizon.
 * This does not establish that the controller actually enforces that horizon.
 * Recheck at programming time or cancel before the horizon expires. */
bool c3_cis_rsp_admission_check(const c3_cis_req_params_t *request,
                                const c3_cis_rsp_params_t *response,
                                uint32_t conn_interval_us,
                                uint16_t current_event,
                                uint16_t maximum_queue_events);

#endif
