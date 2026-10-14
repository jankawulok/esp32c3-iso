#include "c3_rx_record_re.h"
#include "c3_program_re.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t env[44] = {0}, prior[32], hw[16] = {0}, sw[16] = {0};
    memset(prior, 0xa5, sizeof prior);
    /* Copied env: coarse1000, duration2500HUS, priority5, pending state0. */
    env[4] = 0xe8; env[5] = 3;
    env[16] = 0xc4; env[17] = 9; env[22] = 5;
    c3_rx_start_re_plan_t out = {0}, saved;
    assert(c3_rx_record_re_start_plan(0x129d, env, prior, 0x40001028,
                                     0, 1, &out));
    assert(out.record_control == 0x125d);
    /* Expected bytes from ROM stores40029e04..30. Untouched stack-image
     * bytes are preserved sentinels, not a guessed native initialization. */
    const uint8_t expected[32] = {
        0x28,0x10,0x00,0x40, 0xe8,0x03,0,0, 0,0,0,0,
        0xc4,0x09,0,0, 0,0,0,0, 5,0,0,15, 0,0,0,0xa5,
        0,0xa5,0xa5,0xa5
    };
    assert(memcmp(out.program, expected, 32) == 0);
    c3_program_re_push_t push;
    assert(c3_program_re_push_plan(out.program, hw, sw, 0, 0, 0,
                                   999, 998, 0, &push));
    assert(push.ble.submit && push.producer_after == 1);
    assert(push.ble.hardware[8] == 0 && push.ble.hardware[9] == 2);
    assert(push.ble.hardware[14] == 0 && push.ble.hardware[15] == 15);
    saved = out;
    env[42] = 1;
    assert(!c3_rx_record_re_start_plan(29, env, prior, 1, 0, 0, &out));
    env[42] = 0;
    assert(!c3_rx_record_re_start_plan(28, env, prior, 1, 0, 0, &out));
    assert(!c3_rx_record_re_start_plan(29, env, prior, 0, 0, 0, &out));
    assert(!c3_rx_record_re_start_plan(29, env, prior, 1, 2, 0, &out));
    env[7] = 0x10;
    assert(!c3_rx_record_re_start_plan(29, env, prior, 1, 0, 0, &out));
    assert(out.record_control == saved.record_control &&
           memcmp(out.program, saved.program, 32) == 0);
    puts("reconstructed RX start/producer composition tests PASS");
}
