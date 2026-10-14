#pragma once
#include "c3_bis_receiver_service.h"
/* Fixed, address-stable owner adapter. Backend callbacks and frame dispatch run
 * on the caller's task. Storage/context must outlive the blocking service.
 * prepare/complete return confirmed readiness/cleanup, never merely submission.
 * Does not create tasks, initialize BLE, or imply radio/ISO support. */
typedef struct {
    bool (*prepare)(uint32_t,void *);
    bool (*run)(void *);
    bool (*rearm)(void *);
    bool (*complete)(uint32_t,bool,void *);
    void (*disable)(void *);
} c3_bis_receiver_owner_ops_t;
typedef struct {
    c3_bis_receiver_backend_t backend;
    c3_bis_receiver_owner_ops_t ops;
    c3_bis_receiver_frame_cb_t frame;
    void *context;
    bool (*wait_start)(void *);
    bool ready;
} c3_bis_receiver_owner_t;
bool c3_bis_receiver_owner_init(c3_bis_receiver_owner_t *owner,
    const c3_bis_receiver_owner_ops_t *ops,c3_bis_receiver_frame_cb_t frame,void *context);

/* Blocking owner entry. Storage remains address-stable; no task creation or
 * allocation. Initial start command must already be queued. */
typedef enum {
    C3_BIS_OWNER_AUTOMATIC, C3_BIS_OWNER_UNTIL_STOP, C3_BIS_OWNER_CONTROLLED
} c3_bis_owner_mode_t;
bool c3_bis_receiver_owner_run(c3_bis_receiver_owner_t *owner,
    c3_bis_owner_mode_t mode,uint32_t max_sessions,bool (*wait_start)(void *));

/* One blocking component entry: validate while IDLE, initialize the application
 * on this owner task, queue START, bind lifecycle, and run the session service.
 * No BLE/task creation or allocation. Callback/context storage must outlive the
 * call, and remain retained after failure if initialization acquired ownership. */
typedef struct {
    const c3_bis_receiver_owner_ops_t *ops;
    c3_bis_receiver_frame_cb_t frame;
    c3_bis_receiver_lifecycle_cb_t lifecycle;
    void *context;
    bool (*initialize)(void *);
    c3_bis_owner_mode_t mode;
    uint32_t max_sessions;
    bool (*wait_start)(void *);
} c3_bis_receiver_start_t;
typedef enum {
    C3_BIS_START_ARGUMENT, C3_BIS_START_STATE, C3_BIS_START_INITIALIZE,
    C3_BIS_START_REQUEST, C3_BIS_START_SERVICE, C3_BIS_START_CLEAN
} c3_bis_receiver_start_stage_t;
bool c3_bis_receiver_start(const c3_bis_receiver_start_t *,
    c3_bis_receiver_start_stage_t *stage);
