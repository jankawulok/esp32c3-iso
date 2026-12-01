#ifndef C3_CIS_PROCEDURE_H
#define C3_CIS_PROCEDURE_H

#include "c3_cis_llcp.h"

/* Component state only; serialized controller owner, no controller ABI fields.
 * now_us must be monotonic (unwrapped) and checked before every TX/retry.
 * Host decisions and completions must include the acquisition generation. */
typedef enum {
    C3_PROC_IDLE, C3_PROC_HOST_PENDING, C3_PROC_RESPONSE_PENDING,
    C3_PROC_WAIT_IND, C3_PROC_IND_READY, C3_PROC_EXPIRED
} c3_cis_procedure_phase_t;

typedef enum {
    C3_PROC_NO_ACTION, C3_PROC_REJECT_REQUEST,
    C3_PROC_CANCEL_PENDING, C3_PROC_ABORT_ACL
} c3_cis_procedure_action_t;

typedef struct {
    c3_cis_state_t cis;
    c3_cis_rsp_params_t response;
    c3_cis_procedure_phase_t phase;
    uint32_t generation;
    uint32_t conn_interval_us;
    uint16_t link_id;
    uint16_t received_event;
    uint64_t deadline_us;
    bool response_programmed;
    bool response_acknowledged;
} c3_cis_procedure_t;

void c3_cis_procedure_init(c3_cis_procedure_t *p);
c3_cis_result_t c3_cis_procedure_request(c3_cis_procedure_t *p,
    uint16_t link, const c3_cis_req_params_t *request, bool encrypted,
    uint32_t conn_interval_us, uint16_t event, uint64_t now_us);
c3_cis_result_t c3_cis_procedure_host_decide(c3_cis_procedure_t *p,
    uint32_t generation, bool accept, bool backend_ready,
    uint16_t event, uint64_t now_us);
/* On false the adapter must not program/transmit this response. */
bool c3_cis_procedure_tx_allowed(const c3_cis_procedure_t *p,
    uint32_t generation, uint16_t event, uint64_t now_us);
bool c3_cis_procedure_programmed(c3_cis_procedure_t *p,
    uint32_t generation, uint16_t event, uint64_t now_us);
bool c3_cis_procedure_ack(c3_cis_procedure_t *p, uint32_t generation);
c3_cis_result_t c3_cis_procedure_indication(c3_cis_procedure_t *p,
    uint16_t link, const uint8_t *data, size_t length,
    uint16_t event, uint64_t now_us);
c3_cis_procedure_action_t c3_cis_procedure_expire(c3_cis_procedure_t *p,
    uint16_t event, uint64_t now_us);
/* Disconnect invalidates stale Host commands, but never frees native buffers. */
void c3_cis_procedure_disconnect(c3_cis_procedure_t *p, uint16_t link);
/* Caller must confirm both native record and radio ownership are released.
 * Allows another procedure on the same ACL after rejection/expiry cleanup. */
bool c3_cis_procedure_retired(c3_cis_procedure_t *p,
    uint32_t generation, bool native_and_radio_released);

#endif
