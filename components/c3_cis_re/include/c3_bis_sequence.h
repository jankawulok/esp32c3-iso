#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component task policy for the current BN1/one-SDU-per-event fixture.
 * Counter is a low16-bit label, not a full BIS payload counter. */
typedef enum { C3_BIS_SEQUENCE_FORWARD, C3_BIS_SEQUENCE_DUPLICATE,
               C3_BIS_SEQUENCE_STALE } c3_bis_sequence_result_t;
c3_bis_sequence_result_t c3_bis_sequence_check(bool seen, uint16_t previous,
                                             uint16_t current, uint16_t *missing);

/* Receiver-generated SDU numbering for BN1, one SDU per ISO event. First
 * observed SDU is zero; gaps and low16 wrap are preserved. This is a local
 * sequence origin, not a recovered transmitter HCI sequence number.
 * One owner task; reset by zero initialization on channel bind. */
typedef struct {
    bool seen;
    uint16_t first, previous;
} c3_bis_sdu_sequence_t;
bool c3_bis_sdu_sequence_next(c3_bis_sdu_sequence_t *state,
                              uint16_t counter, uint16_t *sequence);

/* Delivery admission owned by one normal task. Rejected duplicate/stale labels
 * leave state unchanged. Zero-initialize per session; no payload ownership. */
typedef struct { bool seen; uint16_t previous; } c3_bis_delivery_sequence_t;
c3_bis_sequence_result_t c3_bis_delivery_sequence_accept(
    c3_bis_delivery_sequence_t *, uint16_t counter, uint16_t *missing);
