#pragma once
#include <stdatomic.h>
#include "c3_broadcast_select.h"
/* Fixed one-slot mailbox. Zero initialize. Publish/take may run on distinct
 * tasks; neither blocks. Reset requires both endpoints quiescent. */
typedef struct {
    atomic_uint state;
    c3_broadcast_source_t source;
} c3_bis_sync_request_t;
bool c3_bis_sync_request_publish(c3_bis_sync_request_t *,const c3_broadcast_source_t *);
bool c3_bis_sync_request_take(c3_bis_sync_request_t *,c3_broadcast_source_t *);
void c3_bis_sync_request_reset(c3_bis_sync_request_t *);
