#pragma once
#include <stdbool.h>
#include <stdint.h>
#if C3_CIS_RE_ACL_RADIO_SCOPE
/* Serialized owner task. These freeze allocation but do not schedule radio.
 * Once claimed for admission, only a fresh owned RX retirement may release it.
 * Ready is task-only and rechecks immutable ACL identity, including AA/CRC. */
bool c3_activity_guard_acquire_acl_radio(uint16_t handle);
/* Constructor-only subtype: FREE template0, current ordered map, no RF claim.
 * Abort only after all staged native records have been verified/restored. */
bool c3_activity_guard_acquire_acl_constructor(uint16_t handle);
/* Explicit ordered free map; no dependence on the playback record map.
 * Authorized is a task-only validation for controller delegates, not ownership
 * transfer. Only the original acquiring task can release the lease. */
bool c3_activity_guard_acquire_acl_constructor_map(uint16_t handle,const uint8_t activities[7]);
bool c3_activity_guard_acl_constructor_authorized(uint16_t handle);
bool c3_activity_guard_acl_constructor_owned(void);
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
bool c3_activity_guard_claim_acl_single(void);
bool c3_activity_guard_retire_acl_single(void);
#endif
bool c3_activity_guard_acl_radio_active(void);
bool c3_activity_guard_acl_radio_owned(void);
bool c3_activity_guard_acl_radio_ready(void);
bool c3_activity_guard_claim_acl_radio(void);
bool c3_activity_guard_abort_acl_unstarted(void);
#endif
#if C3_CIS_RE_STANDALONE_STREAM
bool c3_activity_guard_acquire_standalone_slots(const uint8_t *activities, unsigned id_count);
bool c3_activity_guard_acquire_standalone(const uint8_t activities[7]);
bool c3_activity_guard_release_standalone(void);
bool c3_activity_guard_standalone_active(void);
bool c3_activity_guard_standalone_owned(void);
bool c3_activity_guard_standalone_slots_free(void);
#endif
#if C3_CIS_RE_ACTIVITY_ALLOC_GUARD
/* Conservative internal experiment: deny NEW allocations through native IP+1196
 * while BIS backing is owned. No native busy-state value is invented. Does not
 * reserve against unverified alternate allocators or enable ACL coexistence. */
bool c3_activity_guard_acquire(void);
/* Call only after native queue retirement, HCI TestEnd and static-owner
 * cleanup are confirmed. A true argument alone is not a native receipt. */
bool c3_activity_guard_release(bool radio_retired);
void c3_activity_guard_log(void);
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
/* No radio ownership. Only the probe task can release this separate scope. */
bool c3_activity_guard_acquire_acl_probe(uint16_t handle);
bool c3_activity_guard_release_acl_probe(void);
/* Read-only, owner-task check for arming a reject-only HCI admission probe. */
bool c3_activity_guard_acl_probe_owned(void);
#endif
#else
static inline bool c3_activity_guard_acquire(void){return true;}
static inline bool c3_activity_guard_release(bool retired){return retired;}
static inline void c3_activity_guard_log(void){}
#endif
