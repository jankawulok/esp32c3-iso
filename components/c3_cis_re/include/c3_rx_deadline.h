#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Component arithmetic only: controller28bit coarse/625HUS fine.
 * budget_us starts at the scheduled anchor. Return ceil(remaining HUS/2).
 * Reject expired/invalid targets and horizons over one fixed10ms interval.
 * Does not read a clock, arm a timer or write controller state. */
bool c3_rx_deadline_delay_us(uint32_t now_coarse, uint32_t now_fine,
                             uint32_t anchor_coarse, uint32_t anchor_fine,
                             uint32_t budget_us, uint32_t *delay_us);
