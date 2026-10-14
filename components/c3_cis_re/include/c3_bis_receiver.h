#pragma once
#include "c3_bis_sdu_task.h"
#include "c3_bis_sequence.h"
/* Component API, not a replacement for esp_ble_iso_common_api.h.
 * Single consumer task owns bind and dispatch. Bind before draining or after
 * shutdown; callback must not retain payload/frame pointers or block. Copy to
 * application fixed storage if needed. No allocations in this adapter. */
typedef void (*c3_bis_receiver_frame_cb_t)(const c3_bis_receiver_frame_t *, void *);
void c3_bis_receiver_bind(c3_bis_receiver_frame_cb_t callback, void *context);
void c3_bis_receiver_dispatch(const c3_bis_sdu_delivery_t *delivery);
/* Validates the view, admits one BN1 delivery, then dispatches it once. False
 * means invalid arguments/view; admission output and sequence remain unchanged.
 * Duplicate/stale deliveries return true with their admission result, without
 * dispatch. Same consumer-task ownership and borrowed-payload rules as above. */
bool c3_bis_receiver_delivery(c3_bis_delivery_sequence_t *,
    const c3_bis_sdu_delivery_t *,c3_bis_sequence_result_t *,uint16_t *missing);

/* Lifecycle owned by the receiver task. begin starts a session request; actual
 * discovery/radio work remains in the backend. No success implies radio sync.
 * request_stop is safe from a normal application task; never calls controller
 * functions. The owner polls and completes normal queue retirement. */
typedef enum {
    C3_BIS_RECEIVER_IDLE, C3_BIS_RECEIVER_ACQUIRING,
    C3_BIS_RECEIVER_RECEIVING, C3_BIS_RECEIVER_STOPPING,
    C3_BIS_RECEIVER_FAILED, C3_BIS_RECEIVER_START_PENDING
} c3_bis_receiver_state_t;
typedef struct {
    c3_bis_receiver_state_t state;
    uint32_t valid_frames, missing_frames;
    bool stop_requested;
} c3_bis_receiver_status_t;
bool c3_bis_receiver_request_start(void); /* application task: queues one request */
bool c3_bis_receiver_begin(void); /* owner task only */
void c3_bis_receiver_receiving(void); /* owner: SDU worker ready */
void c3_bis_receiver_finish(bool clean); /* owner: all cleanup receipts */
bool c3_bis_receiver_request_stop(void); /* application task; receiving or acquiring */
void c3_bis_receiver_stopping(void); /* owner task */
bool c3_bis_receiver_stop_requested(void);
void c3_bis_receiver_get_status(c3_bis_receiver_status_t *out);

/* Owner-task notification after committed state transitions. Borrowed status
 * lives only during callback. START_PENDING is an application command, not a
 * lifecycle notification. These are internal states, not native HCI reasons. */
typedef void (*c3_bis_receiver_lifecycle_cb_t)(const c3_bis_receiver_status_t *,void *);
void c3_bis_receiver_bind_lifecycle(c3_bis_receiver_lifecycle_cb_t callback,void *context);

/* Owner timeout/error retirement uses cleanup without requesting persistent
 * application idle. Does not clear a concurrent application stop request. */
bool c3_bis_receiver_request_retire(void);
bool c3_bis_receiver_application_stop_requested(void);

#include "c3_broadcast_select.h"
/* Runtime target, copied into static storage. Set only while IDLE, before
 * request_start. NULL source selects the ID from any advertiser; exact source
 * locks address/type/SID. No pointer is retained. Read output unchanged on failure. */
typedef struct {
    uint32_t broadcast_id;
    bool source_filtered;
    bool first_available;
    c3_broadcast_source_t source;
} c3_bis_receiver_selection_t;
bool c3_bis_receiver_select(uint32_t broadcast_id,const c3_broadcast_source_t *source);
/* IDLE-only automatic policy: any valid broadcast announcement is eligible.
 * Acquisition locks the first periodic advertiser through its existing sync
 * request; BASE/BIGInfo admission remains required. Reacquisition may choose
 * a different source. Does not skip unsupported/encrypted streams automatically. */
bool c3_bis_receiver_select_first(void);
bool c3_bis_receiver_get_selection(c3_bis_receiver_selection_t *out);
bool c3_bis_receiver_source_matches(uint32_t broadcast_id,const c3_broadcast_source_t *source);
