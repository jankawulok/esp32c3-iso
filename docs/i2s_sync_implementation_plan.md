# C3 BIS speaker: I2S presentation and clock synchronization plan

Status: in progress, updated2026-10-30. Timestamped stereo startup is now live;
experimental automatic rate feedback is being qualified. Prior evidence: [upstream review](airplay_i2s_sync_review.md).

## Objective and scope

Make decoded PCM follow the broadcast's presentation timeline rather than an
independent free-running DAC clock. Support continuous stereo playback and,
eventually, multiple C3 speakers with aligned output. Keep RF scheduling and the
working official ISO receive interface intact.

Initial qualification profile: the existing48kHz/10ms, unencrypted/unframed,
2M, BN1, PTO0, three-copy stream; cover single selected BIS and the currently
admitted two-BIS100byte/channel stereo profile. Do not combine this work with
bitrate, scheduler, ACL coexistence, codec, amplifier gain or latency changes.
Use plain C, static state/rings and task-side computation. ISR/controller
callbacks publish bounded records only. No allocation in steady-state paths.

The receiver component preserves/exposes correct ISO timing. Output phase,
DAC delay, PCM buffering and clock discipline belong in the reusable playback
module, not in fabricated ISO timestamps. Preserve official header compatibility.
No upstream source copying: implement independently from the reviewed concepts
and pinned Espressif interfaces/register evidence.

## What is established, and what is not

CONFIRMED from local source:
- `c3_bis_clock.c` disciplines radio-anchor tracking, not I2S sample rate.
- `c3_bis_pcm_output.c` has a fixed PCM ring and DMA counts/EOF local timestamps,
  but no per-block sample timeline or feedback loop.
- ISO/frame views carry estimated anchor/synchronization/presentation metadata;
  public ISO timestamps are not automatically DAC presentation times.
- Pinned C3 HAL divider updates use a temporary divider2 workaround. The public
  `i2s_channel_tune_rate` contract documents READY-state tuning. A working S3
  direct-store implementation does not establish safe live C3 tuning.

UNKNOWN pending tests:
- Clock-domain mapping accuracy under live BLE/RTOS load.
- Exact relationship of DMA EOF, I2S FIFO/serializer completion and DAC output.
- Achievable C3 rate resolution and glitch-free active update sequence.
- Long-run phase error, oscillator bias, and multi-speaker acoustic alignment.

## Ownership and proposed module boundaries

Names below are proposed interfaces/modules, not existing implemented APIs.
Keep hardware/undocumented details under `components/c3_cis_re`:

- Extend `c3_bis_pcm_output.c` with bounded DMA tags/completions and output stats.
- Add `c3_bis_playout_timeline.c/.h`: stream generation, sample positions,
  sequence/timestamp extension, PLC continuity and expected output times.
- Add `c3_bis_clock_map.c/.h`: bounded controller/ESP-time correlation with
  uncertainty, discontinuity detection and holdover.
- Add `c3_bis_playout_servo.c/.h`: task-only fixed-state phase/rate estimator,
  initially shadow-only, later bounded control with anti-windup.
- Add `c3_bis_i2s_rate.c/.h` only after hardware evidence supports a safe actuator.
- Example decode/pairing worker forwards timing sidecars; applications using
  official ISO headers need no replacement of those headers.

One output-owner task serializes I2S writes, clock requests and lifecycle changes.
Dual-BIS channels become one interleaved stereo sample timeline and one clock
correction; never run separate L/R clock servos. Existing radio ownership and
queue-retirement checks are untouched.

## Step1 — Baseline and timestamp audit

Record current IDF/controller revisions, chip revision, build settings, stream
profile, I2S source/dividers, DMA geometry, prebuffer and DAC wiring. Save a
reproducible baseline outside Git. Audit the exact meaning and clock domain of
public ISO `ts`, frame `sync_hus` and `presentation_hus`; include BIS offsets,
BIG delay, presentation delay and wrap behavior. Do not assume these fields are
interchangeable or add a delay twice.

Capture at least10minutes of stable audio with progress logging off the owner
path. Record losses/PLC, SDU latency, PCM queue occupancy, dropped frames,
silence writes and DMA EOF counts. Distinguish a software silence write from
proven DMA starvation. Keep current latency settings for comparisons.

Exit: documented timing equation for a sample's intended presentation, unchanged
working baseline, and explicit measurement limitations. If existing asserts or
retirement instability occur, analyze before enabling any control experiment.

## Step2 — Carry timing through decoding, observation only

Create a fixed metadata sidecar containing stream generation, extended sample
index, frame sample count, source timestamp/presentation target, validity/PLC and
clock-domain/uncertainty flags. Copy it with PCM into the existing ring without
retaining borrowed ISO payload pointers.

- Advance the timeline by sample count for every due frame, including PLC.
- Copies/retransmissions must not advance playback twice.
- Align both BIS channels to one SDU/sample interval; preserve independent PLC.
- Reject stale generation/sequence/timestamp data and arithmetic overflow.
- A restart, clock reset or large discontinuity creates a new generation.
- Missing timestamps must not produce invented timing confidence; retain a
  clearly marked continuity-only/unsynchronized fallback.

Exit: no clock changes, no new audible behavior; host tests cover wraps,
duplicates, late frames, missing L/R, PLC, restart and same-rate reacquisition.

## Step3 — Associate actual DMA blocks with sample positions

Split/track output according to actual DMA sample geometry. Do not equate one
10ms `i2s_channel_write` with one EOF: current DMA blocks are240sample frames,
and their duration depends on sample rate. Handle partial writes and driver
initial silence/preload explicitly.

Use a preallocated SPSC tag ring (owner->ISR) and completion ring (ISR->owner).
A tag identifies generation, first/end sample index, number of samples and
whether output is program/PLC/silence. ISR captures a compact local EOF timestamp
and publishes the corresponding completion. Never log, allocate, calculate PID,
change clocks or call controller functions in this callback.

Audit descriptor order and driver write/preload semantics before matching tags.
On mismatch, ring overflow or unknown descriptor: invalidate timing, freeze
correction and require a clean output resynchronization; never silently shift
sample associations. Reject old-generation completions after stop/restart.

Exit: tagged sample totals match known submitted/completed data over repeated
start/stop and partial-write/failure injection. No underrun/drop regression from
added tracing. Report memory cost and queue high-water marks.

## Step4 — Map clocks and measure output phase

Acquire bounded paired observations of controller time and ESP local time from
safe task context using existing evidence-backed ABIs. Bracket reads and retain
span/uncertainty; reject preempted or ambiguous samples. Extend modular counters
and fit a stable affine mapping with bounded state. Use source/controller sample
time as reference, not decode completion, packet arrival or task wake time.

For each valid completion compare measured block-end time with its expected
sample-end target in the same domain. Model FIFO/serializer and configurable
DAC delay separately. EOF timing alone is not an acoustic measurement.

Publish low-rate task summaries: phase/error bounds, drift estimate, mapping
uncertainty, queue occupancy, completion jitter, loss/PLC and generation faults.

Exit: shadow-only phase/drift traces over at least30minutes, a known sign
convention, and no claim of accuracy tighter than mapping/measurement uncertainty.
Validate against BCLK/LRCK or an external capture when hardware is available.

## Step5 — Shadow controller, no hardware actuation

Start with a small bounded rate estimator/PI controller; add derivative or
fractional-level dithering only if evidence shows a need. Use integer/fixed-point
math with saturation, filtered phase, deadband and anti-windup. Do not copy the
AirPlay PID gains or assume its buffering/CPU budget matches C3.

Track acquisition, locked, holdover and reacquire states. Do not learn oscillator
bias from startup, clock steps, empty queues, unmatched completions or catch-up
bursts. Preserve sample continuity through valid PLC; treat its timing confidence
separately from RF packet quality. Separate startup phase correction from slow
steady-state frequency correction.

Synthetic tests: positive/negative oscillator offset, quantized actuator model,
measurement jitter/outliers, missing observations, pauses, wraps, restarts,
false clock steps and buffer pressure. Verify correct feedback sign, bounded
commands, no integral windup, and stable recovery. Select numeric bounds from
Step4 measurements and simulation before live tuning; do not invent a universal
ppm range or synchronization guarantee.

Exit: shadow output predicts correction of observed drift and stays inactive
when observations are invalid. Preserve a clock-control-OFF default.

## Step6 — Qualify a C3 rate actuator separately

Inventory the actual source clock, divider fields, fractional resolution and
HWv2 update/latch behavior from C3 headers/HAL/call sites. Confirm integer-divider
boundaries over the proposed correction range. Do not transplant S3 addresses,
bit packing or a one-store bypass by analogy.

Test on a dedicated output build, initially silence then a known tone, with
logic-analyzer/capture evidence of BCLK/LRCK continuity and data integrity. Keep
BLE radio timing unchanged. Check positive/negative small rate changes, repeated
updates, boundaries, reset/restart and shared-clock effects. Stop on glitches,
asserts, underrun regressions or unexplained clock changes.

Compare public READY-state tuning, a separately justified C3 live update, and
fixed-buffer fractional resampling. Do not stop/restart I2S every servo tick or
quietly use undocumented RUNNING-state API behavior. If live tuning cannot be
qualified, choose a measured task-side resampler or retain observation mode;
this does not block Steps1–5. Any lower-level actuator stays isolated/optional.

Exit: supported correction range/resolution, update latency and glitch evidence
are recorded. Software-only simulations do not satisfy this hardware gate.

## Step7 — Startup alignment and bounded closed loop

Preload known PCM/silence with tags, then start the intended first sample against
a future common presentation target. Account for startup/DMA/DAC delays and
available task/interrupt timing precision; do not promise sample-accurate enable
from a FreeRTOS delay. Define behavior for late start and insufficient prefill.

Enable the qualified actuator behind an opt-in setting. Apply small task-owned
corrections at a low cadence. Freeze on mapping/tag faults and use explicit
reacquisition for large phase jumps; never compensate by repeating/dropping
whole LC3 frames. Keep stereo corrections identical and preserve PLC chronology.

Exit: bounded phase and queue trends improve against the identical OFF baseline
without new clicks, PCM drops, radio misses or retirement failures. Confirm
rollback to the unmodified fixed-rate path after a clean lifecycle transition.

## Step8 — Continuous and multiple-speaker qualification

Run OFF/ON comparisons at identical buffer/latency settings: first30minutes,
then at least2hours, extending if drift/recovery is inconclusive. Exercise
music/tone, silence, packet loss/retransmissions, PLC, restart/reacquisition and
single-/dual-BIS playback. Track distributions and drift slopes, not just means.

For two C3s, compare LRCK/data or calibrated acoustic captures against the same
source sample positions. Each receiver has its own DAC clock servo but shares
the broadcast presentation target. Include DAC/amplifier path delay and timestamp
uncertainty; state measured alignment and limits rather than claiming identical
speaker output from matching packet counters.

Only after stability is established should we reduce buffers/presentation delay
or extend sample rates/bitrates. Keep the earlier latency TODOs separate so their
effects can be measured independently.

## Deliverables and definition of done

- Source-to-DAC timing/clock-domain document and measured baseline.
- Fixed metadata/tag/completion rings and task-side diagnostics.
- Tested shadow estimator and optional qualified C3 rate actuator/resampler.
- Startup/holdover/reacquisition policy with explicit failure handling.
- Build/host-test results plus live traces and external measurements outside Git.
- Documentation separating estimated ISO timestamps, observed EOF times and
  measured DAC/acoustic output timing, with CONFIRMED/LIKELY/UNKNOWN findings.

First implementation batch: Steps1–3 only. No live divider writes or firmware
flash implied by this plan. Later batches:4–5 (measurement/shadow),6 (hardware
actuator gate),7–8 (closed-loop and multi-speaker validation).

###2026-10-29 implementation update

Observation/tagging, pure ownership/map/shadow models, an opt-in pinned write observer, candidate timing pipeline and pure rate-quantization planner now exist. See status and linked evidence documents. Exact DMA read-start/DAC phase and glitch-free C3 active retuning are NOT qualified; the plan's hardware gates remain, observer defaults OFF, and no clock actuator has been enabled.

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

## Explicit playback recovery primitive (2026-10-29)

`c3_bis_pcm_output_abort_for_reanchor()` is a task-only operation for the sole
PCM producer, serialized against begin/end. It asks the writer to discard queued
PCM, waits for parking, then disables I2S. An in-flight write may complete first;
this is not an instantaneous amplifier mute. Normal end still drains its queue.
The next explicit begin preloads every DMA descriptor with silence through the
public READY-state API, creates a fresh generation, and uses normal prebuffering.
Fresh frames must be reanchored by the caller; restarting is not timestamped DAC
presentation. It does not restart radio reception or reset the LC3 decoder.

Evidence: pinned IDF `i2s_channel_disable` resets curr_ptr/rw_pos and TX queue;
`i2s_channel_preload_data` starts from descriptor zero when curr_ptr is NULL and
continues across descriptors. No private layout access or SDK modification.
Recovery timeout, disable failure, or failed/partial preload latches restart
refusal until reboot, rather than reusing uncertain DMA state.

No automatic caller is enabled. Shadow admission is still unqualified, and no
clock adjustment is performed. Target build verifies API linkage; hardware
parking, silent preload and resumed audio still require a C3 test. No flashing.

### Recovery failure-injection checks

`tools/check_pcm_recovery.py` compiles the actual PCM output translation unit
against explicit test-only SDK shims. ASan/UBSan runs pass for DMA descriptor
counts 2, 3 and 4: queued PCM discard, full silent preload before enable, new
session generation, writer timeout, disable failure and failed/partial preload.
The latter failures block subsequent begin. Added to the receiver host gate.
Observer regression also passes. The shim supplies a simulated park receipt;
it does not execute the FreeRTOS writer or establish concurrency/DMA correctness.
Live recovery remains manually invoked only, with no automatic timing trigger.

### Real writer-loop host execution

Recovery tests now execute the production writer loop with a deterministic
notification/driver shim. Verified: normal stop drains three queued frames;
discard before writing submits no PCM; a discard request during the first
write permits that in-flight completion and discards the remaining queue.
Silence preload must finish before TX enable; an injected enable failure also
latches restart refusal. ASan/UBSan pass for all 2/3/4 descriptor configurations.
This strengthens lifecycle coverage but remains single-threaded host execution,
not proof of RTOS interleavings, hardware DMA consumption or acoustic output.
C3 is absent from current serial inventory; no hardware experiment or flash.

### Next hardware acceptance experiment

Keep live clock actuation disabled. First capture baseline observer coverage and
fault counters during stable playback. From the sole PCM producer, pause pushes,
call abort_for_reanchor, require ESP_OK, and record the stop receipt. Call begin
with the same admitted rate/layout, then supply fresh timed frames using a new
presentation reference. Verify generation change, bounded silence, no old audio
replay, no ring corruption and resumed observer candidates. Repeat before and
during queued playback; do not retry after a latched failure. Inspect BCLK/LRCK
and data to establish the real stop/restart boundary. This experiment does not
qualify phase alignment or glitch-free live rate retuning by itself.

## Planned nRF → C3 wired latency experiment

User-proposed experiment: transmit silence from the nRF, then insert a known
LC3 tone frame. Detect its decoded PCM on C3 and return a GPIO edge to the nRF.
Connect a spare C3 3.3 V output to a spare nRF input plus common ground. Pin
selection and wiring remain pending; do not use I2S, boot/strap or occupied pins.
The nRF timestamps the source marker and returned edge with its own hardware
timer/capture, avoiding cross-device clock synchronization.

### Source marker and tone

Generate the silence/tone locally in the nRF test source to exclude Mac USB/audio
buffering. Use valid LC3 encoded silence followed by a distinctive tone burst;
identify the marked frame and its first intended non-silent sample. Record the
chosen start boundary explicitly: source-frame admission or actual radio packet
TX start. They measure different latency and must not be mixed. For a radio
reference use a verified RADIO event captured through hardware timer/PPI, with
known packet/sample offset. Do not assume a host enqueue timestamp is airtime.
Preserve ordinary BIS framing, channel hopping and retransmissions. A recovered
copy may naturally increase observed latency. Repeat separated bursts after
steady silence and keep source/return timestamps and frame identities.

### C3 trigger modes

1. **Decoded PCM:** detect the first sample above a fixed, documented absolute
   amplitude threshold after an armed silence interval and raise GPIO once.
   Use a threshold instead of `sample != 0`: LC3 silence/quantization and PLC can
   produce small nonzero samples. Distinguish valid decoded data from PLC; PLC
   alone must not trigger. This measures transport/buffering/LC3 decode latency,
   not queued playback latency. Detect in the normal decode task.
2. **Estimated I2S output:** carry the detected sample marker through the PCM tag
   and DMA ownership path. Raise GPIO on the corresponding block completion,
   recording the marker's position in that block. Subtract the samples between
   marker and block end to estimate the first marked sample's output time.
   Include the known source marker offset in the calculation. This includes PCM
   and DMA queuing, with remaining FIFO/serializer/IRQ observation uncertainty.
   Never substitute an arbitrary next EOF for verified marker/block ownership.

The user accepts DAC/amplifier delay as negligible for this experiment. Results
will therefore be labeled source-to-decoded-PCM or estimated source-to-I2S,
without claiming measured acoustic latency. GPIO capture at the nRF removes
its software interrupt timestamp jitter, but does not remove C3 trigger delay.
In DMA mode keep callback work bounded: marker check, GPIO edge and compact
preallocated record only; drain/log from a task. No allocation in packet paths.

### Measurements and acceptance

- Rearm/reset GPIO between bursts; use fixed preallocated marker/result storage.
- Reject ambiguous markers, stale generations, unknown DMA ownership, capture
  overflow, missing edges and PLC-only detections; count them separately.
- Report sample rate/profile, selected BIS/copies, buffering configuration,
  timestamp boundary, threshold and uncertainty alongside min/median/max and
  jitter over repeated bursts. Separate startup from steady-state observations.
- Compare decoded-PCM and DMA modes to quantify playback queuing; repeat after
  any buffering or clock-control change. Keep clock actuation disabled initially.

Status: PLANNED ONLY. No firmware changes, pin assignments, wiring or measured
latency results yet. This experiment does not require changing the public ISO API.


2026-10-30 update: timestamped stereo startup is hardware tested; automatic
bounded task-side I2S feedback is implemented and enabled in the experimental
stereo image. Source/Mac presentation setting30ms installed. Fresh-anchor
feedback passed a55s hardware capture and mocked drift/failure tests. Long-term
rate correction and calibrated DAC/acoustic phase remain open; see
[i2s_presentation_start.md](i2s_presentation_start.md) for evidence and limits.


2026-10-30 renewed upstream clock comparison: same reviewed upstream commit,
now compared with our active public-API actuator. Next practical clock milestone
is a read-only C3 divider/ownership audit followed by a default-OFF bounded
fractional-only update experiment, then the existing rational dither planner
and fixed-point15s drift centering. Public-driver real changes still execute
the temporary-divider2 workaround; no-op suppression does not bypass that.
See [rechecked source and C3 validation order](airplay_i2s_sync_review.md).
No hardware/firmware change made by this source review.


2026-10-30 implementation: guarded C3 fractional-only writer, independent
rational planner/dithering, fixed-point15s drift learner, physical DMA cadence
measurement, IRAM placement and adversarial PCM lookahead/refill tests now
implemented. See [actuator evidence and runtime qualification](i2s_fractional_actuator.md).
The20ms profile and one subsequent16ms startup trial invalidated their output
epoch through silence insertion; guards correctly froze timing. These failures
motivated the bounded refill/lookahead correction, not relaxed clock admission.
Acoustic calibration, genuine-fault reanchor and source-underflow work remain.

## Native USB-audio transmitter alternative — 2026-10-31

PLANNED, requested by user: expose nRF52840 as a standard stereo USB Audio
sink and encode LC3 on the dongle, replacing the Mac HAL LC3/CDC transport.
Keep the working sender available as a reversible comparison.

1. Benchmark two48kHz/10ms/100byte LC3 encodes on nRF52840 with the active
   SoftDevice Controller and BASS workload. Measure worst-case execution and
   deadline misses; require useful headroom below10ms, not just average speed.
2. Integrate the existing partial USB-audio/LC3 sample paths. Check actual USB
   stack/API compatibility rather than assuming CONFIG_USE_USB_AUDIO_INPUT is
   sufficient. Use fixed PCM/encoded pools and task-side encoding.
3. Preserve stereo pairing, independent BIS sequence numbers, three-copy
   transmission, BASE/profile, Sony assistance and volume behavior.
4. Map controller TX Sync to the producer timeline; collect PCM in10ms frames
   and meet future event deadlines with a measured USB jitter margin.
5. Implement USB audio feedback/rate matching between host USB cadence and
   radio cadence. Initial phase alignment alone cannot prevent clock drift.
6. Compare measured total latency, jitter, queue residence, losses and CPU load
   against the current Mac-encoder sender. Do not promise removal of the10ms
   frame-collection delay or assume USB buffer capacities equal actual latency.

The current source contains partial USB input and encoder branches; production
stereo48kHz performance and integration are UNKNOWN until measured.

Separate immediate listening trial: user requested subtract15ms from BASE:
40ms ->25ms. Preserve estimated Mac total latency40ms by separating BASE25ms
and provisional sender allowance15ms in the shared sender header. The measured
host+nRF queue means total~13.2ms but omit USB delivery and controller scheduling;
15ms is a requested experiment, not calibrated compensation. This advances all
sinks using BASE; it cannot alone correct a C3-vs-Sony relative offset. Retain
C3 rate correctionOFF and trim0. No additional receiver startup change in this
trial; full pre-sync startup rollback remains separate/pending.
