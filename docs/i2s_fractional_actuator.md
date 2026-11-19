# Guarded C3 fractional clock actuator

2026-10-30. Experimental, opt-in. Reconstructed independently from the pinned
C3 SDK definitions and the architecture reviewed in airplay_i2s_sync_review.md.
No upstream source transplanted. Bluetooth scheduling/PHY/controller are unchanged.

## Evidence and scope

Pinned IDFfff9895c82d744c7237be8847347bdd1b07c6643, C3rev0.4.
C3 i2s_struct.h/LL defines source2=PLL160M; integerN in tx_clkm_conf;
fractional Z/Y/X are9bit fields at0/9/18, YN1 isbit27, high4bits reserved.
The stock setter temporarily switches integer divider to2 before writing
several fields; the experimental writer never touches that integer/source word.
Source comparison is not proof of glitch-free hardware updates.

Read-only hardware audit CONFIRMED source2, N13, control3400000d,
format6f3de38f, fraction00bc0001, RX stopped and TX MCLK selected.
This audit preceded enabling any direct fractional write.

`C3_CIS_RE_I2S_FRACTIONAL` defaultsOFF and requires AUTO_RATE. Fixed static
policy state captures source, integer, format and exact last fractional word.
Before each step the output task verifies exclusive expected state, TX clock
active/running, RX stopped and no RX MCLK ownership. Unexpected state latches
a fault and suppresses further writes; it never forces restoration over another
owner. Each accepted hardware change is exactly one32bit fractional-word store,
with reserved bits retained. Readback checks configuration again. The small
write/observation/policy path is inIRAM with a bounded critical section.
No I2S stop/start, DMA reset, callback allocation or ISR logging is introduced.

The public driver creates/configures I2S inREADY. While fractional mode owns
active tuning, no public rate-tune calls are made. Driver nominal-frequency
bookkeeping is therefore not an instantaneous hardware-frequency measurement.
NormalREADY reconfiguration at the next session restores nominal configuration.
On fault, last clock word is held; normal confirmed owner retirement remains
required. Defaults and the public-driver path remain available.

## Arithmetic and CPU budget

The existing plain-C rational planner brackets the requested rate with
representable fractional levels and sigma-delta selects levels after each
complete10ms PCM submission. It runs in the output task, not the DMA ISR.
IntegerN must remain constant across the whole +/-100ppm admitted range.
At steady cadence equal sample blocks approximate the requested mean rate;
instantaneous divider quantization and electrical transition behavior remain
distinct from that arithmetic model.

The initial live version used exhaustive denominator search in the high-priority
writer and showed increased late packet admissions. That CPU-load attribution
is LIKELY, not established by a controlled old/new timing benchmark. Replacing
the511-denominator search with continued-fraction convergents and a bounded
semiconvergent preserves the same rational brackets (tested against an exhaustive
oracle). Follow-up55s returned to valid4796/4797, lost6/5 including startup,
late1/0, I2S underruns/errors0, tuning faults0. Planner maximum171us was observed.
Critical maximum56us in that version motivated moving the guarded path toIRAM.
No radio reservation or SDU deadline was widened to mask that regression.

## Slow drift learning

`C3_CIS_RE_I2S_RATE_CENTER` defaultsOFF and requires fractional mode. Plain-C
fixed-point regression learns the slope of one-second phase means over>=15s.
It combines that slope with a gentle~60s phase-centering term, bounded to
+/-15ppm per completed window and +/-100ppm total. >250us reference jumps,
nonmonotonic time and gaps restart the slope window instead of teaching a
false drift. Existing physical-count/source-generation/uncertainty/PLC/output
fault admission remains in force. First-window offset removal is retained;
this is not an absolute FIFO/DAC/acoustic calibration.

Mean target, selected divider levels, source phase slope and physical DMA rate
are different quantities. The new15s DMA-rate check uses paired ordinal/EOF
timestamps, independent of public driver frequency bookkeeping. It measures
physical completion cadence against ESP timer time, not DAC acoustics.

## Validation and limits

Pure policy:201correction targets, reserved-bit retention, foreign writes,
source/integer/format changes, RX ownership and stopped TX rejection.
Planner: exhaustive rational-bracket oracle, arithmetic rate oracle, drift
simulations and sanitizer coverage. Center:30min synthetic0/+29/+50/-50ppm,
jitter, bounded updates and reference discontinuities. Task-side mock runs both
old and slow feedback, real control policy/public API failure and EOF faults.
These do not prove physical BCLK edge integrity or Sony acoustic alignment.
Hardware results for the final combined mode are appended after testing.

Keep recovery16000us, BASE/Mac presentation30000us, stereo DAC, +12dB gain and
unity PCM unchanged during comparison. Source USB underflow inserts encoded
silence independently of receiver clock behavior and must be tracked separately.


## Combined mode, first150s hardware run (16ms recovery)

CONFIRMED: control register/source/N/format ownership remained stable;
critical-section maximum4us afterIRAM placement.15s learning updated8times;
requested mean settled near+30ppm, independently counted DMA cadence measured
+29ppm in the final15s window. Last physical timing residual113us vs the
initial epoch; the error peaked during acquisition then decreased. No tuning
faults/driver errors, no I2S drops/underruns/writeerrors, no decoder errors.
Normal feature-OFF build and full receiver host gate PASS.

This is not an acoustic synchronization pass. User first reported both drift
and choppiness improved, then residual intermittent drift. Stereo final counts
valid14346/14289, lost80/137, late197/270, stale8/32; missing data/PLC still
occurs. Last capture phase candidates span23..749us, not calibrated physical
DAC phase. Source silence substitution on USB underflow remains independent.
Next comparison keeps the clock mode but tests20ms recovery within the same
30ms presentation budget; no radio scheduling/reservation change.
Image SHA25656c778931fc3930abe598fbbb42aead4ad8209600febb147bdaa94797aa2b80d.


## Rejected recovery20ms experiment

DISPROVEN as a qualified listening profile in this trial:20ms recovery hit one
startup empty-PCM write, and the strengthened output-fault guard froze tuning
(reason7) before any feedback window. Register invariants did not fail. Audio
continued but its sample chronology was no longer qualified; the test is NOT
an active-clock success. No guard was loosened to continue retuning. Reverted
to16ms. Capture/image983c96c9 belongs to this failed20ms experiment only.

Next16ms image limits legacy player's rx_dual_consume to one stereo decode per
packet-drain cycle, instead of up to four catch-up decodes. This bounds how long
normal-task decode can monopolize the radio owner before pending packet offers
are drained. It does not change the radio scheduler/reservation or clock servo.
Multi-decode catch-up is a LIKELY contributor to late admission, not a proven
sole cause. Proper recovery/reanchor after an output chronology fault remains
required before any such fault can be treated as automatically recoverable.


## PCM refill/epoch correction

A second16ms trial also hit startup silence insertion before feedback began.
Thus attributing that failure solely to20ms recovery was too strong. The output
writer treated an empty software ring as needing immediate silence even when a
complete frame had just been copied into DMA. The old refill grace applied only
at initial enable, so the same error could occur later. An inserted10ms silence
frame invalidates sample chronology; the clock guard correctly freezes and
must not be bypassed to keep retuning that epoch.

Correction: before preloading/enabling, retain the following complete,
consecutive PCM frame as lookahead. Waiting yields to the producer and never
partially commits a preload. With that proof, a separate buffered-start helper
admits>=2ms lead (old unbuffered helper retains7.5ms). No target is shifted;
stale starts are skipped to a fresh epoch. Existing twoDMA descriptors remain
unchanged. This is startup readiness within the presentation budget, not a
permanent extra10ms presentation delay.

After every successful complete PCM write, the writer yields for at most4ms if
the software queue is empty while queued DMA audio still provides refill room.
A new frame arriving during that interval is submitted normally. Longer absence
still records silence insertion and freezes timing; no endless wait or guard
relaxation. Host tests execute the actual writer with a2ms-late producer (no
silence/underrun) and a6ms-late producer (bounded timeout/underrun), plus startup
lookahead, partial preload, cancel, mono/stereo and right-only preservation.
Full receiver host gate PASS. Normal16ms recovery is retained.
Automatic recovery/reanchor after a genuine output chronology fault remains
separate work; such faults cannot be called a synchronized playback pass.


2026-10-30 final fractional-clock/refill image implemented and flashed onC3v0.4.
CONFIRMED: guarded fractional-only one-word writes, existing independent rational
planner/dithering, fast continued-fraction brackets, fixed-point15s drift
centering, read-only source/ownership audit and independent DMA cadence check.
Short critical path verified inIRAM; maximum observed4us. Radio scheduler,
PHY, ISO public API, stereo DAC mapping, +12dB/unity and30ms BASE/Mac delay
unchanged. Recovery16ms retained. Legacy player decodes at most one stereo pair
per radio-drain cycle. Startup requires a consecutive lookahead frame; bounded
4ms refill wait after each complete write prevents eager10ms silence insertion.
Original unbuffered start helper remains7.5ms minimum; buffered helper admits2ms
only after lookahead validation. No per-frame allocation, no new task/ISR work.

Full host gate PASS (includes actual writer late-producer/timeout tests, mono/
right-only stereo, failed/cancelled preload, fixed-point learner and fractional
ownership tests). Normal option-OFF and combined C3 target builds PASS.
Final180s capture: stereo valid17220/17219, lost13/14 including startup,
late3/3, stale0/0, rejected0/0, decoder errors0. I2S17245pushed/17228consumed,
drops/underruns/writeerrors0; clock faults/errors0, center windows10, mean
request+30ppm. Independent15s DMA cadence measurements follow actual correction
changes; reported mean target is NOT driver-reported instantaneous frequency.
Last-minute logged physical residual66..213us (30progress samples), not a
calibrated DAC/acoustic phase. Writer minimum free stack1272B, clock critical
maximum4us, planner wall maximum320us including possible preemption. No asserts,
watchdogs or unexpected resets observed. Speaker left playing, serial closed.
Image SHA25603758c6442540a890e246107c19a3ce78c7fe55e65bcc0d539c994a80bf6f072.

Earlier20ms and one16ms fairness-only startup trials inserted silence and froze
timing; those are FAILs, not clock successes. Root queue/refill handling was
then corrected and tested without relaxing fault guards. User heard both drift
and glitches improve with fractional actuation but subsequently reported
residual drift; final refill-image listening feedback is pending. Remaining:
measured acoustic alignment with Sony, longer stability, sparse packet loss,
source USB underflows and explicit recovery after genuine output chronology
faults. See i2s_fractional_actuator.md for implementation/evidence and limits.


2026-10-30 fixed-offset investigation: user reports no choppiness, but a fixed
Sony/C3 gap absent in an earlier non-synchronized version. Controlled comparison
retained timestamped startup/refill, stereo and30ms BASE while disabling only
AUTO_RATE/FRACTIONAL/RATE_CENTER; user reports "Gap remains". This does not
establish the actuator as the cause. The unframed BN1 synchronization reference
was crosschecked against Bluetooth Core6.3 PartG3.2.2 and local Zephyr ISOAL:
BIG anchor + BIG_Sync_Delay; BAP presentation adds BASE delay. No ISO interval
or BIG synchronization term was removed speculatively.

User requested changing the advertised broadcast delay to40ms to test Sony
compatibility. The abandoned C3-only extra-delay patch was removed and was
never flashed. Shared sender/Mac header changed30000->40000; codec, PHY, USB
queue and other QoS unchanged. C3 continues to follow received BASE with no local
override. Correction remainsOFF for this controlled comparison; restore the
qualified fractional-clock profile after phase comparison. Installation/runtime
confirmation and listening outcome follow. Sony's actual minimum delay remains
UNKNOWN; improved listening at40ms alone is not a measurement of that limit.


2026-10-30 advertised40ms test installed: nRF application-only DFU reports
Device programmed; C3 BASE reports presentation_delay_us=40000 and estimated
BIG_sync_us=7038. Installed Mac HAL reports1920frames/40ms at48kHz, output
buffer36frames/0.75ms unchanged. C3-local delay proposal fully removed and never
flashed. No C3 flash was needed to follow the new BASE; no packet format/codec/
BIS geometry, radio or receiver buffering change in this step. C3 correction
remainsOFF for the30->40ms controlled comparison; timed startup/refill remainON.
The short C3 capture has2799/2799valid,2/2lost including startup, and no I2S
underruns/errors, but sender USB_valid=0 then: silence packets, NOT an audio
quality result. User asked to resume Mac BIS playback and SW1 Sony reassistance
after nRF reset. Relative phase/listening result pending. Sony minimum supported
presentation delay remainsUNKNOWN.


2026-10-30: user reports smaller Sony/C3 gap with advertised40ms; this does not
prove a Sony minimum-delay limit. At user's request re-enabled AUTO_RATE,
I2S_FRACTIONAL and I2S_RATE_CENTER, leaving BASE/Mac delay40000us and recovery
16000us unchanged. No C3-only delay override, no source/codec/buffer or gain
change. Configuration-only rebuild; C3 image again matches qualified refill
image SHA25603758c6442540a890e246107c19a3ce78c7fe55e65bcc0d539c994a80bf6f072.
Build/flash hash verification PASS.90s hardware check: BASE40000, stereo
valid8409/8409, lost7/7 including startup, decoder errors0; I2S drops/underruns/
writeerrors0. Five slow-learning windows, real DMA cadence measurements follow
fractional adjustments, clock errors/fault0; critical maximum4us, writer minimum
free stack1272B. Last correction+36ppm, last physical residual402us during
acquisition (not acoustic phase). Music PCM nonzero on both channels. No asserts,
watchdogs or unexpected resets observed. Playback left running; capture closed.
The learner continues settling after this bounded check. Exact Sony/C3 acoustic
alignment, remaining fixed offset and extended stability remain unqualified.


2026-10-30 speaker-only phase calibration trial: user now identifies C3 as early.
Added example-only C3_SAMPLE_I2S_EXTRA_DELAY_US (default0;0..10000us admission,
requires timestamped I2S startup). Trial value5000 shifts both mono/stereo PCM
presentation tags +10000HUS with controller-wrap handling before submission to
the output component. ISO callbacks/timestamps and BASE remain unchanged. The
clock learner sees the same shifted playback timeline, so it does not undo the
trim. Broadcast/Mac stay40000us, local player target45000us. No sample insertion
or extra allocation; existing480sample frames and fixed rings retained.

CONFIRMED build and flash hash verification PASS;90s live check BASE40000,
player trim5000/local45000, correctionON. Stereo valid8402/8403, lost8/7
including startup, decoder errors0. PCM drops/underruns/writeerrors0, tuning
faults/errors0. Clock center windows5, critical path4us maximum, writer free
stack1272B. PCM depth maximum4 (existing capacity4); larger trims are NOT
qualified by this result. This is an unmeasured listening calibration trial,
not proof of Sony latency or synchronized-rendering compliance. User comparison
pending; leave image playing and serial closed.
Image SHA2567a3f812c189f2aaf6e30c5a8ffe99b44cebe166582e585cafd92155594813031.
