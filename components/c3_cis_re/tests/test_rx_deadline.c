#include "c3_rx_deadline.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    uint32_t d = 99;
    assert(c3_rx_deadline_delay_us(100, 100, 103, 100, 1000, &d) && d == 1938);
    assert(c3_rx_deadline_delay_us(101, 100, 103, 100, 1000, &d) && d == 1625);
    assert(c3_rx_deadline_delay_us(0x0ffffffe, 100, 1, 100, 1000, &d) && d == 1938);
    /* Captured early-request point: now74us after anchor leaves926us. */
    assert(c3_rx_deadline_delay_us(6239, 247, 6239, 99, 1000, &d) && d == 926);
    assert(c3_rx_deadline_delay_us(0, 100, 0x0fffffff, 100, 1000, &d) && d == 688);
    assert(c3_rx_deadline_delay_us(0, 0, 0x0fffffe6, 624, 8000, &d) && d == 187);
    d = 99;
    assert(!c3_rx_deadline_delay_us(103, 225, 100, 100, 1000, &d));
    assert(!c3_rx_deadline_delay_us(100, 100, 200, 100, 1000, &d));
    assert(!c3_rx_deadline_delay_us(100, 625, 103, 100, 1000, &d));
    assert(!c3_rx_deadline_delay_us(100, 100, 103, 100, 8001, &d));
    assert(d == 99);
    puts("anchor-relative deadline wrap/expiry tests PASS");
}
