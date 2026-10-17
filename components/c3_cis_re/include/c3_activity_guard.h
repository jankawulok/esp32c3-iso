#pragma once
#include <stdbool.h>
#if C3_CIS_RE_ACTIVITY_ALLOC_GUARD
/* Conservative internal experiment: deny NEW allocations through native IP+1196
 * while BIS backing is owned. No native busy-state value is invented. Does not
 * reserve against unverified alternate allocators or enable ACL coexistence. */
bool c3_activity_guard_acquire(void);
/* Call only after native queue retirement, HCI TestEnd and static-owner
 * cleanup are confirmed. A true argument alone is not a native receipt. */
bool c3_activity_guard_release(bool radio_retired);
void c3_activity_guard_log(void);
#else
static inline bool c3_activity_guard_acquire(void){return true;}
static inline bool c3_activity_guard_release(bool retired){return retired;}
static inline void c3_activity_guard_log(void){}
#endif
