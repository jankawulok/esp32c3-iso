#include "c3_bis_channel.h"
#include <stddef.h>
#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_attr.h"
#define C3_CHANNEL_IRAM IRAM_ATTR
#else
#define C3_CHANNEL_IRAM
#endif
/* Core Vol6 PartB4.5.8.3. Cross-check: Zephyr lll_chan.c (Apache-2.0),
 * including published Core sample vectors. No private controller ABI. */
static uint8_t C3_CHANNEL_IRAM reverse(uint8_t value)
{
    value = ((value & 0x55u) << 1) | ((value >> 1) & 0x55u);
    value = ((value & 0x33u) << 2) | ((value >> 2) & 0x33u);
    return (value << 4) | (value >> 4);
}
static uint16_t C3_CHANNEL_IRAM step(uint16_t prn, uint16_t id)
{
    uint16_t perm = ((uint16_t)reverse(prn >> 8) << 8) | reverse(prn);
    return (uint16_t)(17u * perm + id);
}
bool C3_CHANNEL_IRAM c3_bis_channel_event(c3_bis_channel_t *state, const uint8_t map[5],
                          uint32_t aa, uint16_t counter, uint8_t *channel)
{
    if (!state || !map || !channel || (map[4] & 0xe0u)) return false;
    c3_bis_channel_t next = {0};
    for (unsigned ch = 0; ch < 37; ++ch)
        if (map[ch / 8] & (1u << (ch % 8))) next.used[next.count++] = ch;
    if (next.count < 2) return false;
    next.id = (uint16_t)aa ^ (uint16_t)(aa >> 16);
    next.prn = counter ^ next.id;
    for (unsigned i = 0; i < 3; ++i) next.prn = step(next.prn, next.id);
    uint16_t e = next.prn ^ next.id;
    unsigned unmapped = e % 37u;
    next.index = (uint32_t)next.count * e >> 16;
    for (unsigned i = 0; i < next.count; ++i)
        if (next.used[i] == unmapped) { next.index = i; break; }
    *channel = next.used[next.index];
    *state = next;
    return true;
}
bool C3_CHANNEL_IRAM c3_bis_channel_next(c3_bis_channel_t *state, uint8_t *channel)
{
    if (!state || !channel || state->count < 2 || state->count > 37 ||
        state->index >= state->count) return false;
    unsigned n = state->count;
    unsigned x = n > 5 ? n - 5 : 0;
    unsigned y = n > 10 ? (n - 10) / 2 : 0;
    if (x > 3) x = 3;
    if (y > 11) y = 11;
    unsigned d = x > y ? x : y;
    if (d < 1) d = 1;
    unsigned range = n + 1 > 2 * d ? n + 1 - 2 * d : 0;
    state->prn = step(state->prn, state->id);
    unsigned e = state->prn ^ state->id;
    state->index = (state->index + d + ((e * range) >> 16)) % n;
    *channel = state->used[state->index];
    return true;
}
