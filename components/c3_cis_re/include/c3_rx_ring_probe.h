#pragma once
#include <stdint.h>
#if C3_CIS_RE_RX_RING_PROBE
typedef struct {
    uint16_t head, status, tag;
    uint8_t cursor, refill, producer, valid;
} c3_rx_ring_sample_t;
void c3_rx_ring_probe_init(void);
c3_rx_ring_sample_t c3_rx_ring_probe_sample(void);
void c3_rx_ring_probe_record(unsigned kind, uintptr_t argument, uintptr_t result,
    c3_rx_ring_sample_t before);
void c3_rx_ring_probe_log(void);
#if C3_CIS_RE_RX_RING_RECHECK
void c3_rx_ring_probe_recheck(uintptr_t activity, uintptr_t result);
#endif
#endif
