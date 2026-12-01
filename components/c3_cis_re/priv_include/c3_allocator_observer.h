#ifndef C3_ALLOCATOR_OBSERVER_H
#define C3_ALLOCATOR_OBSERVER_H
#include <stdbool.h>
#include <stdint.h>
#include "c3_cis_llcp.h"

void c3_allocator_observer_start(void);
/* Diagnostic only: invoke once from the vendor-offload callback. */
void c3_allocator_fixed_record_selftest(void);
bool c3_allocator_fixed_reject(uint32_t llc_index);
/* Controller-task only. Cancel only our sole queued record before TX starts;
 * refuses in-flight records or queues containing other controller traffic. */
bool c3_allocator_native_cancel_pending(uint32_t llc_index, uint32_t generation);
/* Request normal stock disconnect/LLD stop. Ownership is released by stock
 * cleanup asynchronously; true means requested, not buffers already freed. */
bool c3_allocator_native_abort_acl(uint32_t llc_index, uint32_t generation);
/* Experimental submission only; no receive hook calls this yet. Requires
 * exact native permission-only metadata and an empty, idle LLCP queue. */
bool c3_allocator_native_rsp(uint32_t llc_index,
                             const c3_cis_req_params_t *request,
                             const c3_cis_rsp_params_t *response,
                             uint32_t conn_interval_us);

#endif
