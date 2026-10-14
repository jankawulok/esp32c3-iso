#include <assert.h>
#include "c3_bis_channel.h"
int main(void)
{
    const uint8_t full[5] = {255,255,255,255,31};
    const uint8_t sparse[5] = {6,0,0,0,0};
    const uint8_t expected[2][4] = {{25,1,16,36},{20,36,12,34}};
    c3_bis_channel_t state;
    uint8_t ch;
    for (unsigned event = 0; event < 2; ++event) {
        assert(c3_bis_channel_event(&state, full, 0x305f, event, &ch));
        assert(ch == expected[event][0]);
        for (unsigned sub = 1; sub < 4; ++sub) {
            assert(c3_bis_channel_next(&state, &ch));
            assert(ch == expected[event][sub]);
        }
    }
    /* Core sparse two-channel sample, event11. */
    assert(c3_bis_channel_event(&state, sparse, 0x305f, 11, &ch));
    assert(ch == 1);
    for (unsigned sub = 0; sub < 8; ++sub) {
        assert(c3_bis_channel_next(&state, &ch));
        assert(ch == (sub % 2 ? 1 : 2));
    }
    const uint8_t invalid[5] = {1,0,0,0,0};
    assert(!c3_bis_channel_event(&state, invalid, 0, 0, &ch));
    /* Concrete regression for the observed31/32 channel boundary. */
    const uint8_t high[5] = {0,0,0,0x80,0x11}; /* 31,32,36 */
    unsigned seen = 0;
    for (unsigned event = 0; event < 1024; ++event) {
        assert(c3_bis_channel_event(&state, high, 0x305f, event, &ch));
        for (unsigned sub = 0; sub < 3; ++sub) {
            assert(ch == 31 || ch == 32 || ch == 36);
            seen |= ch == 31 ? 1u : ch == 32 ? 2u : 4u;
            assert(c3_bis_channel_next(&state, &ch));
        }
    }
    assert(seen == 7u);
    return 0;
}
