#pragma once

#include <stdint.h>

/* Task-side diagnostics for the default-off pass-through dispatch probe. */
void c3_kernel_dispatch_probe_snapshot(uint32_t *installed,
                                       uint32_t *calls,
                                       uint32_t *rx020b_seen,
                                       uint32_t *stock_override,
                                       uint32_t *handler_match,
                                       uint32_t *handler_mismatch,
                                       uint32_t *selected,
                                       uint32_t *delegated,
                                       uint32_t *last_dest_source);
