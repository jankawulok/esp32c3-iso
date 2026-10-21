#pragma once
#include "c3_acl_protection.h"
/* Diagnostic fixed mailbox only. No scheduler insertion or native ownership.
 * One sampler offers, controller poll checks, normal logger drains. */
bool c3_acl_controller_preflight_offer(uint16_t handle,
    const c3_acl_timing_snapshot_t *,const c3_iso_scheduler_t *);
void c3_acl_controller_preflight_poll(void);
void c3_acl_controller_preflight_drain(void);
