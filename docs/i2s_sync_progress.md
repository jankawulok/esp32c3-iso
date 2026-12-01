# PCM/I2S observation implementation — 2026-10-28

> [!NOTE]
> **Historical milestone (2026-10-28)**: Initial PCM observation increment only. Later I2S presentation start and fractional clock actuator work are documented in [`i2s_presentation_start.md`](i2s_presentation_start.md), [`i2s_fractional_actuator.md`](i2s_fractional_actuator.md), and [`status.md`](status.md).

Implemented first observation increment of the [plan](i2s_sync_implementation_plan.md).
This is not completed per-descriptor PCM attribution, a phase estimator, or a
clock servo. No hardware execution or flash performed.

## Code

- New plain-C `c3_bis_pcm_tracking.c/.h`: fixed timeline/tag state, sample index,
  stream generation, enqueue local time, estimated controller-domain presentation
  HUS, BN1 event counter and PLC flag. Counter gaps retain missing sample
  intervals; duplicate/stale metadata and overflow reject transactionally.
- `c3_bis_pcm_output_push_timed`: same PCM copy/ownership as existing push.
  Sample player mono/interleaved stereo and dual-BIS decoder forward metadata.
  Untimed diagnostic callers retain the old push API. Invalid timing metadata
  falls back to untimed tagging rather than discarding audio. Neither path
  changes samples, buffering, gain, bitrate or clock.
- Fixed32record DMA observation ring captures buffer address, byte count,
  local32bit EOF time and session generation in ISR; no allocation/logging.
  Writer task drains records and measures repeated-descriptor cycle bounds.
  These intervals include IRQ timing uncertainty and are not DAC phase.
- Task progress shows timed/PLC counts, metadata rejects, PCM ring wait maximum,
  trace drops, observed/unknown EOFs and partial/failed writes. `phase_valid=0`
  is explicit. Startup trace overflow is diagnostic only and cannot authorize
  clock changes. No per-block controller-clock reads were added to ISR.

## Driver evidence and remaining gate

Pinned IDFfff9895c82d744c7237be8847347bdd1b07c6643,
`components/esp_driver_i2s/i2s_common.c:i2s_channel_write` obtains its DMA buffer
from a queue, may reset a partial buffer cursor when that queue is nearly full,
and copies portions of a caller's write across descriptors. Thus one PCM write
is not one DMA block and a naive independent FIFO tag queue is not proof of
which samples actually completed. Observations currently do NOT join PCM tags
to EOFs, do NOT estimate output phase and do NOT command clock adjustments.

Next recover/qualify an exact write-commit/descriptor association using an
explicit supported driver interface or a narrowly reviewed driver observation
hook, not private structure guesses or sample matching by content. Handle partial
writes, initial silence, queued-buffer abandonment and session restarts before
using tags as a rate-control reference. Keep ISR limited to records.

Then map controller and ESP clock domains, validate a shadow phase/rate estimator,
and qualify the C3 active-divider update sequence against BCLK/LRCK. Public
rate-tuning presence alone is not proof of glitch-free live adjustment; C3 HAL
uses a temporary divider2 workaround. No live-clock bypass/resampler enabled.

## Validation

- New timeline test PASS under ASan/UBSan: counter wrap, absent intervals, PLC,
  local enqueue-time wrap, duplicate/stale rejection with unchanged output/state,
  untimed fallback/reset, arithmetic overflow and invalid inputs.
- New test registered in full receiver host gate: PASS (radio not tested).
- Fresh normal player/I2S target build PASS. Final timestamp-cycle telemetry
  increment target build also PASS without compiler warnings. Dual-BIS conditional call site
  edited but not separately target-qualified in this increment.
- Existing old normal build directory failed regeneration because its generated
  picolibc specs/config files were missing. Fresh build created outside repository
  at `/private/tmp/c3-pcm-observe-build`; no SDK version change or workaround.
- Only nRF USB visible during check; C3 live timing/clock qualification unavailable.
  No assertion, dropout or synchronization improvement inferred from host tests.

Persistent new storage: four PCM metadata tags,32 DMA records, up to8 observed
buffer identities/times and bounded counters. No new task/heap allocation.

Next offline increment implemented: [ownership/clock/shadow models](i2s_playout_models.md). They have no live callers and do not change phase_valid0 or enable clock tuning.
