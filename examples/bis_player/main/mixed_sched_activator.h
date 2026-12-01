#pragma once

#include <stdbool.h>

#if C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES
bool mixed_sched_activate(void);
bool mixed_sched_retire(void);
#else
static inline bool mixed_sched_activate(void) { return true; }
static inline bool mixed_sched_retire(void) { return true; }
#endif
