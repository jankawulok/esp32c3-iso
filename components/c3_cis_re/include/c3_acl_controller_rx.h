#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Diagnostic only: bounded RX, existing qualified programmer/stop ABI.
 * Prepare/cleanup are owner-task only. No descriptor/node reuse after failure. */
bool c3_acl_controller_rx_prepare(void);
bool c3_acl_controller_rx_start(uintptr_t node);
unsigned c3_acl_controller_rx_end_before(void);
void c3_acl_controller_rx_end_after(unsigned ticket);
bool c3_acl_controller_rx_cleanup(void);
void c3_acl_controller_rx_drain(void);
void c3_acl_controller_noop_rx_retired(uintptr_t node,bool clean);

#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_bis_plan.h"
#include "c3_iso_scheduler.h"
bool c3_acl_controller_rx_source_set(const c3_biginfo_t *,const c3_bis_plan_t *);
bool c3_acl_controller_rx_source_ready(void);
bool c3_acl_controller_rx_request(uint64_t now,c3_iso_sched_request_t *);
bool c3_acl_controller_rx_bind(uint16_t handle,const c3_iso_sched_request_t *);
#endif

#if C3_CIS_RE_ACL_CONTROLLER_REPEAT
/* Owner task only, after exact retirement and receipt acknowledgment (buffered
 * owner archive or legacy logger). Keeps
 * timer allocated/enabled, rejects any remaining native reference. */
bool c3_acl_controller_rx_reported(void);
bool c3_acl_controller_rx_rearm(void);
#if C3_CIS_RE_ACL_CONTROLLER_RECYCLE
/* Owner task only, clean retirement and no module callback queued required. */
bool c3_acl_controller_rx_node_absent(uintptr_t candidate);
#endif
#endif
