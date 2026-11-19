#pragma once
#include "c3_bis_i2s_rate_plan.h"
typedef struct {
 uint32_t control,format,fraction,source_select,integer;
 bool rx_running,rx_mclk,tx_clock_active,tx_running;
} c3_i2s_fractional_observation_t;
typedef struct {
 c3_i2s_rate_plan_t plan;
 uint32_t source,nominal,control,format,word,integer,steps,writes;
 int32_t command;
 bool ready,fault;
} c3_i2s_fractional_t;
/* Pure policy; observed C3 register fields supplied by the platform adapter.
 * No MMIO, allocation or SDK private structures. Failure never returns a write. */
bool c3_i2s_fractional_init(c3_i2s_fractional_t *,uint32_t source,uint32_t nominal,
 const c3_i2s_fractional_observation_t *);
bool c3_i2s_fractional_target(c3_i2s_fractional_t *,int32_t ppm);
bool c3_i2s_fractional_step(c3_i2s_fractional_t *,const c3_i2s_fractional_observation_t *,
 uint32_t *word,bool *write);
