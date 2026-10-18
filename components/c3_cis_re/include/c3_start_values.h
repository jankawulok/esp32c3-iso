#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component-owned output, not a native record. Qualified template0/format29
 * only. Queries read pinned native configuration into caller-owned storage;
 * they do not write activity records, MMIO, scheduler or programmer entries. */
typedef struct { uint8_t power_index,antenna_bit7,antenna_bit6; } c3_start_values_t;
bool c3_start_values_query(c3_start_values_t *out);
