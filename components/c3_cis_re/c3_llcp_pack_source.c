#include "c3_llcp_pack_source.h"

#include <string.h>

bool c3_llcp_prepare_rsp_pack_source(const c3_cis_rsp_params_t *params,
                                     void *source, size_t source_size)
{
    uint8_t wire[C3_CIS_RSP_CTR_DATA_SIZE];
    uint8_t *bytes = source;

    if (source == NULL || source_size < C3_LLCP_PACK_SOURCE_SIZE ||
        ((uintptr_t)source & 3u) != 0u ||
        !c3_cis_encode_rsp_ctr_data(params, wire, sizeof(wire))) {
        return false;
    }

    /* B consumes one byte; each D aligns to four and consumes four source
     * bytes while emitting three; H aligns to two and consumes/emits two.
     * See notes/llcp_pack_source.md for instruction and relocation evidence. */
    memset(bytes, 0, C3_LLCP_PACK_SOURCE_SIZE);
    bytes[0] = 0x20u;
    memcpy(bytes + 4u, wire, 3u);
    memcpy(bytes + 8u, wire + 3u, 3u);
    memcpy(bytes + 12u, wire + 6u, 2u);
    return true;
}
