# Offline playout ownership, clock mapping and shadow control

2026-10-28; pure C models in `c3_bis_playout_model.c/.h`. No live caller,
controller/MMIO access, allocator or clock actuation. These models do not complete
the live PCM-to-descriptor association. Build inclusion checks target compilation;
unused functions may be removed from the final image.

## Driver contract recovered

Pinned IDFfff9895c82d744c7237be8847347bdd1b07c6643:
`i2s_common.c` creates a descriptor_count-1 address queue. TX EOF invokes on_sent,
then can evict its oldest queued address if full, auto-clears according to mode,
and publishes the completed buffer address. `i2s_channel_write` consumes queue
addresses, resets its cursor not only at a full block but also under queue
pressure, and can spread one caller buffer across descriptors. Therefore an
independent submission FIFO cannot establish actual PCM completion chronology.

The new fixed8slot ledger requires explicit buffer identity and write-commit
evidence. Partial commits must be contiguous in buffer offset AND source sample
position. EOF accepts timing only for a fully committed block, then invalidates
its token and clears coverage. Startup/partial/abandoned contents are unknown.
An EOF during copy makes the old token stale. Both generation and token are
checked; wrong-session events cannot retire new data. Token wrap disables reuse
until a new generation. This models verified events, not private driver buffer
selection; no original IDF ABI or memory layout is recreated.

Remaining live integration: obtain an actual driver-selected buffer/offset and
copy-commit ordering through a supported interface or narrowly reviewed observer
hook. The public write result alone does not provide that evidence. Serialize
observation order and invalidate chronology on trace gaps/overflow before joining
the ledger to actual DMA callbacks. No guessed callback FIFO matching is enabled.

## Clock map

Pure model accepts bracketed ESP before/after readings and controller raw HUS.
It uses the midpoint with uncertainty, handles controller wrap, rejects brackets
wider than50us, backwards/ambiguous time, baselines below1second or above30seconds,
and fitted slopes outside500ppm. These are conservative model admission settings,
not measured C3 accuracy or a claim about all source oscillators. Rejection leaves
the fitted map unchanged. A generation reset explicitly clears old mapping.

Projection uses the measured rational slope, permits at most2seconds of
extrapolation, checks arithmetic, and adds uncertainty for read brackets, fitted
slope and bounded holdover drift. Its results are estimated local timestamps;
FIFO/DAC/acoustic latency is outside this model. Real paired-read acquisition,
latency distributions and long-run fit stability remain unqualified.

## Shadow controller

Fixed-point PI, explicit positive-phase-means-output-late convention. Simulation
parameters: command bound100ppm, slew1ppm per accepted update, updates1–2seconds,
phase acquisition boundary2ms, uncertainty gate100us and50us integral deadband.
Integral is bounded and freezes while slew/saturation prevents useful correction.
Invalid timing/large phase/long gaps reset integral learning while holding the
last command; rejected samples never write caller output. New stream generation
requires fresh acquisition. There is no hardware-rate call or live feed.

These settings are test parameters, not a recommended final servo tuning. First
coarse integral design failed the drift simulation; fractional fixed-point
accumulation and slew-aware anti-windup now pass the listed simulations. Large
phase jumps require explicit acquisition rather than an aggressive catch-up.
Runtime integration must distinguish desired and actually applied/quantized
clock rate, and reset/reacquire safely on output restart.

## Validation and limits

`tests/test_playout_model.c`, registered in full receiver host gate:
- startup silence, complete/split commits, sample discontinuity;
- partial abandonment, EOF during copy, stale session and token reuse;
- +100/-100ppm clock-map fixtures, controller wrap, short/invalid reads,
  projection bound and unchanged state on rejection;
- 30minute synthetic0/+50/-50ppm oscillator simulations with periodic20us jitter;
  bounded command/slew, terminal phase<500us and rate error<12ppm in these fixtures;
- timing uncertainty and generation reset behavior.

Focused ASan/UBSan PASS; normal C3 player target build PASS without compiler
warnings. Full receiver host gate PASS (radio not tested).
Synthetic phase and drift are NOT measured playback accuracy. No external clock,
queue-concurrency, RF or I2S glitch qualification performed; no flashing.

Next: integrate exact write-commit observation, then shadow-only phase
measurements. Only after those pass should a C3-specific rate actuator be enabled.

## Discontinuity latch (2026-10-29)

The task-side shadow model now latches `reacquire_required` for phase outside
+/-2 ms, an observation gap above 2 s, or backwards local time. It holds the
previous command, clears integral learning, and leaves rejected-call output
unchanged. Valid-looking samples in the same generation cannot clear the latch.
A new PCM generation clears it and requires a fresh baseline before updates.
The owner must actually reanchor/rebuffer before changing generation; changing
only a label is not recovery. Transient chronology/uncertainty rejection still
holds command and clears integral without requiring a new generation.

Sanitizer tests cover both phase-error signs, time gaps, backwards time, latch
persistence and fresh-generation admission. Constant-drift and gradual-reversal
rate simulations still pass. This is a recovery guard, not a live mute/rebuffer
implementation. Those owner actions and glitch-safe clock actuation remain
pending; actual phase admission remains disabled. No flashing.
