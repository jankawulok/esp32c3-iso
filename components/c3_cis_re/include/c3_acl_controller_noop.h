#pragma once
#include "c3_acl_protection.h"
/* Three independent nodes, or one selected batch of up to seven nodes; each used
 * once per boot. Optional controller RX uses slot0 or distinct repeat slots,
 * with exact queue retirement instead of immediate removal. Caller holds controller serialization
 * after fresh preflight. Any rejection/ambiguous receipt retains the node. */
void c3_acl_controller_noop_try(const c3_iso_scheduler_t *,
    const c3_acl_timing_snapshot_t *);
void c3_acl_controller_noop_drain(void);

#if C3_CIS_RE_ACL_CONTROLLER_LEASE
/* Called only by the original sampler owner; no lease transfer to controller. */
void c3_acl_controller_noop_owner_poll(uint16_t handle);
#endif

#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_acl_controller_noop_ready(uint16_t *handle);
#endif
