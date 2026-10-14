#pragma once
#include "c3_bis_dual.h"
#include "c3_bis_sequence.h"
/* Serialized task-side encoded service. Dual storage is supplied fixed storage;
 * single storage remains the existing fixed SDU worker. No decoder or heap.
 * All referenced storage/context survives until confirmed retirement. */
typedef bool (*c3_bis_encoded_submit_t)(uint16_t,uint64_t,uint8_t,const uint8_t *,uint8_t,void *);
typedef struct {
    c3_bis_dual_t *dual;
    c3_bis_delivery_sequence_t sequence;
    c3_bis_timing_t timing;
    c3_bis_encoded_submit_t submit;
    void *context;
    uint16_t frame_bytes;
    uint8_t first_bis,channels;
    bool ready;
} c3_bis_encoded_t;
typedef enum { C3_BIS_ENCODED_ACCEPTED, C3_BIS_ENCODED_DUPLICATE,
    C3_BIS_ENCODED_STALE, C3_BIS_ENCODED_LATE, C3_BIS_ENCODED_REJECTED,
    C3_BIS_ENCODED_BACKPRESSURE } c3_bis_encoded_offer_t;
bool c3_bis_encoded_init(c3_bis_encoded_t *,uint8_t first_bis,uint8_t channels,
    uint16_t bytes,const c3_bis_timing_t *,uint32_t delay_us,c3_bis_dual_t *,
    c3_bis_encoded_submit_t,void *context);
/* Input was already CRC/header/identity admitted. Copies are never retained by
 * the caller; dual queue/worker copies them. Single duplicate recovery remains
 * in the worker. now_hus is used only for dual deadline admission. */
c3_bis_encoded_offer_t c3_bis_encoded_offer(c3_bis_encoded_t *,uint8_t bis,
    uint16_t counter,uint64_t anchor_hus,uint64_t now_hus,uint8_t copy,
    const uint8_t *,uint16_t bytes);
bool c3_bis_encoded_pair_take(c3_bis_encoded_t *,uint64_t now_hus,c3_bis_dual_pair_t *);
/* Single worker-delivery shape/sequence admission. False leaves outputs/state
 * unchanged. Duplicate/stale returns true but does not advance the sequence;
 * borrowed view commits only for a forward delivery. No callback dispatch. */
bool c3_bis_encoded_admit(c3_bis_encoded_t *,const c3_bis_sdu_delivery_t *,
    c3_bis_receiver_frame_t *,c3_bis_sequence_result_t *,uint16_t *missing);

/* Task-owned dual queued valid-copy count; no future PLC-only intervals. Single
 * worker pending/output is governed by its separate restart receipt. */
unsigned c3_bis_encoded_dual_pending(const c3_bis_encoded_t *);
