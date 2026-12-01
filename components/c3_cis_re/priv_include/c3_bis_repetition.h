#ifndef C3_BIS_REPETITION_H
#define C3_BIS_REPETITION_H
#include <stdbool.h>
#include <stdint.h>
/* Public Core6.1 Vol6 PartB4.4.6.6, no controller ABI.
 * subevent is1-based. Counter output is low39 bits, same for repetitions.
 * PTO ignored when IRC=NSE/BN. No CRC validation, dedup or radio scheduling. */
bool c3_bis_subevent_payload(uint64_t event_counter, uint8_t bn,
    uint8_t nse, uint8_t irc, uint8_t pto, uint8_t subevent,
    uint64_t *payload_counter, uint16_t *future_events);
/* One caller-owned current payload, BN1 immediate repetitions only.
 * Caller begins once per identity and supplies independently qualified CRC
 * validity. No RF status interpretation, payload storage, or concurrency. */
typedef struct {
    uint64_t payload_counter;
    uint8_t bis, opportunities, seen, valid;
    bool delivered, active;
} c3_bis_copy_gate_t;
typedef enum {
    C3_BIS_COPY_REJECTED, C3_BIS_COPY_INVALID,
    C3_BIS_COPY_DELIVER, C3_BIS_COPY_DUPLICATE
} c3_bis_copy_result_t;
bool c3_bis_copy_begin(c3_bis_copy_gate_t *gate, uint8_t bis,
    uint64_t payload_counter, uint8_t opportunities);
c3_bis_copy_result_t c3_bis_copy_observe(c3_bis_copy_gate_t *gate,
    uint8_t bis, uint64_t payload_counter, uint8_t subevent, bool crc_valid);
#endif
