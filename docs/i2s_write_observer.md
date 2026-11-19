# Opt-in I2S write/EOF observer —2026-10-28

## Purpose and limits

Connect the offline ownership ledger to actual driver-selected copy destinations.
This is observational instrumentation, not an output driver replacement or clock
actuator. It identifies candidate PCM-buffer completions but does NOT establish
when GDMA began reading the buffer, FIFO/serializer position, DAC latency or
acoustic phase. `phase_valid=0` remains mandatory; active rate control is disabled.

## Isolation

`C3_CIS_RE_I2S_WRITE_TRACE` defaults OFF and requires I2S playback. When ON,
component CMake runs `tools/instrument_i2s.py` against the SDK's real
`esp_driver_i2s/i2s_common.c`. It requires SHA256
`7bfc9633a327eb2b04b9c0b9d8c97bc387215ed32e9c3a19a0ca84f911b0a362` and exactly
one reviewed write-copy site; otherwise configure fails closed. The generated
copy lives only in the build directory and replaces exactly that target source.
Original SDK bytes remain unchanged. Source/script changes trigger reconfiguration.
No copied SDK file, private driver struct or firmware blob is committed here.

The only driver additions are task-context begin/end observation calls around
the actual PCM memcpy. Source and destination buffer/offset come directly from
that code; no native layout is inferred by the component. Other I2S channels are
ignored. Unsupported/unowned writes to the observed channel invalidate its tag.
Normal builds use the original SDK source, without these calls.

## Event flow

- Output task supplies the current PCM pointer/length and metadata for one write.
- The copy hooks publish begin/end records with ticket, actual buffer, byte
  range, generation and source sample position. No allocation/logging.
- TX ISR only publishes an EOF record into the same fixed32record observer ring.
  A short critical section serializes producers; it does not run ownership or
  servo logic. Existing descriptor-address/time capture remains separate.
- Output task drains in publication order and replays the tested DMA ledger.
  An EOF between begin/end invalidates the old lease. Full contiguous commits
  can produce a candidate; partial, unknown, overwritten or stale writes cannot.
- Overflow is sticky until a new session: stop accepting chronology, retain only
  historical candidate counts and report observer_fault. Audio is not blocked or
  altered by an observation failure.

Even a completed copy before EOF may be too late for the buffer's DMA read start.
The candidate counter MUST NOT feed a live clock servo until read-start/prefetch
lead and event timing uncertainty are established. Source frame-to-presentation
mapping and continuous phase feed are also not wired by this increment.

## Validation

`python3 tools/check_i2s_observer.py` compiles production observer/model with
explicit host-only RTOS/attribute test substitutes and ASan/UBSan. Tests replay
split commits, EOF during copy, stale sessions, unowned/foreign overwrites,
untimed silence, repeated-buffer overwrite and ring overflow/reset. They model
event ordering, not RTOS races, interrupt latency, DMA prefetch or RF behavior.
Pinned generator acceptance and altered-source rejection were checked locally.

Full receiver host gate and observer host tests PASS. Instrumented C3 target
build PASS. Linked symbols show observer EOF code in IRAM and task copy hooks in
flash; original I2S source hash is unchanged. Default-OFF build verification is
recorded in status/validation. No firmware flashing or hardware measurement.

## Next gate

Capture candidate coverage and failure counters under real playback, then
establish a conservative read-start guard using driver/GDMA evidence and measured
BCLK/LRCK. Carry complete per-block source presentation references into task-side
clock mapping and shadow control only after that attribution is valid. Do not
fix gaps with guessed FIFO tags, direct writes to DMA from ISR, or clock updates.
