#ifndef C3_BIS_HANDOFF_H
#define C3_BIS_HANDOFF_H
#include "c3_bis_plan.h"
#include "c3_bis_rx_candidate.h"
/* Task-only stock NimBLE startup/reset, after scan/sync termination and with
 * no ACL. Preserves/rebases the saved candidate using measured clock pairs. */
bool c3_bis_handoff_controller_reset(c3_bis_plan_t *plan);
/* Owner task, after PA release/native local-loss dispatch. Refreshes only the
 * same BIG transport with a nonolder payload count; outputs unchanged on failure. */
bool c3_bis_handoff_refresh(const c3_biginfo_t *previous, c3_biginfo_t *info,
                            c3_bis_plan_t *plan);
/* Refresh transport, schedule and optional selected BASE as one transaction.
 * candidate may be NULL for transport-only diagnostics. Outputs are unchanged
 * on failure; caller still owns acquisition cancellation and controller state. */
bool c3_bis_handoff_refresh_selected(c3_biginfo_t *info,c3_bis_plan_t *plan,
                                     c3_bis_rx_candidate_t *candidate);
/* Owner excludes concurrent ACL/acquisition. Waits for manager idle, invokes
 * qualified stock reset only with ACL-idle callback and scanning inactive,
 * then advances plan in the resulting clock domain. No RX event is inserted.
 * C3_CIS_RE_HANDOFF_NO_RESET rejects non-idle handoff instead of resetting;
 * it does not admit ACL or make the current RX constructor shareable.
 * Failure after a reset may leave plan rebased; retain state for analysis. */
bool c3_bis_handoff_prepare(const c3_biginfo_t *info, c3_bis_plan_t *plan,
                            bool (*acl_idle)(void *), void *context,
                            uint32_t lead_hus, uint32_t *coarse, uint32_t *fine);
#endif
