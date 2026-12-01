#pragma once
#include <stdbool.h>
#include <stdint.h>
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
/* Owner task, while holding the separate ACL allocator-probe scope. The real
 * HCI caller is inspected but ALWAYS rejected; never authorizes construction.
 * Result bits:1=handler seen,2=identity/map qualified,4=native reported idle. */
bool c3_rx_admission_arm_acl_shadow(uint16_t handle);
unsigned c3_rx_admission_acl_shadow_result(void);
#endif
#if C3_CIS_RE_RX_SCAN_ADMISSION
/* Owner-task only, immediately around the synchronous HCI RX-start submission.
 * Does not reserve records or admit ACL coexistence. Disarm on every return. */
bool c3_rx_admission_arm(void);
void c3_rx_admission_disarm(void);
#else
static inline bool c3_rx_admission_arm(void) { return true; }
static inline void c3_rx_admission_disarm(void) {}
#endif
