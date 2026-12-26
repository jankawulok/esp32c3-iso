#pragma once
#include <stdbool.h>
#include <stdint.h>
#define CONTROLLER_PAIR_SLOTS 8u
#define CONTROLLER_PAIR_MAX_BYTES 128u
#define CONTROLLER_PAIR_MASK ((UINT64_C(1)<<39)-1u)
typedef struct {
    uint64_t counter;
    uint8_t mask,length[2],data[2][CONTROLLER_PAIR_MAX_BYTES];
} controller_pair_t;
typedef struct {
    uint64_t next;
    uint8_t frame_bytes;
    bool active;
    controller_pair_t slots[CONTROLLER_PAIR_SLOTS];
} controller_pair_window_t;
/* Timed I2S startup lead thresholds (half-microseconds, 10 ms / 48 kHz stereo):
 * - Pre-decode minimum (14000 hus = 7.0 ms): rejects frames that cannot finish
 *   stereo LC3 decode (~2.5..4.5 ms across 48..96 kbps) before the I2S runway,
 *   while admitting B2c2 arrival at pres_delay=10 ms (~19600 hus = 9.8 ms).
 * - Post-decode minimum (8500 hus = 4.25 ms): c3_playout_start_target()
 *   single-frame floor (8000 hus = 4.0 ms) + 500 hus (0.25 ms) task handoff
 *   margin; guarantees Frame 1 arrives at <= T_pres(0) + 6.0 ms (>= 2.0 ms
 *   ahead of REFILL_GRACE_US = 8.0 ms and >= 4.0 ms ahead of 10 ms DMA end).
 * - Upper horizon (70000 hus = 35.0 ms): matches c3_playout_start_target(). */
#define BIS_AUDIO_START_MIN_LEAD_HUS     14000u
#define BIS_AUDIO_START_MIN_POST_DEC_HUS  8500u
#define BIS_AUDIO_START_MAX_LEAD_HUS     70000u
static inline bool controller_start_lead_too_late(uint64_t lead_hus, uint64_t wrap_hus)
{
    return lead_hus < BIS_AUDIO_START_MIN_LEAD_HUS || lead_hus >= wrap_hus / 2u;
}
static inline bool controller_start_lead_admitted(uint64_t lead_hus)
{
    return lead_hus >= BIS_AUDIO_START_MIN_LEAD_HUS && lead_hus <= BIS_AUDIO_START_MAX_LEAD_HUS;
}
static inline bool controller_start_post_decode_on_time(uint64_t lead_after_hus, uint64_t wrap_hus)
{
    return lead_after_hus >= BIS_AUDIO_START_MIN_POST_DEC_HUS && lead_after_hus < wrap_hus / 2u;
}
/* Worker-owned fixed window. No scheduler/decoder state or borrowed pointers. */
int controller_pair_offer(controller_pair_window_t *,uint8_t bis,uint64_t counter,
    const uint8_t *data,unsigned length);
uint8_t controller_pair_take(controller_pair_window_t *,controller_pair_t *);
