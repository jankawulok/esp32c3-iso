#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Pure arithmetic for pinned C3 HAL limits. No register packing or writes.
 * Source/nominal values must come from actual driver information. */
typedef struct {
    uint16_t integer,a,b,x,y,z;
    bool yn1;
    int32_t actual_ppb;
} c3_i2s_rate_level_t;
typedef struct {
    c3_i2s_rate_level_t low,high;
    int32_t requested_ppm;
    uint32_t high_weight,weight_total,accumulator;
} c3_i2s_rate_plan_t;
bool c3_i2s_rate_plan(uint32_t source_hz,uint32_t nominal_mclk_hz,
    int32_t ppm,c3_i2s_rate_plan_t *out);
/* Select an arithmetic level only; does not apply it to hardware. */
bool c3_i2s_rate_plan_next(c3_i2s_rate_plan_t *,c3_i2s_rate_level_t *out);
