#include "c3_llcp_tx_route.h"

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool c3_llcp_tx_route_table(const void *code, size_t size, uint32_t *address)
{
    if (code == NULL || address == NULL || size < 0x84u) return false;
    const uint8_t *bytes = code;
    uint32_t upper = read32(bytes + 0x38u);
    uint32_t lower = read32(bytes + 0x4au);
    /* lui a2; addi a2,a2; li a7,12; lbu a1,9(s0);
     * mul a5,a1,a7; lbu a5,10(a5). Addresses vary, operands must not. */
    if ((upper & 0xfffu) != 0x637u ||
        (lower & 0xfffffu) != 0x60613u ||
        bytes[0x4eu] != 0xb1u || bytes[0x4fu] != 0x48u ||
        read32(bytes + 0x6eu) != UINT32_C(0x00944583) ||
        read32(bytes + 0x76u) != UINT32_C(0x031587b3) ||
        read32(bytes + 0x80u) != UINT32_C(0x00a7c783)) return false;
    uint32_t immediate = lower >> 20;
    int32_t signed_immediate = immediate < 0x800u ? (int32_t)immediate :
                                                    (int32_t)immediate - 4096;
    uint32_t table = (upper & UINT32_C(0xfffff000)) + (uint32_t)signed_immediate;
    /* C3 flash read-only mapping envelope; not proof of a valid live table. */
    if (table < UINT32_C(0x3c000000) || table > UINT32_C(0x3c7ffe5c) ||
        (table & 3u) != 0u) return false;
    *address = table;
    return true;
}
