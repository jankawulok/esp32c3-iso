#pragma once
#include "c3_bis_timing.h"
/* Owned task-side copy. Payload storage belongs to this value. */
typedef struct {
    c3_bis_sdu_slot_t sdu;
    uint64_t anchor_hus, sync_hus, presentation_hus;
} c3_bis_sdu_delivery_t;
typedef struct {
    const uint8_t *payload;
    uint16_t length;
    uint16_t event_counter; /* BN1 transport counter; not yet native SDU seq_num */
    bool valid;
    uint8_t selected_subevent;
    uint64_t anchor_hus;
    uint64_t sync_hus;
    uint64_t presentation_hus;
    /* Times are estimated controller half-us modulo controller wrap. The
     * official adapter derives TS from anchor plus admitted BIG sync delay,
     * normalizing selected BIS2 and extending controller wrap. Accuracy still
     * inherits the estimated radio anchor. */
} c3_bis_receiver_frame_t;
/* Borrowed view of an owned delivery. Payload remains valid only while the
 * delivery is alive and unchanged. Invalid shapes are refused without writing
 * output. Counter/times retain local semantics; no native ISO metadata mapping. */
bool c3_bis_sdu_view(const c3_bis_sdu_delivery_t *delivery,
                     c3_bis_receiver_frame_t *out);
