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
 * Serialized owner-only fixed scratch; supports the allocator probe or the
 * explicit-map constructor lease when its staging diagnostic is enabled.
 * Caller must retain its scope on any false receipt. Never publishes RF. */
bool c3_coex_backing_stage(uint16_t handle, bool restore);

/* Constructor-only lease experiment: prepare/discard an unpublished component
 * image. No native global owner pointer or arbiter entry is changed. */
bool c3_coex_constructor_image(bool discard);

/* Controller-task diagnostic preview under the caller's critical section.
 * Epoch/binding checks detect observed lifecycle changes; no allocator lease
 * is acquired. Success NEVER authorizes backing writes or radio programming.
 * Output must only be consumed on true. */
#include "c3_acl_timing.h"
bool c3_coex_backing_preview(uint16_t handle,const c3_acl_timing_snapshot_t *,
    c3_backing_observation_t *out);

/* Controller delegate only, under an already staged explicit-map lease.
 * Validates staged identities/readback before changing activity2 AA/CRC/channel.
 * This neither acquires ownership nor publishes a programmer descriptor. */
bool c3_coex_backing_select(uint16_t handle,uint32_t aa,uint32_t crc,uint8_t channel);

#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
/* Component receipt, not a native layout. Prepare under the staged lease;
 * apply only after exact first-event retirement, before the second starts. */
typedef struct {uintptr_t address;uint16_t before,after;bool ready;} c3_coex_channel_switch_t;
bool c3_coex_channel_switch_prepare(uint16_t,uint8_t,c3_coex_channel_switch_t *);
bool c3_coex_channel_switch_apply(c3_coex_channel_switch_t *);
#endif
