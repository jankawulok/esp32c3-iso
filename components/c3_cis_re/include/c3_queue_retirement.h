#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Component observation format, not a native controller structure. */
typedef struct {
    uint8_t consumer, producer, count, valid;
} c3_queue_retirement_t;

static inline __attribute__((always_inline)) bool c3_queue_retirement_matches(c3_queue_retirement_t before,
                                               c3_queue_retirement_t after)
{
    return before.consumer < 16u && before.producer < 16u &&
        before.count > 0u && before.count <= 16u && before.valid == 1u &&
        before.producer == ((before.consumer + before.count) & 15u) &&
        after.consumer == ((before.consumer + 1u) & 15u) &&
        after.producer == before.producer && after.count == before.count - 1u &&
        after.valid == 0u;
}
