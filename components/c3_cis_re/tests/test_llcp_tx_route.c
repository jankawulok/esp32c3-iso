#include "c3_llcp_tx_route.h"
#include <assert.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0u; i < 4u; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

int main(void)
{
    uint8_t code[0x84] = {0};
    put32(code + 0x38u, 0x3c05f637u);
    put32(code + 0x4au, 0x23460613u);
    code[0x4e] = 0xb1; code[0x4f] = 0x48;
    put32(code + 0x6eu, 0x00944583u);
    put32(code + 0x76u, 0x031587b3u);
    put32(code + 0x80u, 0x00a7c783u);
    uint32_t address = 0xa5a5a5a5u;
    assert(!c3_llcp_tx_route_table(NULL, sizeof(code), &address));
    assert(!c3_llcp_tx_route_table(code, sizeof(code) - 1u, &address));
    assert(address == 0xa5a5a5a5u);
    assert(c3_llcp_tx_route_table(code, sizeof(code), &address));
    assert(address == 0x3c05f234u);
    /* Linker rounding makes negative ADDI immediates possible. */
    put32(code + 0x38u, 0x3c060637u);
    put32(code + 0x4au, 0x83460613u);
    assert(c3_llcp_tx_route_table(code, sizeof(code), &address));
    assert(address == 0x3c05f834u);
    const unsigned positions[] = {0x38, 0x4a, 0x4e, 0x6e, 0x76, 0x80};
    for (unsigned i = 0u; i < sizeof(positions) / sizeof(positions[0]); ++i) {
        code[positions[i]] ^= 1u;
        address = 0xa5a5a5a5u;
        assert(!c3_llcp_tx_route_table(code, sizeof(code), &address));
        assert(address == 0xa5a5a5a5u);
        code[positions[i]] ^= 1u;
    }
    return 0;
}
