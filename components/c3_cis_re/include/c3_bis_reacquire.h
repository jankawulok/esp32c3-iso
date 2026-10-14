#pragma once
#include <stdbool.h>
#include <stdatomic.h>
/* Receiver-owner task only, after clean RX retirement. Logger supplies reset
 * receipt1 for success; shared atomics and callback context must remain valid
 * for this blocking operation (up to1second receipt wait). No heap allocation.
 * ACL-idle snapshot assumes application excludes new ACL ownership during call. */
bool c3_bis_reacquire(bool acl_idle, atomic_bool *reset_request,
                     atomic_uint *reset_receipt,
                     bool (*start_scan)(void *context), void *context);
/* Borrowed acquisition state maintained by the existing host/logger adapter.
 * Receiver owner only, excluding concurrent handoff or a second canceller.
 * False retains ownership for analysis. Individual waits are bounded to1s. */
typedef struct {
    atomic_bool *enabled, *pause_request, *pause_receipt;
    atomic_bool *sync_requested, *sync_established;
    atomic_uint *sync_handle;
} c3_bis_acquisition_state_t;
bool c3_bis_acquisition_cancel(const c3_bis_acquisition_state_t *state);
/* Lost-PA recovery before RX handoff. No controller-manager reset is performed.
 * Owner excludes concurrent handoff; idle and start callbacks run on that owner.
 * Logger atomics are borrowed until return. False retains disabled acquisition. */
bool c3_bis_acquisition_recover(atomic_bool *enabled, atomic_bool *reset_request,
                              atomic_uint *reset_receipt,
                              bool (*acl_idle)(void *context),
                              bool (*start_scan)(void *context), void *context);
/* Accepted PA -> RX ownership gate. Owner excludes concurrent cancellation or
 * handoff; the host publishes established=false after queuing its loss snapshot.
 * Requires physical PA release AND host receipt, bounded to1second. Does not
 * drain native events, refresh a BIG snapshot, reset managers or start RX.
 * Failure leaves acquisition disabled; caller must retain ownership for analysis. */
bool c3_bis_acquisition_release_for_rx(atomic_bool *enabled,
                                      atomic_bool *established,
                                      atomic_uint *sync_handle);
