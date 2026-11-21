#pragma once
#include <stdbool.h>
#include <stdint.h>
#define C3_BIS_SDU_SLOTS 4u
#define C3_BIS_SDU_BYTES 200u
_Static_assert(C3_BIS_SDU_BYTES<=255u,"SDU length stored in uint8_t");
#define C3_BIS_SDU_CLOCK_WRAP (UINT64_C(0x10000000) * 625u)
/* Task-only, one unframed BN1 SDU per10ms event. Component records, not ABI.
 * HUS timestamps are local controller references, not presentation timestamps. */
typedef struct {
    uint16_t counter;
    uint8_t length, subevent;
    bool valid;
    uint8_t payload[C3_BIS_SDU_BYTES];
} c3_bis_sdu_slot_t;
typedef struct {
    uint16_t offered, cursor;
    uint8_t copy;
    uint64_t anchor_hus, cursor_hus, now_hus;
} c3_bis_sdu_window_receipt_t;
typedef struct {
    bool active;
    uint16_t next;
    uint32_t delay_hus;
    uint64_t anchor_hus;
    uint32_t phase_rejected, window_rejected, slot_rejected;
    c3_bis_sdu_window_receipt_t first_window_reject, worst_window_reject;
    c3_bis_sdu_slot_t slots[C3_BIS_SDU_SLOTS];
} c3_bis_sdu_queue_t;
typedef enum { C3_BIS_SDU_ACCEPTED, C3_BIS_SDU_DUPLICATE,
    C3_BIS_SDU_STALE, C3_BIS_SDU_LATE, C3_BIS_SDU_REJECTED,
    C3_BIS_SDU_LATE_DUPLICATE } c3_bis_sdu_offer_t;
bool c3_bis_sdu_queue_init(c3_bis_sdu_queue_t *q, uint32_t delay_us);
c3_bis_sdu_offer_t c3_bis_sdu_queue_offer(c3_bis_sdu_queue_t *q,
    uint16_t counter, uint64_t anchor_hus, uint64_t now_hus,
    uint8_t subevent, const uint8_t *payload, uint8_t length);
/* Emit at most one interval per call, even during a prolonged task stall.
 * Missing SDU emits valid=false and length=0 without waiting for a new packet.
 * Caller chooses bounded catch-up policy and copies/consumes output immediately. */
bool c3_bis_sdu_queue_poll(c3_bis_sdu_queue_t *q, uint64_t now_hus,
                          c3_bis_sdu_slot_t *out, uint64_t *reference_hus);
