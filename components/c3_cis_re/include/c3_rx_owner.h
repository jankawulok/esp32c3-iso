#pragma once
#include <stdbool.h>
/* Component APIs only; no native structure or allocator prototype. */
bool c3_rx_owner_install(void);
void c3_rx_owner_log(void);
bool c3_rx_owner_idle(void);
#if C3_CIS_RE_RX_PINNED_HELPERS
/* Read-only target checks for the disassembled RF/RMA/RTP helper closure. */
bool c3_rx_owner_helpers_qualified(void);
#else
static inline bool c3_rx_owner_helpers_qualified(void){return true;}
#endif
