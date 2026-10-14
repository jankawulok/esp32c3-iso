#include "c3_llcp_record.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    _Alignas(4) uint8_t bytes[28];
    const c3_cis_rsp_params_t params = {0x123456u, 0xabcdefu, 0x789au};
    const uint8_t expected[21] = {
        0, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 9, 0x20,
        0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x9a, 0x78, 0, 0, 0,
    };
    memset(bytes, 0xa5, sizeof(bytes));
    assert(!c3_llcp_build_rsp_record(NULL, 0u, bytes, sizeof(bytes)));
    assert(!c3_llcp_build_rsp_record(&params, 0u, NULL, sizeof(bytes)));
    assert(!c3_llcp_build_rsp_record(&params, 0u, bytes, 20u));
    assert(!c3_llcp_build_rsp_record(&params, 0u, bytes + 1u, 24u));
    c3_cis_rsp_params_t invalid = params;
    invalid.cis_offset_min_us = 499u;
    assert(!c3_llcp_build_rsp_record(&invalid, 0u, bytes, sizeof(bytes)));
    for (unsigned i = 0; i < sizeof(bytes); ++i) assert(bytes[i] == 0xa5u);
    assert(c3_llcp_build_rsp_record(&params, 0x12345678u, bytes, sizeof(bytes)));
    assert(memcmp(bytes, expected, sizeof(expected)) == 0);
    for (unsigned i = 21u; i < sizeof(bytes); ++i) assert(bytes[i] == 0xa5u);
    assert(c3_llcp_build_rsp_record(&params, 0u, bytes, sizeof(bytes)));
    for (unsigned i = 0; i < 8u; ++i) assert(bytes[i] == 0u);
    return 0;
}
