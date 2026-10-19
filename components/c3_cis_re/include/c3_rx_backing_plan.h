#pragma once
#include <stdbool.h>
#include <stdint.h>
#define C3_RX_BACKING_WORDS 14u
#define C3_RX_BACKING_JOBS 7u
/* Component-owned sparse values. Offsets are the existing qualified stores;
 * native identity(+2) and opaque fields cannot appear in this write set. */
extern const uint8_t c3_rx_backing_offsets[C3_RX_BACKING_WORDS];
typedef struct { uint16_t words[C3_RX_BACKING_WORDS],raw28; } c3_rx_backing_source_t;
typedef struct { uint32_t access_address,crc_init; uint8_t channel; } c3_rx_backing_request_t;
typedef struct { uint16_t words[C3_RX_BACKING_WORDS]; } c3_rx_backing_patch_t;
/* Pure plan; no mapper/pointers into native records, no writes to controller.
 * Failure preserves output; success preserves source values except AA/CRC and
 * low6 channel bits. Does not establish record ownership or RF validity. */
bool c3_rx_backing_group_plan(const c3_rx_backing_source_t *,
    const c3_rx_backing_request_t *,unsigned count,c3_rx_backing_patch_t *out);
