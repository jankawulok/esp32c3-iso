#pragma once
#include "c3_iso_scheduler.h"
#include <stddef.h>
/* Common arbiter-node prefix recovered from pinned C3 ROM/archive. This is
 * a component snapshot, NOT a declaration/cast of the native structure. */
#define C3_SCHED_NATIVE_PREFIX_BYTES 36u
typedef struct {
 c3_iso_sched_request_t timing;
 uint32_t next_raw,latest_coarse_raw,start_callback_raw,cancel_callback_raw;
 uint16_t options_raw;
 uint8_t opaque23_raw;
 uint32_t opaque28_raw;
} c3_sched_native_event_t;
/* Decode a caller-copied stable snapshot only. Caller establishes lifetime,
 * serialization, producer identity and pinned binary compatibility. No pointer
 * dereference, native state access, callback execution or field writes here.
 * Bytes >=36 are producer-specific and untouched. False leaves output intact. */
bool c3_sched_native_event_decode(const void *,size_t,c3_sched_native_event_t *);
