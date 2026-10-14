#include "c3_cis_procedure.h"

#include <string.h>

/* Experimental budgets, not Bluetooth mandated procedure timeout values. */
#define HOST_BUDGET_US UINT64_C(1000000)
#define RESPONSE_BUDGET_EVENTS 8u

static bool reference_valid(uint16_t reference, uint16_t current)
{
    uint16_t d = (uint16_t)(reference - current);
    return d < 0x4000u || d > 0xc000u;
}

static bool active(const c3_cis_procedure_t *p)
{
    return p->phase != C3_PROC_IDLE && p->phase != C3_PROC_EXPIRED;
}

/* Core 6.1, LL 2.1.2: general Access Address rules for this fixed 2M PHY.
 * Coded-PHY extra rules and uniqueness against other links are backend gates. */
static bool address_valid_2m(uint32_t aa)
{
    uint32_t difference = aa ^ UINT32_C(0x8e89bed6);
    if (difference == 0u || (difference & (difference - 1u)) == 0u ||
        aa == (uint32_t)(uint8_t)aa * UINT32_C(0x01010101)) return false;
    unsigned run = 1u, transitions = 0u, upper = 0u;
    for (unsigned bit = 1u; bit < 32u; ++bit) {
        bool change = ((aa >> bit) & 1u) != ((aa >> (bit - 1u)) & 1u);
        if (change) {
            ++transitions;
            if (bit >= 27u) ++upper;
            run = 1u;
        } else if (++run > 6u) return false;
    }
    return transitions <= 24u && upper >= 2u;
}

void c3_cis_procedure_init(c3_cis_procedure_t *p)
{
    if (p != NULL) memset(p, 0, sizeof(*p));
}

c3_cis_result_t c3_cis_procedure_request(c3_cis_procedure_t *p,
    uint16_t link, const c3_cis_req_params_t *request, bool encrypted,
    uint32_t conn_interval_us, uint16_t event, uint64_t now_us)
{
    if (p == NULL || request == NULL || link >= 10u ||
        conn_interval_us < 7500u || conn_interval_us > 4000000u ||
        conn_interval_us % 1250u != 0u || now_us > UINT64_MAX - HOST_BUDGET_US)
        return C3_CIS_ERR_ARGUMENT;
    /* Expiry does not prove native storage or radio ownership is released. */
    if (p->phase != C3_PROC_IDLE) return C3_CIS_ERR_BUSY;
    if (encrypted || c3_cis_validate_request(request) != C3_CIS_OK)
        return C3_CIS_ERR_UNSUPPORTED;
    if (request->cis_offset_max_us >= conn_interval_us ||
        !reference_valid(request->conn_event_count, event)) return C3_CIS_ERR_MISMATCH;
    c3_cis_state_reset(&p->cis);
    if (c3_cis_accept_request(&p->cis, request) != C3_CIS_OK)
        return C3_CIS_ERR_STATE;
    if (++p->generation == 0u) ++p->generation;
    p->link_id = link;
    p->received_event = event;
    p->conn_interval_us = conn_interval_us;
    p->response_programmed = false;
    p->response_acknowledged = false;
    p->deadline_us = now_us + HOST_BUDGET_US;
    p->phase = C3_PROC_HOST_PENDING;
    return C3_CIS_OK;
}

c3_cis_result_t c3_cis_procedure_host_decide(c3_cis_procedure_t *p,
    uint32_t generation, bool accept, bool backend_ready,
    uint16_t event, uint64_t now_us)
{
    if (p == NULL || p->phase != C3_PROC_HOST_PENDING ||
        generation != p->generation) return C3_CIS_ERR_STATE;
    if (!accept || !backend_ready) {
        p->phase = C3_PROC_EXPIRED;
        return C3_CIS_ERR_UNSUPPORTED;
    }
    if (now_us >= p->deadline_us ||
        (uint16_t)(event - p->received_event) >= 0x4000u)
        return C3_CIS_ERR_STATE;
    /* Preserve the peer's reference/window; conservatively reject stale
     * proposals rather than invent an anchor or controller time mapping. */
    uint16_t lead = (uint16_t)(p->cis.req.conn_event_count - event);
    c3_cis_rsp_params_t rsp = {
        p->cis.req.cis_offset_min_us, p->cis.req.cis_offset_max_us,
        p->cis.req.conn_event_count
    };
    uint64_t budget = (uint64_t)p->conn_interval_us * RESPONSE_BUDGET_EVENTS;
    if (lead < 2u || lead > 16u || now_us > UINT64_MAX - budget ||
        !c3_cis_rsp_admission_check(&p->cis.req, &rsp,
            p->conn_interval_us, event, RESPONSE_BUDGET_EVENTS))
        return C3_CIS_ERR_MISMATCH;
    p->response = rsp;
    p->received_event = event;
    p->deadline_us = now_us + budget;
    p->phase = C3_PROC_RESPONSE_PENDING;
    return C3_CIS_OK;
}

bool c3_cis_procedure_tx_allowed(const c3_cis_procedure_t *p,
    uint32_t generation, uint16_t event, uint64_t now_us)
{
    return p != NULL && generation == p->generation &&
        (p->phase == C3_PROC_RESPONSE_PENDING ||
         (p->phase == C3_PROC_IND_READY && !p->response_acknowledged)) &&
        now_us < p->deadline_us &&
        (uint16_t)(event - p->received_event) < RESPONSE_BUDGET_EVENTS &&
        reference_valid(p->response.conn_event_count, event);
}

bool c3_cis_procedure_programmed(c3_cis_procedure_t *p,
    uint32_t generation, uint16_t event, uint64_t now_us)
{
    if (!c3_cis_procedure_tx_allowed(p, generation, event, now_us)) return false;
    p->response_programmed = true;
    return true;
}

bool c3_cis_procedure_ack(c3_cis_procedure_t *p, uint32_t generation)
{
    if (p == NULL || generation != p->generation ||
        (p->phase != C3_PROC_RESPONSE_PENDING && p->phase != C3_PROC_IND_READY) ||
        !p->response_programmed) return false;
    if (p->phase != C3_PROC_IND_READY) p->phase = C3_PROC_WAIT_IND;
    p->response_acknowledged = true;
    return true;
}

c3_cis_result_t c3_cis_procedure_indication(c3_cis_procedure_t *p,
    uint16_t link, const uint8_t *data, size_t length,
    uint16_t event, uint64_t now_us)
{
    if (p == NULL || link != p->link_id ||
        (p->phase != C3_PROC_WAIT_IND &&
         !(p->phase == C3_PROC_RESPONSE_PENDING && p->response_programmed)) ||
        now_us >= p->deadline_us ||
        (uint16_t)(event - p->received_event) >= RESPONSE_BUDGET_EVENTS)
        return C3_CIS_ERR_STATE;
    c3_cis_ind_params_t ind;
    c3_cis_result_t result = c3_cis_parse_indication(&p->cis.req, data, length, &ind);
    if (result != C3_CIS_OK) return result;
    c3_cis_rsp_params_t chosen = {
        ind.cis_offset_us, ind.cis_offset_us, ind.conn_event_count
    };
    c3_cis_req_params_t agreed = p->cis.req;
    agreed.cis_offset_min_us = p->response.cis_offset_min_us;
    agreed.cis_offset_max_us = p->response.cis_offset_max_us;
    agreed.conn_event_count = p->response.conn_event_count;
    if (!address_valid_2m(ind.access_address) ||
        !reference_valid(ind.conn_event_count, event) ||
        !c3_cis_rsp_window_within_request(&agreed, &chosen, p->conn_interval_us) ||
        ind.cis_sync_delay_us == 0u || ind.cig_sync_delay_us < ind.cis_sync_delay_us)
        return C3_CIS_ERR_MISMATCH;
    result = c3_cis_accept_indication(&p->cis, &ind);
    if (result == C3_CIS_OK) p->phase = C3_PROC_IND_READY;
    /* IND_READY means parsed only. AA uniqueness, anchor and radio programming
     * must pass the backend before declaring ESTABLISHED or delivering ISO. */
    return result;
}

c3_cis_procedure_action_t c3_cis_procedure_expire(c3_cis_procedure_t *p,
    uint16_t event, uint64_t now_us)
{
    if (p == NULL || !active(p) ||
        (p->phase == C3_PROC_IND_READY && p->response_acknowledged))
        return C3_PROC_NO_ACTION;
    bool expired = now_us >= p->deadline_us;
    if (p->phase != C3_PROC_HOST_PENDING)
        expired |= (uint16_t)(event - p->received_event) >= RESPONSE_BUDGET_EVENTS;
    if (!expired) return C3_PROC_NO_ACTION;
    c3_cis_procedure_action_t action = p->phase == C3_PROC_HOST_PENDING
        ? C3_PROC_REJECT_REQUEST : p->response_programmed
        ? C3_PROC_ABORT_ACL : C3_PROC_CANCEL_PENDING;
    p->phase = C3_PROC_EXPIRED;
    return action;
}

void c3_cis_procedure_disconnect(c3_cis_procedure_t *p, uint16_t link)
{
    if (p != NULL && p->link_id == link) {
        p->phase = C3_PROC_IDLE;
        c3_cis_state_reset(&p->cis);
        p->response_programmed = false;
        p->response_acknowledged = false;
    }
}

bool c3_cis_procedure_retired(c3_cis_procedure_t *p,
    uint32_t generation, bool native_and_radio_released)
{
    if (p == NULL || generation != p->generation ||
        p->phase != C3_PROC_EXPIRED || !native_and_radio_released) return false;
    c3_cis_procedure_disconnect(p, p->link_id);
    return true;
}
