#include "c3_le_audio_ascs.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    c3_ascs_server_t srv;
    c3_ascs_init(&srv);
    assert(srv.ases[0].ase_id == 1u && srv.ases[0].state == C3_ASCS_STATE_IDLE);
    assert(srv.ases[1].ase_id == 2u && srv.ases[1].state == C3_ASCS_STATE_IDLE);

    uint8_t rsp[32];
    uint8_t changed = 0u;
    uint8_t state[64];

    /* Config Codec on ASE 1 */
    const uint8_t cfg_codec[] = {
        C3_ASCS_OP_CONFIG_CODEC, 0x01u, 0x01u,
        0x01u, 0x02u,                         /* Target latency=1, PHY=2M */
        0x06u, 0x00u, 0x00u, 0x00u, 0x00u,    /* LC3 */
        0x04u, 0x03u, 0x01u, 0x94u, 0x00u,    /* 4-byte config */
    };
    size_t rlen = c3_ascs_handle_cp(&srv, cfg_codec, sizeof(cfg_codec), rsp, sizeof(rsp), &changed);
    assert(rlen == 5u && rsp[0] == C3_ASCS_OP_CONFIG_CODEC && rsp[3] == C3_ASCS_RSP_SUCCESS);
    assert(changed == 0x01u && srv.ases[0].state == C3_ASCS_STATE_CODEC_CONFIGURED);
    assert(c3_ascs_encode_ase_state(&srv, 0u, state, sizeof(state)) == 29u);

    /* Enable before QoS -> Invalid ASE SM transition */
    const uint8_t enable_early[] = {C3_ASCS_OP_ENABLE, 0x01u, 0x01u, 0x00u};
    rlen = c3_ascs_handle_cp(&srv, enable_early, sizeof(enable_early), rsp, sizeof(rsp), &changed);
    assert(rlen == 5u && rsp[3] == C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION && changed == 0u);

    /* Config QoS on ASE 1 */
    const uint8_t cfg_qos[] = {
        C3_ASCS_OP_CONFIG_QOS, 0x01u, 0x01u,
        0x01u, 0x01u,                         /* CIG=1, CIS=1 */
        0x10u, 0x27u, 0x00u,                  /* 10000 us */
        0x00u, 0x02u,                         /* Unframed, 2M PHY */
        0x64u, 0x00u,                         /* Max SDU = 100 */
        0x02u,                                /* RTN = 2 */
        0x14u, 0x00u,                         /* Max latency = 20 ms */
        0x40u, 0x9Cu, 0x00u,                  /* Pres delay = 40000 us */
    };
    rlen = c3_ascs_handle_cp(&srv, cfg_qos, sizeof(cfg_qos), rsp, sizeof(rsp), &changed);
    assert(rlen == 5u && rsp[3] == C3_ASCS_RSP_SUCCESS && srv.ases[0].state == C3_ASCS_STATE_QOS_CONFIGURED);
    assert(c3_ascs_encode_ase_state(&srv, 0u, state, sizeof(state)) == 17u);

    /* Enable -> Update Metadata -> Start Ready -> Disable -> Release */
    const uint8_t enable_ok[] = {C3_ASCS_OP_ENABLE, 0x01u, 0x01u, 0x04u, 0x03u, 0x02u, 0x04u, 0x00u};
    rlen = c3_ascs_handle_cp(&srv, enable_ok, sizeof(enable_ok), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_SUCCESS && srv.ases[0].state == C3_ASCS_STATE_ENABLING);

    const uint8_t start_ready[] = {C3_ASCS_OP_RECEIVER_START_READY, 0x01u, 0x01u};
    rlen = c3_ascs_handle_cp(&srv, start_ready, sizeof(start_ready), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_SUCCESS && srv.ases[0].state == C3_ASCS_STATE_STREAMING);
    assert(c3_ascs_encode_ase_state(&srv, 0u, state, sizeof(state)) == 9u);

    const uint8_t disable[] = {C3_ASCS_OP_DISABLE, 0x01u, 0x01u};
    rlen = c3_ascs_handle_cp(&srv, disable, sizeof(disable), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_SUCCESS && srv.ases[0].state == C3_ASCS_STATE_QOS_CONFIGURED);

    const uint8_t release[] = {C3_ASCS_OP_RELEASE, 0x01u, 0x01u};
    rlen = c3_ascs_handle_cp(&srv, release, sizeof(release), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_SUCCESS && srv.ases[0].state == C3_ASCS_STATE_IDLE);

    /* Invalid opcode & invalid ASE ID */
    const uint8_t bad_op[] = {0x99u, 0x01u, 0x01u};
    rlen = c3_ascs_handle_cp(&srv, bad_op, sizeof(bad_op), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_UNSUPPORTED_OPCODE);

    const uint8_t bad_ase[] = {C3_ASCS_OP_DISABLE, 0x01u, 0x09u};
    rlen = c3_ascs_handle_cp(&srv, bad_ase, sizeof(bad_ase), rsp, sizeof(rsp), &changed);
    assert(rsp[3] == C3_ASCS_RSP_INVALID_ASE_ID);

    puts("LE Audio ASCS state machine (8 opcodes, responses, encodings): PASS");
    return 0;
}
