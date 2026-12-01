#pragma once
#include <stdint.h>
#include <stdbool.h>
/* Fixed-point slow learning over >=15s of one-second phase means.
 * Positive phase = DAC late; positive correction speeds DAC up.
 * Not an acoustic latency calibration. Caller excludes discontinuities/PLC. */
typedef struct {
 uint64_t start_us,last_us;
 int64_t sx,sy,sxx,sxy;
 uint32_t points,windows,resets;
 int32_t command_ppm,last_phase_us,slope_ppm;
 bool started;
} c3_bis_rate_center_t;
bool c3_bis_rate_center_observe(c3_bis_rate_center_t *,uint64_t local_us,
 int32_t relative_phase_us,int32_t *command);
