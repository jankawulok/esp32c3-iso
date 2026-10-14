#include "c3_llcp_pack_source.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    _Alignas(4) uint8_t storage[C3_LLCP_PACK_SOURCE_SIZE + 4u];
    const c3_cis_rsp_params_t params = {0x123456u, 0xabcdefu, 0x789au};
    const uint8_t expected[14] = {
        0x20, 0, 0, 0, 0x56, 0x34, 0x12, 0,
        0xef, 0xcd, 0xab, 0, 0x9a, 0x78,
    };
    c3_cis_rsp_params_t invalid = params;

    memset(storage, 0xa5, sizeof(storage));
    assert(!c3_llcp_prepare_rsp_pack_source(&params, storage + 1u, 48u));
    assert(!c3_llcp_prepare_rsp_pack_source(&params, storage, 47u));
    assert(!c3_llcp_prepare_rsp_pack_source(&params, NULL, 48u));
    assert(!c3_llcp_prepare_rsp_pack_source(NULL, storage, 48u));
    invalid.cis_offset_min_us = 499u;
    assert(!c3_llcp_prepare_rsp_pack_source(&invalid, storage, 48u));
    for (size_t i = 0; i < sizeof(storage); ++i) {
        assert(storage[i] == 0xa5u);
    }
    assert(c3_llcp_prepare_rsp_pack_source(&params, storage, sizeof(storage)));
    assert(memcmp(storage, expected, sizeof(expected)) == 0);
    for (size_t i = sizeof(expected); i < 48u; ++i) {
        assert(storage[i] == 0u);
    }
    for (size_t i = 48u; i < sizeof(storage); ++i) {
        assert(storage[i] == 0xa5u);
    }
    return 0;
}
