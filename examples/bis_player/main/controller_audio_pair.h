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
/* Worker-owned fixed window. No scheduler/decoder state or borrowed pointers. */
int controller_pair_offer(controller_pair_window_t *,uint8_t bis,uint64_t counter,
    const uint8_t *data,unsigned length);
uint8_t controller_pair_take(controller_pair_window_t *,controller_pair_t *);
