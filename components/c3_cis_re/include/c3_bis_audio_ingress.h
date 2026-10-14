#pragma once
#include "c3_bis_sdu_task.h"
/* Owner-task admission of already CRC-qualified unencrypted BIS audio records.
 * No codec, clock read, allocation or logging. Payload is copied by fixed worker
 * queue on success; caller retains it. expected_length comes from BASE/profile.
 * Accepted includes duplicate copies: worker performs event recovery/dedup. */
typedef enum { C3_BIS_AUDIO_REJECTED, C3_BIS_AUDIO_QUEUED,
               C3_BIS_AUDIO_BACKPRESSURE } c3_bis_audio_offer_t;
c3_bis_audio_offer_t c3_bis_audio_offer(uint8_t header,const uint8_t *payload,
    unsigned length,unsigned expected_length,uint16_t counter,uint64_t anchor_hus,
    uint8_t subevent);
