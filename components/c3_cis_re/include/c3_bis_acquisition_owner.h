#pragma once
#include "c3_bis_reacquire.h"
#include "c3_bis_sync_request.h"
/* Fixed, address-stable acquisition state. Zero initialize before starting
 * host/logger tasks. Never clear the object while producers/drain are active.
 * GAP publishes sync status; drain owns reset/pause receipts and pending request;
 * receiver owner serializes cancel, handoff and recovery. These fields preserve
 * existing atomics/receipts; this is not a second controller-state machine. */
typedef struct {
    atomic_bool enabled, pause_request, pause_receipt;
    atomic_bool sync_requested, sync_established, sync_lost_pending;
    atomic_bool reset_request;
    atomic_uint reset_receipt, sync_handle, fragment_sequence, sync_epoch, sync_attempts;
    c3_bis_sync_request_t pending;
} c3_bis_acquisition_owner_t;
/* Borrowed view valid for the owner's whole lifetime. */
static inline c3_bis_acquisition_state_t c3_bis_acquisition_owner_state(
    c3_bis_acquisition_owner_t *owner)
{
    if (!owner) return (c3_bis_acquisition_state_t){0};
    return (c3_bis_acquisition_state_t){
        .enabled=&owner->enabled,
        .pause_request=&owner->pause_request,.pause_receipt=&owner->pause_receipt,
        .sync_requested=&owner->sync_requested,.sync_established=&owner->sync_established,
        .sync_handle=&owner->sync_handle,
    };
}
