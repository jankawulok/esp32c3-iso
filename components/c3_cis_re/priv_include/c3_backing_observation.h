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
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_coex_backing_rearm(uint16_t handle);
#endif
#if C3_CIS_RE_STANDALONE_STREAM
bool c3_coex_backing_stage_standalone(bool restore);
bool c3_coex_backing_rearm_standalone(void);
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
/* Component receipt, not a native layout. Prepare under the staged lease;
 * apply only after exact first-event retirement, before the second starts. */
typedef struct {uintptr_t address;uint16_t before,after;bool ready;} c3_coex_channel_switch_t;
bool c3_coex_channel_switch_prepare(uint16_t,uint8_t,c3_coex_channel_switch_t *);
bool c3_coex_channel_switch_apply(c3_coex_channel_switch_t *);
#endif
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY
#include "c3_bis_isr_rearm.h"
bool c3_coex_bis_rearm_prepare(uint16_t handle,uint32_t next_aa,uint32_t next_crc,
    uint8_t next_channel,c3_bis_isr_rearm_t *out);
bool c3_coex_bis_rearm_apply(c3_bis_isr_rearm_t *plan);
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
typedef struct {
    c3_bis_isr_rearm_t step_0_1, step_1_2, step_0_2;
} c3_coex_bis_recovery_rearm_t;
bool c3_coex_bis_recovery_prepare(uint16_t handle,uint32_t aa,uint32_t crc,
    const uint8_t channels[3],unsigned count,c3_coex_bis_recovery_rearm_t *out);
bool c3_coex_bis_chain_from_recovery_prepare(uint16_t handle,
    uint32_t bis1_aa,uint32_t bis1_crc,const uint8_t bis1_channels[3],unsigned bis1_count,
    uint32_t bis2_aa,uint32_t bis2_crc,uint8_t bis2_ch0,
    c3_bis_isr_rearm_t out_chain[3]);
bool c3_coex_bis_seq_rearm_prepare(uint16_t handle,
    const uint32_t aa[6],const uint32_t crc[6],const uint8_t ch[6],
    unsigned count,c3_bis_isr_rearm_t out_steps[15]);
#endif
