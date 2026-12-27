#pragma once

#include "c3_bis_sdu_view.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SPEAKER_PAIR_SLOTS      4u
#define SPEAKER_PAIR_MAX_BYTES  200u
#define SPEAKER_PAIR_MASK       ((UINT64_C(1) << 39) - 1u)
#define SPEAKER_PAIR_DEADLINE_US 9000LL
#define SPEAKER_PAIR_MAX_PLC_GAP 8u

typedef struct {
    uint64_t counter;
    int64_t first_seen_us;
    uint8_t mask;
    uint16_t length[2];
    uint8_t data[2][SPEAKER_PAIR_MAX_BYTES];
} speaker_pair_slot_t;

typedef struct {
    uint8_t channels;
    uint8_t single_bis;
    uint16_t sdu_bytes;
    bool active;
    uint64_t next_counter;
    uint64_t last_delivered_counter;
    int64_t deadline_us;
    speaker_pair_slot_t slots[SPEAKER_PAIR_SLOTS];
} speaker_stream_pair_t;

typedef bool (*speaker_stream_can_deliver_fn)(void);
typedef void (*speaker_stream_deliver_fn)(const c3_bis_receiver_frame_t *frames, uint8_t channels);

void speaker_stream_pair_reset(speaker_stream_pair_t *w,
                               uint8_t channels,
                               uint8_t single_bis,
                               uint16_t sdu_bytes);

void speaker_stream_pair_offer(speaker_stream_pair_t *w,
                               uint8_t bis,
                               uint64_t counter,
                               const uint8_t *data,
                               uint16_t length,
                               int64_t now_us,
                               speaker_stream_can_deliver_fn can_deliver,
                               speaker_stream_deliver_fn deliver);

void speaker_stream_pair_flush(speaker_stream_pair_t *w,
                               int64_t now_us,
                               speaker_stream_can_deliver_fn can_deliver,
                               speaker_stream_deliver_fn deliver);

#ifdef __cplusplus
}
#endif
