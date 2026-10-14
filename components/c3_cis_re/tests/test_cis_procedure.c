#include "c3_cis_procedure.h"
#include <assert.h>
#include <stdio.h>

static c3_cis_req_params_t request(uint16_t reference)
{
    c3_cis_req_params_t r = {0};
    r.cig_id = 1; r.cis_id = 1;
    r.phy_c_to_p = r.phy_p_to_c = 2;
    r.max_sdu_c_to_p = r.max_pdu_c_to_p = 40;
    r.sdu_interval_c_to_p = r.sdu_interval_p_to_c = 10000;
    r.nse = r.bn_c_to_p = r.ft_c_to_p = r.ft_p_to_c = 1;
    r.iso_interval = 8;
    r.cis_offset_min_us = 1000; r.cis_offset_max_us = 1500;
    r.conn_event_count = reference;
    return r;
}

static void start(c3_cis_procedure_t *p, uint16_t current)
{
    c3_cis_req_params_t r = request((uint16_t)(current + 4u));
    assert(c3_cis_procedure_request(p, 1, &r, false, 10000, current, 100) == C3_CIS_OK);
    assert(c3_cis_procedure_host_decide(p, p->generation, true, true, current, 200) == C3_CIS_OK);
}

int main(void)
{
    c3_cis_procedure_t p;
    c3_cis_procedure_init(&p);
    c3_cis_req_params_t r = request(4);
    assert(c3_cis_procedure_request(&p, 1, &r, true, 10000, 0, 100) == C3_CIS_ERR_UNSUPPORTED);
    assert(c3_cis_procedure_request(&p, 1, &r, false, 10000, 0, UINT64_MAX) == C3_CIS_ERR_ARGUMENT);
    assert(c3_cis_procedure_request(&p, 1, &r, false, 10000, 0, 100) == C3_CIS_OK);
    assert(c3_cis_procedure_host_decide(&p, p.generation + 1, true, true, 0, 200) == C3_CIS_ERR_STATE);
    assert(c3_cis_procedure_host_decide(&p, p.generation, true, false, 0, 200) == C3_CIS_ERR_UNSUPPORTED);
    assert(c3_cis_procedure_request(&p, 1, &r, false, 10000, 0, 100) == C3_CIS_ERR_BUSY);
    assert(!c3_cis_procedure_retired(&p, p.generation + 1, true));
    assert(!c3_cis_procedure_retired(&p, p.generation, false));
    assert(c3_cis_procedure_retired(&p, p.generation, true));
    for (uint32_t current = 0; current <= UINT16_MAX; ++current) {
        start(&p, (uint16_t)current);
        uint32_t generation = p.generation;
        for (unsigned elapsed = 0; elapsed < 8; ++elapsed) {
            assert(c3_cis_procedure_tx_allowed(&p, generation,
                (uint16_t)(current + elapsed), 200 + elapsed * 10000));
        }
        assert(!c3_cis_procedure_tx_allowed(&p, generation + 1, (uint16_t)current, 200));
        assert(!c3_cis_procedure_tx_allowed(&p, generation, (uint16_t)(current + 8), 200));
        assert(!c3_cis_procedure_tx_allowed(&p, generation, (uint16_t)current, p.deadline_us));
        assert(c3_cis_procedure_expire(&p, (uint16_t)(current + 8), 200) == C3_PROC_CANCEL_PENDING);
        assert(c3_cis_procedure_expire(&p, (uint16_t)current, p.deadline_us) == C3_PROC_NO_ACTION);
        c3_cis_procedure_disconnect(&p, 1);
        start(&p, (uint16_t)current);
        assert(c3_cis_procedure_programmed(&p, p.generation, (uint16_t)current, 200));
        assert(c3_cis_procedure_expire(&p, (uint16_t)(current + 8), 200) == C3_PROC_ABORT_ACL);
        c3_cis_procedure_disconnect(&p, 1);
    }
    start(&p, 65534);
    assert(!c3_cis_procedure_ack(&p, p.generation));
    assert(c3_cis_procedure_programmed(&p, p.generation, 65534, 200));
    uint8_t ind[15] = {0x78, 0x56, 0x34, 0x12, 0xe8, 0x03, 0,
                        0x90, 1, 0, 0x90, 1, 0, 2, 0};
    assert(c3_cis_procedure_indication(&p, 2, ind, sizeof(ind), 65535, 300) == C3_CIS_ERR_STATE);
    ind[4] = 0xff; ind[5] = 0xff;
    assert(c3_cis_procedure_indication(&p, 1, ind, sizeof(ind), 65535, 300) == C3_CIS_ERR_MISMATCH);
    ind[4] = 0xe8; ind[5] = 3;
    const uint32_t invalid_addresses[] = {
        0u, UINT32_MAX, UINT32_C(0x8e89bed6), UINT32_C(0x8e89bed7),
        UINT32_C(0x55555555), UINT32_C(0x02020202), UINT32_C(0x12340000)
    };
    for (unsigned i = 0; i < sizeof(invalid_addresses) / sizeof(invalid_addresses[0]); ++i) {
        uint32_t aa = invalid_addresses[i];
        for (unsigned b = 0; b < 4; ++b) ind[b] = (uint8_t)(aa >> (8u * b));
        assert(c3_cis_procedure_indication(&p, 1, ind, sizeof(ind), 65535, 300) == C3_CIS_ERR_MISMATCH);
    }
    ind[0] = 0x78; ind[1] = 0x56; ind[2] = 0x34; ind[3] = 0x12;
    assert(c3_cis_procedure_indication(&p, 1, ind, sizeof(ind) - 1, 65535, 300) == C3_CIS_ERR_LENGTH);
    assert(c3_cis_procedure_indication(&p, 1, ind, sizeof(ind), 65535, 300) == C3_CIS_OK);
    assert(p.phase == C3_PROC_IND_READY && p.cis.phase == C3_CIS_IND_ACCEPTED);
    assert(c3_cis_procedure_tx_allowed(&p, p.generation, 65535, 300));
    assert(c3_cis_procedure_ack(&p, p.generation)); /* IND may precede callback dispatch. */
    assert(p.phase == C3_PROC_IND_READY);
    assert(!c3_cis_procedure_tx_allowed(&p, p.generation, 65535, 300));
    uint32_t old = p.generation;
    c3_cis_procedure_disconnect(&p, 1);
    start(&p, 0);
    assert(!c3_cis_procedure_ack(&p, old));
    c3_cis_procedure_disconnect(&p, 1);
    assert(c3_cis_procedure_request(&p, 1, &r, false, 10000, 0, 100) == C3_CIS_OK);
    assert(c3_cis_procedure_expire(&p, 0, 1000100) == C3_PROC_REJECT_REQUEST);
    puts("CIS procedure: all counters, expiry, ownership, Host gates and IND checks PASS");
}
