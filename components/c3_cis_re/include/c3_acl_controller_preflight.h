#pragma once
#include "c3_acl_protection.h"
/* Diagnostic fixed mailbox. One sampler offers, controller poll validates and
 * may delegate to the separately guarded experiment; normal logger drains. */
bool c3_acl_controller_preflight_offer(uint16_t handle,
    const c3_acl_timing_snapshot_t *,const c3_iso_scheduler_t *);
void c3_acl_controller_preflight_poll(void);
void c3_acl_controller_preflight_drain(void);
void c3_acl_controller_preflight_get_standalone_diag(uint32_t out[9]);

#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED
/* Single sampler producer: archive DONE in fixed storage before reoffering.
 * Full storage leaves DONE intact (backpressure); normal logger consumes. */
void c3_acl_controller_preflight_collect(void);
#endif

#if C3_CIS_RE_ACL_CONTROLLER_STREAM
/* Original owner task only. Recovered no-payload native semaphore wake;
 * no HCI packet, queue payload allocation, offload registration or RF writes. */
void c3_acl_controller_stream_wake(void);
#endif
