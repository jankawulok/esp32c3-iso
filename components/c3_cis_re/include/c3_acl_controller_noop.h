#pragma once
#include "c3_acl_protection.h"
/* Three independent nodes, or one selected batch of up to seven nodes; each used
 * once per boot. Caller holds controller serialization
 * after fresh preflight. Any rejection/ambiguous receipt retains the node. */
void c3_acl_controller_noop_try(const c3_iso_scheduler_t *,
    const c3_acl_timing_snapshot_t *);
void c3_acl_controller_noop_drain(void);
