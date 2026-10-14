#pragma once
#include "c3_bis_sdu_queue.h"
/* Task-only two-BIS BN1 router. All timestamps use the common BIG reference.
 * Owns independent duplicate/loss state; caller serializes offer/poll. */
typedef struct {
    c3_bis_sdu_queue_t queue[2];
    uint16_t frame_bytes;
    uint32_t accepted[2],duplicates[2],late[2],stale[2],rejected[2];
    uint32_t valid[2],lost[2],recovered[2];
    bool active;
} c3_bis_dual_t;
typedef struct {
    c3_bis_sdu_slot_t channel[2];
    uint64_t anchor_hus;
} c3_bis_dual_pair_t;
bool c3_bis_dual_init(c3_bis_dual_t *,uint16_t frame_bytes,uint32_t delay_us);
c3_bis_sdu_offer_t c3_bis_dual_offer(c3_bis_dual_t *,uint8_t bis_index,
    uint16_t counter,uint64_t anchor_hus,uint64_t now_hus,uint8_t copy_index,
    const uint8_t *payload,uint8_t length);
bool c3_bis_dual_poll(c3_bis_dual_t *,uint64_t now_hus,c3_bis_dual_pair_t *);

#include "c3_bis_sdu_view.h"
/* Borrowed paired encoded views; both use the common BIG reference. No native
 * API, decode or allocation. Output unchanged on malformed pair/timing. */
bool c3_bis_dual_view(const c3_bis_dual_pair_t *,const c3_bis_timing_t *,
    c3_bis_receiver_frame_t out[2]);
