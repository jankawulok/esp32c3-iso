#pragma once
#include "c3_bis_receiver.h"
/* Backend callbacks run on the caller's owner task, never ISR/controller task.
 * run returns true only after all cleanup receipts; rearm uses stock/public
 * acquisition reset. Backend/context remain valid for this blocking service. */
typedef struct {
    void (*prepare)(uint32_t session, void *context);
    bool (*run)(void *context);
    bool (*rearm)(void *context);
    void (*complete)(uint32_t session, bool clean, void *context);
    void (*disable)(void *context);
} c3_bis_receiver_backend_t;
/* max_sessions0 continues until a failed receipt; others bound session count.
 * Initial application start request must already be queued. Automatic restart
 * requests use the same command boundary. Returns false on failed ownership. */
bool c3_bis_receiver_service_run(const c3_bis_receiver_backend_t *backend,
                                void *context, uint32_t max_sessions);
/* Same recovery loop, but a stop command returns after clean retirement.
 * Source disappearance without a stop command still reacquires. A completion
 * callback can leave START_PENDING queued for a later owner invocation. */
bool c3_bis_receiver_service_run_until_stop(const c3_bis_receiver_backend_t *backend,
                                          void *context, uint32_t max_sessions);

/* Persistent application-controlled owner. Explicit stop disables acquisition
 * and calls wait_start on the owner; callback waits for an application-queued
 * START_PENDING and returns true, or returns false to exit cleanly. Source loss
 * without stop still automatically reacquires. Reuses normal rearm receipts. */
bool c3_bis_receiver_service_run_controlled(const c3_bis_receiver_backend_t *backend,
    void *context,uint32_t max_sessions,bool (*wait_start)(void *));
