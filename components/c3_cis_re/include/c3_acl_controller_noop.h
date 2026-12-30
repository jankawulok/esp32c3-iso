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
void c3_acl_controller_noop_get_diag(uint32_t out[6]);
void c3_acl_controller_noop_get_fault_slot0(uint32_t out[4]);
bool c3_acl_controller_stream_reset_for_next(void);
#endif
#if C3_CIS_RE_STANDALONE_STREAM
void c3_acl_controller_noop_try_standalone(const c3_iso_scheduler_t *model, bool allow_acl_defer);
#if C3_CIS_RE_RT_SCHED && C3_CIS_RE_RMT_COPY_RECOVERY
void c3_acl_controller_noop_try_standalone_f3_et(const c3_iso_scheduler_t *model, unsigned pairs, bool allow_acl_defer);
#endif
bool c3_acl_controller_noop_lease_ready(void);
void c3_acl_controller_noop_notify_radio_idle_isr(void);
#endif
bool c3_acl_controller_noop_is_own_node(uintptr_t node);
bool c3_acl_controller_noop_is_node(uintptr_t node, uint32_t start_cbk, uint32_t cancel_cbk);
bool c3_acl_controller_noop_verify_callback(uintptr_t node, uint32_t target, bool is_cancel);
#if C3_CIS_RE_RMT_COPY_RECOVERY
bool c3_acl_controller_noop_cancel_pending_rmt_copies(unsigned *canceled_count);
bool c3_acl_controller_noop_cancel_pending_rmt_copies_for(unsigned bi, unsigned *canceled_count);
#endif
