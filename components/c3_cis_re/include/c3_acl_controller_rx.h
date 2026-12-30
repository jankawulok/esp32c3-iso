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
bool c3_acl_controller_rx_prepared_program(uintptr_t node, const void *descriptor);
bool c3_acl_controller_rx_verify_frame(uint32_t target, uint32_t token);

#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_bis_plan.h"
#include "c3_iso_scheduler.h"
bool c3_acl_controller_rx_set_frame_bytes(unsigned frame_bytes);
bool c3_acl_controller_rx_source_set(const c3_biginfo_t *,const c3_bis_plan_t *);
bool c3_acl_controller_rx_source_set_count(const c3_biginfo_t *,const c3_bis_plan_t *,uint8_t bis_count);
bool c3_acl_controller_rx_source_ready(void);
bool c3_acl_controller_rx_request(uint64_t now,c3_iso_sched_request_t *);
bool c3_acl_controller_rx_bind(uint16_t handle,const c3_iso_sched_request_t *,bool has_tail);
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

#if C3_CIS_RE_ACL_CONTROLLER_STREAM
#include "c3_bis_crypto.h"
/* Experimental normal-task delivery only. Borrowed bytes expire on return.
 * Register once before source_set; callback must copy without blocking. */
typedef bool (*c3_acl_stream_sink_t)(uint8_t bis,uint64_t counter,
    const uint8_t *data,unsigned length,void *context);
bool c3_acl_controller_stream_bind(c3_acl_stream_sink_t,void *);
bool c3_acl_controller_stream_stopping(void);
void c3_acl_controller_stream_request_stop(void);
/* Owner-only timer teardown when no native RX has been published. */
bool c3_acl_controller_stream_cancel_idle(void);
void c3_acl_controller_stream_finish(bool clean);
bool c3_acl_controller_stream_done(bool *clean);
bool c3_acl_controller_rx_set_crypto(const uint8_t bcode[16],
                                     const c3_biginfo_security_t *sec,
                                     const uint32_t bis_aa[2]);
void c3_acl_controller_rx_clear_crypto(void);
uint32_t c3_acl_controller_rx_crypto_failures(void);
bool c3_acl_controller_rx_reset_session(void);
bool c3_acl_controller_rx_clock_ppm(int32_t *out_ppm);
bool c3_acl_controller_rx_anchor_hus(uint64_t payload_count,uint64_t *out_anchor_hus);
void c3_acl_controller_rx_get_stats(uint32_t *events,uint32_t good[2],
    uint32_t missing[2],uint32_t copy_good[3]);
void c3_acl_controller_rx_get_diag(uint32_t out[6]);
void c3_acl_controller_rx_get_rmt_rec_stats(uint32_t b0[6], uint32_t b1[6]);
uint32_t c3_acl_controller_rx_get_isr_chain_late(void);
typedef struct {
    uint32_t rx_on_high_max_us;
    uint32_t rx_on_low_min_us;
    uint32_t rx_on_bursts;
    int32_t drift_ppm;
    uint32_t drift_rejected;
    uint32_t seq_hops;
    uint32_t wdog_pets;
    uint32_t wdog_timeouts;
    uint32_t wdog_max_gap_us;
    bool drift_valid;
    bool wdog_timed_out;
} c3_acl_rmt_diag_t;
void c3_acl_controller_rx_get_rmt_diag(c3_acl_rmt_diag_t *out);
#if C3_CIS_RE_ACL_STREAM_PROFILE
void c3_acl_controller_rx_prof_owner(bool done);
void c3_acl_controller_rx_prof_poll(uint64_t now_hus);
#endif
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_PROBE
/* Internal one-batch probe: derive the already-calculated third opportunity. */
bool c3_acl_controller_rx_pair_tail(const c3_iso_sched_request_t *,c3_iso_sched_request_t *);
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
/* Native tail callback may skip RF only after confirmed successful first EOF. */
bool c3_acl_controller_rx_pair_skip_tail(void);
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_REPEAT || C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY || C3_CIS_RE_STANDALONE_STREAM
/* No native program or live RX context; permits dropping a never-inserted plan. */
bool c3_acl_controller_rx_unpublished(void);
#endif

#if C3_CIS_RE_ACL_STREAM_PAIR_DEFER
/* Own tail start callback only. Holds preparation; no programmer/MMIO writes. */
bool c3_acl_controller_rx_pair_defer(uintptr_t tail);
#endif

#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN
bool c3_acl_controller_rx_chain_partner(const c3_iso_sched_request_t *first,
    c3_iso_sched_request_t *second);
bool c3_acl_controller_rx_bind_chain(uint16_t handle,
    const c3_iso_sched_request_t *first,const c3_iso_sched_request_t *second);
bool c3_acl_controller_rx_chain_ready(void);
bool c3_acl_controller_rx_chain_defer(uintptr_t tail);
#endif

#if C3_CIS_RE_RMT_COPY_RECOVERY
bool c3_acl_controller_rx_rmt_recovery_batch(const c3_iso_sched_request_t *first,
    c3_iso_sched_request_t out[6], unsigned *out_count, bool with_bis2, bool bis2_three_copy);
bool c3_acl_controller_rx_bind_rmt_recovery(uint16_t handle,
    const c3_iso_sched_entry_t *entries, unsigned count);
bool c3_acl_controller_rx_rmt_copy_should_run(unsigned bi, unsigned copy_idx, uintptr_t node);
bool c3_acl_controller_rx_rmt_copy_defer(unsigned bi, unsigned copy_idx, uintptr_t node);
#if C3_CIS_RE_STANDALONE_STREAM && C3_CIS_RE_RT_SCHED
void c3_acl_controller_rx_set_f3_et_slots(const uint8_t slots[7], unsigned count);
bool c3_acl_controller_rx_f3_et_eligible(const c3_iso_sched_request_t *first);
bool c3_acl_controller_rx_f3_et_batch(const c3_iso_sched_request_t *first, unsigned pairs,
    c3_iso_sched_request_t *out_req);
bool c3_acl_controller_rx_bind_f3_et(const c3_iso_sched_request_t *req, unsigned pairs);
bool c3_acl_controller_rx_f3_et_active(void);
void c3_acl_controller_rx_f3_et_unbind(void);
void c3_acl_controller_rx_f3_et_restore_cs(void);
#endif
bool c3_acl_controller_rx_interleaved_should_run(unsigned slot, uintptr_t node);
bool c3_acl_controller_rx_interleaved_defer(unsigned slot, uintptr_t node);
void c3_acl_controller_rx_interleaved_canceled(unsigned slot);
#endif

#if C3_CIS_RE_ACL_CONTROLLER_RX
/* Atomic component fault receipt; never authorizes native reuse. */
bool c3_acl_controller_rx_faulted(void);
void c3_acl_controller_rx_fault_observation(uint32_t out[24]);
#endif
