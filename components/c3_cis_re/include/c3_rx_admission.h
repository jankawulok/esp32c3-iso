#pragma once
#include <stdbool.h>
#if C3_CIS_RE_RX_SCAN_ADMISSION
/* Owner-task only, immediately around the synchronous HCI RX-start submission.
 * Does not reserve records or admit ACL coexistence. Disarm on every return. */
bool c3_rx_admission_arm(void);
void c3_rx_admission_disarm(void);
#else
static inline bool c3_rx_admission_arm(void) { return true; }
static inline void c3_rx_admission_disarm(void) {}
#endif
