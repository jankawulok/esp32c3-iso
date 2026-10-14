#include "c3_rx_record_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned get16(const uint8_t *p) { return p[0] | ((unsigned)p[1] << 8); }
int main(void)
{
    uint8_t prior[90], out[90], saved[90];
    for (unsigned i = 0; i < 90; ++i) prior[i] = (uint8_t)(i * 17 + 3);
    assert(c3_rx_record_re_dtm_plan(prior, 23, 1, 0, out));
    assert(get16(out) == 0x009d && get16(out + 4) == 0x1004);
    assert(get16(out + 12) == 0x4129 && get16(out + 14) == 0x7176);
    assert(get16(out + 16) == 0x5555 && get16(out + 18) == 0x0055);
    assert(get16(out + 26) == 0x8026 && get16(out + 40) == 255);
    assert(get16(out + 42) == 0);
    assert((out[22] & 63) == 23 && (out[22] & 192) == (prior[22] & 192));
    for (unsigned i = 0; i < 90; ++i) {
        bool changed = i < 2 || (i >= 4 && i < 6) || (i >= 12 && i < 20) ||
                       i == 22 || (i >= 26 && i < 28) ||
                       (i >= 40 && i < 44) || (i >= 74 && i < 80);
        if (!changed) assert(out[i] == prior[i]);
    }
    assert(get16(out + 74) == 0 && get16(out + 76) == 0 && get16(out + 78) == 0);
    memcpy(saved, out, sizeof out);
    assert(!c3_rx_record_re_dtm_plan(prior, 64, 0, 0, out));
    assert(!c3_rx_record_re_dtm_plan(prior, 0, 2, 0, out));
    assert(!c3_rx_record_re_dtm_plan(prior, 0, 0, 2, out));
    assert(!c3_rx_record_re_dtm_plan(NULL, 0, 0, 0, out));
    assert(memcmp(saved, out, sizeof out) == 0);
    /* Exact alias is safe and must preserve unknown fields. */
    memcpy(out, prior, sizeof out);
    assert(c3_rx_record_re_dtm_plan(out, 63, 0, 1, out));
    assert(get16(out) == 0x005d && (out[22] & 63) == 63);
    assert(out[28] == prior[28] && out[29] == prior[29]);
    puts("reconstructed RX record store/preservation tests PASS");
}
