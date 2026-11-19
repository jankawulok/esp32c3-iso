# AirPlay surround I2S synchronization review

Reviewed2026-10-28, upstream commit
`f8aa85500126eb05e4244b79b8ca21d650e3e1c7`:
https://github.com/Kristian8606/esp32-airplay2-surround/tree/f8aa85500126eb05e4244b79b8ca21d650e3e1c7

Scope: source comparison only. No upstream code copied, no C3 runtime changes,
no flash, no claim of measured improvement or upstream synchronization accuracy.

## Confirmed source findings

- `main/audio/audio_playout.c`: fixed SPSC tag/completion queues associate an
  RTP sample position, session generation and frame count with DMA blocks.
  TX EOF callback captures local completion time and publishes a compact record;
  task code maps it into the sender clock. A missing tag faults the chronology.
- `main/audio/audio_receiver.c`: measured playout phase includes the block's
  end sample time and configured DAC/DSP latency. A bounded servo corrects
  rate/phase slowly, with filtered derivative, integral anti-windup, acquisition
  recovery, hysteresis and slow long-term centering. These are implementation
  choices, not externally verified synchronization guarantees.
- `main/audio/audio_playout.c:live_tune_init/live_bracket/live_tune_write`:
  narrow-range live fractional-divider updates keep the integer divider fixed.
  Adjacent representable rates are bracketed and dithered per block to improve
  the average rate. Upstream checks its160MHz source selection and constant
  integer divider; runtime servo requests are bounded to+/-160ppm.
- `main/network/ptp_clock_engine.c`: distinguishes noisy clock samples and clock
  steps from long-term crystal drift. AirPlay uses PTP/RTP; BIS should use its
  own ISO event/sample timeline, not add a PTP stack.
- Upstream README explicitly says the non-third-party repository has no license
  grant yet. Reuse architecture ideas through an independent implementation;
  do not transplant its source into our reusable component.

## Our current gap

`c3_bis_clock.c` tracks radio anchors; it does not discipline DAC sample rate.
`c3_bis_pcm_output.c` copies PCM into a fixed four-slot ring, writes10ms frames,
counts DMA bytes/completions, and samples local EOF time. It does not attach a
stream sample position/presentation time/session generation to each DMA block,
compare physical completion with its intended timeline, or apply rate feedback.
Its header explicitly marks clock drift/presentation sync pending. Queue depth
alone is affected by decode/task jitter and cannot establish speaker phase.

## C3-specific constraints confirmed in pinned IDF source

IDF `esp_driver_i2s/include/driver/i2s_common.h` documents rate tuning for READY
state. `i2s_common.c:i2s_channel_tune_rate` uses the HAL divider setter and
HWv2 update operation. Presence of this API is not proof of glitch-free active
retuning; do not silently rely on the implementation bypassing a state guard.

C3 `esp_hal_i2s/esp32c3/include/hal/i2s_ll.h:i2s_ll_tx_set_raw_clk_div` explicitly
implements the double-division workaround: temporary integer divider2, several
fractional-field writes, then target integer divider. An unqualified active call
could disturb BCLK; disabling/re-enabling on every correction is also unsuitable.
C3 exposes fractional x/y/z/yn1 fields, but upstream's single-store bypass and
per-block dithering have NOT been validated on C3. Shared TX/RX MCLK and HWv2
update/latch behavior also need accounting. No APLL path should be assumed.

## Recommended independent implementation order

1. Observation only: carry ISO-derived sample position and presentation target
   through decode/PCM submission; tag each actual DMA-sized block with session
   generation. Preallocated completion ring; ISR timestamp/counters only.
2. Correlate controller and ESP timer clocks with bounded paired samples and
   wrap handling. Estimate scheduled sample end, not packet arrival or task wake.
   Account for I2S FIFO/serializer and DAC delay; DMA EOF is an observation point,
   not a proven acoustic timestamp.
3. Run a shadow rate estimator for long captures: report phase, ppm slope,
   completion jitter, queue depth, underruns and discontinuities without changing
   clocks. Exclude PLC/start/stop/session changes from crystal-drift learning.
4. Preload DMA and align the first intended sample to a common presentation
   target; preserve the same sample count across packet loss/PLC. Larger phase
   discontinuities require explicit reacquisition, not aggressive rate chasing.
5. Compare C3 clock tuning against measured BCLK/LRCK and glitches before enabling
   a bounded task-owned rate servo. Start with a small conservative range and
   measure representable resolution. Dithering is optional only after that test.
   If live divider changes cannot be qualified, evaluate task-based fractional
   resampling with fixed buffers/CPU budget rather than periodic whole-frame
   drops/repeats. Both channels must share one correction/timeline.

A useful first change is tagged DMA completion plus shadow phase/rate reporting.
This improves evidence without risking the working RF scheduler or output clock.
Do not copy upstream gains, large AirPlay buffers, double-precision PID workload
or dual-core task placement into the unicore C3. For multi-speaker use, all
receivers need a common ISO presentation target and independent DAC drift control.
The public ISO API should expose/preserve timing; physical output compensation
belongs in the playback/output layer, not fabricated controller timestamps.

Detailed next work: [I2S synchronization implementation plan](i2s_sync_implementation_plan.md).


## Recheck against live C3 implementation, 2026-10-30

User reports slow audible divergence after enabling automatic correction.
Fresh upstream main checkout is still f8aa85500126eb05e4244b79b8ca21d650e3e1c7,
the same commit reviewed above. This is a comparison with our newer actuator,
not a claim of a new upstream fix. The earlier "Our current gap" section is
historical: timestamped startup, physical sample counting and experimental
public-API feedback now exist; see i2s_presentation_start.md.

CONFIRMED source behavior:
- audio_playout.c:live_tune_init reads actual source selection and integer
  divider, requires PLL160M selection2, and verifies the integer remains fixed
  over the entire admitted correction range.
- live_level_reg/live_tune_write/live_dither_step write the fractional control
  word only, retaining reserved bits. They do not execute the SDK's temporary
  integer-divider2 sequence. The integer divider and DMA are left running.
- live_bracket searches the two closest rational levels and sigma-delta selects
  between them after successful PCM block writes. This produces a finer modeled
  average than choosing one representable frequency. Its correctness/accuracy
  here is a source claim, not our hardware verification of that project.
- audio_receiver.c: tagged EOFs are compared to sample end-time in the master
  PTP clock, with filtering. Control calculates at1Hz. Within its good zone it
  holds learned rate and estimates slope over15s, separately treating reference
  jumps. Centering aims for0slope within50us; outer phase recovery uses15s time
  constant. Those numerical targets are not guarantees of speaker accuracy.

C3 differences CONFIRMED from our code/pinned SDK:
- We still call public i2s_channel_tune_rate for real changes. The new no-op
  suppression avoids redundant calls, but each real change still takes the
  multi-write LL path including temporary divider2.
- Our fixed-point bracketing/sigma-delta arithmetic already exists in
  c3_bis_i2s_rate_plan.c, but is not connected to a live writer.
- Feedback uses one-second mean phase minus the first accepted mean, not the
  upstream15s centering/slope estimator. Removing the initial mean avoids
  claiming unknown fixed FIFO/DAC latency as clock error; it also cannot remove
  an initial inter-device acoustic offset.
- C3 i2s_struct.h documents x/y/z at bits18/9/0 (9bits each), yn1 at27 and
  reserved upper4bits in tx_clkm_div_conf, and source selection2=PLL160M.
  The LL arithmetic is consistent with the upstream field formulas. Matching
  layouts do NOT establish that bypassing the C3 workaround is glitch-free.

LIKELY: fractional-only actuation plus slower slope learning can reduce both
clock-change disturbances and rate hunting. UNKNOWN: safe C3 live latch/update
behavior and measured acoustic improvement. No new hardware limit established.
The source underflows already observed remain a separate defect; a clock
actuator cannot repair encoded silence inserted by the nRF.

Next independent C3 work:
1. Read-only runtime audit of source selection, actual integer/fractional word,
   TX/RX clock ownership and mode. Decode using pinned C3 definitions only.
2. Default-OFF bounded fractional-only actuator: preserve integer/source/
   reserved bits, verify ownership and unchanged integer for every level. No
   allocation or ISR logging; output task sole writer. Stop on invariant loss.
3. Validate one small fractional update with continuous sample/EOF chronology
   and BCLK/LRCK observation where available before per-block dithering.
4. Connect existing rational planner only after that test passes. Distinguish
   requested mean ppm, both instantaneous levels and measured phase slope.
5. Add fixed-point15s robust slope/learn-and-hold control; replay jitter, PLC,
   timestamp steps and oscillator drift before a multi-minute listening test.
   Retain16ms recovery and30ms presentation to avoid confounding changes.
6. Qualify tagged physical PCM/DMA timing and measure the Sony/C3 offset; treat
   constant offset and sample-rate drift separately. Do not blindly change BASE.

This recheck changed documentation only. Current speaker firmware was not
reflashed, no upstream implementation copied and no direct C3 register written.
