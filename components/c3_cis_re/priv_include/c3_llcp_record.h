#ifndef C3_LLCP_RECORD_H
#define C3_LLCP_RECORD_H

#include "c3_cis_llcp.h"

#define C3_LLCP_RSP_RECORD_SIZE 21u

/* Raw byte offsets recovered from stock sender/confirmation call sites.
 * ack_address is a C3 register-width address, never a host function pointer.
 * This helper does not allocate, enqueue, or call the controller. */
bool c3_llcp_build_rsp_record(const c3_cis_rsp_params_t *params,
                             uint32_t ack_address, void *record,
                             size_t record_size);

#endif
