#pragma once
#include "c3_native_receiver.h"
#include "c3_bis_encoded.h"
/* Owner after profile setup; bind existing worker or caller's fixed dual queue.
 * Single submit goes through the existing fixed worker; lifecycle unchanged. */
esp_err_t c3_native_receiver_encoded_init(c3_bis_encoded_t *,const c3_bis_timing_t *,
    uint16_t frame_bytes,c3_bis_dual_t *dual_storage);
esp_err_t c3_native_receiver_encoded_offer(c3_bis_encoded_t *,uint16_t counter,
    uint64_t anchor_hus,uint64_t now_hus,const uint8_t *,uint16_t bytes,
    c3_bis_encoded_offer_t *);
/* Single delivery: public ISO dispatch precedes the optional existing receiver
 * observer. The observer must not dispatch the same frame through ISO again. */
esp_err_t c3_native_receiver_encoded_deliver(c3_bis_encoded_t *,
    const c3_bis_sdu_delivery_t *,c3_bis_sequence_result_t *,uint16_t *missing);
/* Dual delivery: at most one pair; available=false means no deadline yet.
 * Borrowed views refer to caller pair storage until the next overwrite. */
esp_err_t c3_native_receiver_encoded_pair(c3_bis_encoded_t *,uint64_t now_hus,
    c3_bis_dual_pair_t *,c3_bis_receiver_frame_t views[2],bool *available);
