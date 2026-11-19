# C3 I2S rate planning, without clock writes

2026-10-29: new plain-C `c3_bis_i2s_rate_plan.c/.h`. No MMIO, HAL setter,
rate-changing API, heap allocation, ISR execution or live actuator. The optional
observer reads public `i2s_channel_get_info` while output is READY and logs a
zero-correction plan using driver-reported source/MCLK values. That information
is not an external oscillator calibration. Observer-OFF builds do not query it.

## Recovered constraints

Pinned IDF C3 `esp_hal_i2s/esp32c3/include/hal/i2s_ll.h` defines source/(N+b/a),
N register8bits and fractional limits512. `i2s_ll_tx_set_mclk` derives x/y/z/yn1
from a/b; `i2s_ll_tx_set_raw_clk_div` applies the temporary-divider2 workaround.
The planner independently computes rational levels and those arithmetic fields,
without packing registers or assuming the S3 one-store update is safe on C3.

Input admission: source<=200MHz, MCLK<=50MHz, +/-100ppm,2<=N<256. These are
conservative model limits, not supported-rate claims. The WHOLE proposed range
must retain one integer divider. Integer-boundary plans reject transactionally;
that is a safety policy, not proof that hardware cannot change integer divider.

For every a1..511, calculate the fractional values bracketing the exact target.
Choose the nearest representable rate on each side. Report actual rate error in
integer ppb relative to nominal MCLK. An optional arithmetic sigma-delta selector
alternates the two levels to approximate the requested average. It only returns
levels; nothing schedules/applies them. Actual dithering cadence and glitch/jitter
behavior must be qualified on hardware before use.

## Calculated resolution

Nominal160MHz source, MCLK=sample_rate*256, integer request sweep-100..+100ppm:

| Sample rate | Largest bracket gap | Largest nearest-level error |
|---|---:|---:|
|16kHz|3.219ppm|1.219ppm|
|24kHz|3.305ppm|1.560ppm|
|32kHz|6.867ppm|2.874ppm|
|44.1kHz|4.996ppm|2.483ppm|
|48kHz|3.484ppm|1.560ppm|

These are arithmetic results for those nominal inputs, not measured output
accuracy, universal worst cases over continuous requests, or new codec-profile
admission. In particular44.1kHz planner tests do not add44.1kHz BIS playback.

## Validation

`test_i2s_rate_plan.c` under ASan/UBSan:
- all201integer correction requests for five sample rates;
- exact rational bracketing and x/y/z/yn1 arithmetic reconstruction;
-10000arithmetic level selections per plan with bounded mean error;
- invalid inputs and integer-boundary rejection with unchanged output;
- combined shadow-servo/quantized-actuator simulations:30minutes at+/-50ppm,
  200selected240sample DMA blocks per simulated second, bounded phase/commands.

Focused sanitizer tests PASS. Full receiver host gate passed with initial
planner sweep tests; the subsequent combined-servo simulation also passed its
focused sanitizer run. Observer host regressions PASS. Instrumented and normal
C3 target builds PASS without compiler warnings. Default observer is restored
OFF. No flashing, external measurement or active clock adjustment.

## Remaining actuator gate

The source still contains a multi-write C3 workaround. Same integer divider and
good numerical resolution do NOT prove a safe live fractional update. Need
qualified PCM/read-start chronology, measured phase uncertainty, BCLK/LRCK/data
capture during bounded retunes, and a safe fallback/reacquisition policy before
connecting this plan to a hardware writer. Until then phase_valid0/actuatorOFF
are intentional, and no real source phase is admitted to rate correction.

## Independent rate oracle and drift reversal, 2026-10-29

The sweep now independently calculates each selected divider's rational rate
using host long-double arithmetic. This checks averaging against actual modeled
rates rather than reusing the planner's rounded diagnostic ppb values.
A one-hour simulation covers +50 ppm followed by a gradual reversal to -50 ppm
at 1 ppm per 10 seconds, with a fresh plan each second. Both pass ASan/UBSan.
These are model results, not oscillator or speaker measurements.

An exploratory abrupt +50 to -50 ppm reversal failed the 2 ms phase bound.
The current slew-limited shadow controller therefore does not establish recovery
from a sudden clock-rate discontinuity: out-of-range phase requires explicit
reacquisition. Do not widen admission or enable the actuator on this evidence.
Next implementation work must define reacquisition/mute/rebuffer behavior for
clock discontinuities before a live controller can be considered complete.
No production code, firmware configuration or hardware state changed here.
