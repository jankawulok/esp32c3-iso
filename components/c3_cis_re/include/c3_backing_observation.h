#pragma once
#include "c3_coex_identity.h"
#include "c3_rx_record_re.h"
/* Component-owned read-only observation, not a native layout or ownership
 * receipt. Mapping/identity validity does not authorize record or radio writes. */
typedef struct {
    c3_coex_identity_t before,after;
    uintptr_t source;
    uint16_t source_identity;
    uint8_t count;
    c3_rx_record_target_t targets[7];
} c3_backing_observation_t;
bool c3_backing_observation_validate(const c3_backing_observation_t *,uint16_t handle,
    const uint8_t *activities,unsigned jobs,uint16_t *mask);
/* Stable backing/binding between observations; counters and scheduling may move. */
bool c3_backing_observation_same(const c3_backing_observation_t *,
    const c3_backing_observation_t *,uint16_t handle,const uint8_t *activities,unsigned jobs);
/* Task-only observer. No record writes. Only an explicitly held allocator
 * probe scope may call this; it is not a replacement for that scope. */
bool c3_coex_backing_observe(uint16_t handle,const uint8_t *activities,unsigned jobs,
    c3_backing_observation_t *out);

/* Diagnostic-only, default-off: save/stage then verify/restore free records.
 * Caller must retain allocator probe on any false receipt. Never publishes RF. */
bool c3_coex_backing_stage(uint16_t handle, bool restore);

/* Constructor-only lease experiment: prepare/discard an unpublished component
 * image. No native global owner pointer or arbiter entry is changed. */
bool c3_coex_constructor_image(bool discard);
