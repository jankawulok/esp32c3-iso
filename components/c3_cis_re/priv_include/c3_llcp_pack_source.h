#ifndef C3_LLCP_PACK_SOURCE_H
#define C3_LLCP_PACK_SOURCE_H

#include "c3_cis_llcp.h"

#define C3_LLCP_PACK_SOURCE_SIZE 48u

/* Caller-owned bytes, not a controller structure. Alignment is required by
 * co_utils.o:r_co_util_pack's BDDH source reads. The ROM packer diagnostic
 * passed on C3 v0.4. This helper neither calls the controller nor queues a PDU. */
bool c3_llcp_prepare_rsp_pack_source(const c3_cis_rsp_params_t *params,
                                     void *source, size_t source_size);

#endif
