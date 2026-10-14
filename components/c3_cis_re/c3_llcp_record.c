#include "c3_llcp_record.h"

#include <string.h>

bool c3_llcp_build_rsp_record(const c3_cis_rsp_params_t *params,
                             uint32_t ack_address, void *record,
                             size_t record_size)
{
    uint8_t wire[C3_CIS_RSP_CTR_DATA_SIZE];
    if (record == NULL || record_size < C3_LLCP_RSP_RECORD_SIZE ||
        ((uintptr_t)record & 3u) != 0u ||
        !c3_cis_encode_rsp_ctr_data(params, wire, sizeof(wire))) {
        return false;
    }
    uint8_t *bytes = record;
    memset(bytes, 0, C3_LLCP_RSP_RECORD_SIZE);
    for (unsigned i = 0u; i < 4u; ++i) {
        bytes[4u + i] = (uint8_t)(ack_address >> (8u * i));
    }
    bytes[8] = 9u;
    bytes[9] = 0x20u;
    memcpy(bytes + 10u, wire, sizeof(wire));
    return true;
}
