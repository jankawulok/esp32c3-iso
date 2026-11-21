#ifndef C3_ACL_TRACE_H
#define C3_ACL_TRACE_H

#include "sdkconfig.h"
#include <stdint.h>

#if CONFIG_C3_CIS_RE_ACL_TRACE
void c3_acl_trace_task_start(void);
uintptr_t c3_acl_trace_insert_forwarder(uintptr_t candidate_raw);
uint32_t c3_acl_trace_insert_forwarder_calls(void);
#endif

#endif /* C3_ACL_TRACE_H */
