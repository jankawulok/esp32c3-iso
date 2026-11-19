#pragma once
#include <stdint.h>
/* Test-only SDK HAL arithmetic shim; no register access. */
typedef struct { uint32_t integer,denominator,numerator; } hal_utils_clk_div_t;
void i2s_hal_calc_mclk_precise_division(uint32_t,uint32_t,hal_utils_clk_div_t *);
