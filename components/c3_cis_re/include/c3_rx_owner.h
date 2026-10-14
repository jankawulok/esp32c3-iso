#pragma once
#include <stdbool.h>
/* Component APIs only; no native structure or allocator prototype. */
bool c3_rx_owner_install(void);
void c3_rx_owner_log(void);
bool c3_rx_owner_idle(void);
