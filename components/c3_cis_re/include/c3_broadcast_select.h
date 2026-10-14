#ifndef C3_BROADCAST_SELECT_H
#define C3_BROADCAST_SELECT_H
#include <stdbool.h>
#include <stdint.h>
/* Public advertiser identity. Address uses NimBLE/HCI least-significant-byte
 * first order. Task-only; no pairing, privacy resolution or controller ABI. */
typedef struct {
    uint8_t address[6], address_type, sid;
} c3_broadcast_source_t;
/* Parse conventional XX:XX:XX:XX:XX:XX into HCI byte order; exact length.
 * Public0/random1 types only; SID0..15. Output unchanged on failure. */
bool c3_broadcast_source_parse(const char *address, uint8_t address_type,
    uint8_t sid, c3_broadcast_source_t *out);
/* NULL wanted_source allows any source; otherwise exact address/type/SID.
 * Requested Broadcast_ID low24bits required. */
bool c3_broadcast_source_match(uint32_t id, const c3_broadcast_source_t *source,
    uint32_t wanted_id, const c3_broadcast_source_t *wanted_source);
#endif
