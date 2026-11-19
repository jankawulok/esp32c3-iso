# I2S synchronization recheck — 2026-10-31

## Separate reference, phase and rate

BASE presentation delay is applied after the common SDU synchronization
reference. Mac encoding/USB delay occurs before reception and is common to all
sinks; subtracting a provisional sender allowance from BASE is a total-latency
experiment, not a correction for a C3-versus-Sony offset.

The BAP1.0.3 broadcast configuration table6.4 note4 specifies rendering within
40ms for supported configurations. It does not establish Sony support for25ms.
A Sony minimum or behavior below it is UNKNOWN. Do not label a suspected Sony
clamp as confirmed or compensate C3 to an unknown value.
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/bap_v1-0-3_1782503972/BAP_v1.0.3/out/en/index-en.html

Source audit retains common reference BIG_anchor+BIG_sync_delay and adds BASE.
Do not remove the BIG sync term or shift an ISO interval to fit listening.

## Reproduced startup defect

At BASE25ms,16ms SDU delivery and two-frame startup lookahead, the second
frame can arrive with less than the2ms remaining preparation margin. The guard
then drops the first frame and repeats the same condition for the next pair.
A65s hardware capture reproduced~52s of decoded nonzero PCM with DMA stopped,
then a chance admission:5209initial frames skipped. This is a deterministic
admission policy vulnerable to producer scheduling, not a silicon restriction.

Fix: a single full preloaded10ms DMA ring can start using the existing stricter
7.5ms lead helper. Consecutive lookahead retains the existing2ms helper. If one
frame has2..7.5ms lead, yield for lookahead while it can still help; expired,
PLC or discontinuous frames remain rejected. Full preload/enable/retirement
failure guards remain. Existing bounded refill wait remains. No timing trim or
clock actuation is added. Tests cover single-frame admission, short-lead wait,
buffered admission and failure paths.

## Passive phase observations

Published startup target/counter and first DMA EOF use modulo32 local
microseconds; first5ms descriptor completion should occur about5ms after the
preloaded frame's target. This is a digital timing check, not DAC/acoustic
measurement. The pre-fix successful start showed first EOF4977us after target
(expected5000us). It does not support a multi-millisecond early DMA start.

However the copy/descriptor observer subsequently reported~+5ms candidate
phase, while first-EOF chronology was near expected. The observer explicitly
has an unqualified DMA read-start/prefetch assumption. Therefore it must not
be used to calibrate absolute acoustic phase. Investigate block identity,
prefetch and FIFO independently; do not add/subtract5ms based on this alone.

## Revised discipline order

1. Validate startup first-frame/SDU identity and first-EOF chronology. Report
   actual output progress, not decoded-frame or zero-underrun counters alone.
2. Compare both sinks at a presentation delay each supports, initially40ms.
   Hold bitrate and Mac routing constant for that comparison. Confirm relative
   acoustic/electrical gap; a Mac microphone recording requires an explicit
   capture setup and known transducer placement.
3. Establish a sample-ordinal-to-controller-clock rate measurement over long
   windows. Use slope to correct rate, independent of packet queue residence
   and fixed latency. Preserve the initial target; do not chase a guessed
   headphone phase or queue depth.
4. Only after phase chronology is validated, enable bounded fractional rate
   actuation and compare drift with it OFF/ON. No sample insert/delete for
   normal drift; genuine underruns require a controlled fresh epoch.
5. Calibrate fixed electrical/acoustic delay separately with a marker/capture.
   Optional user trim is a calibration setting, not part of ISO timestamps.

Clock correction remainsOFF; BASE25ms and live80kbps/channel remain unchanged
for the immediate startup-fix test. C3 admission now also accepts matched
48kHz/10ms/120byte stereo BIS pairs (96kbps/channel) with transport bounds and
mismatch rejection.120byte codec boot test added; live sender still100byte.

## Follow-up: first silence precisely located

Single-frame admission restored startup but both4ms and8ms *initial* grace
trials still recorded one silence frame and~+10ms copy-observer phase. The
new first-silence record locates it at startup target+14194us, DMA_blocks2,
consumed2: it follows the first regular full-frame write, whose4ms steady
refill timeout expires before the producer returns. Therefore initial grace
alone is DISPROVEN as the complete repair.

The revised timeout is8ms after each successful full10ms write as well as
preload/enable. The ring still contains10ms of audio at write completion;
waiting8ms leaves2ms before reuse rather than inserting silence while6ms of
real audio remains. This bound is specific to the existing two5ms-buffer,
48kHz stereo profile. Real writer mock tests now admit a6ms producer gap and
still time out a10ms gap. No ISR wait/logging or clock write added. A real
silence insertion still invalidates a timing epoch; do not hide it by servo.

Pre-fix first DMA EOF was~4977..4979us after target, supporting correct digital
startup within~23us while not measuring DAC phase. Before interpreting the
copy-observer~5ms discrepancy, distinguish it from the explicitly observed
whole10ms silence insertion. Source40ms comparison package built with
`-DMAC_BIS_PRESENTATION_DELAY_US=40000U`; Mac installed driver/routing held
constant for a receiver-relative comparison. Native USB/LC3 code not enabled.

## 40ms comparison and microphone reference trials

The nRF40ms comparison package was flashed successfully. C3 BASE/local target
40000us, trim0, all automatic/fractional/rate-center correctionOFF. Combined
40ms+8ms-refill profile ran with zero PCM drops, silence insertions, partial
writes and decoder errors in bounded captures. First DMA EOF4981us after the
requested target (expected5000us); copy/EOF candidates started28..59us and
increased about30us/s while free-running. An additional~40s capture carried
nonzero stereo PCM, ending3799/3800valid and4/3lost, no output underruns. The
isolated25ms+8ms-refill configuration was not live-qualified before source DFU;
do not attribute every improvement solely to the timeout change.

User still reports C3 earlier than Sony at40ms. Therefore unsupported25ms Sony
rendering is DISPROVEN as a complete explanation, while Sony's supported range
remainsUNKNOWN. Do not add a guessed trim or claim the relative offset fixed.

Authorized acoustic tests used a bounded CoreAudio input recorder: fixed RAM
buffer, no callback allocation/disk I/O;10s of low-level chirp pulses inside a
13s capture, files written after stopping. Built-in microphone44100Hz,float;
output48000Hz. Recordings had zero sample-timestamp gaps and zero clipping.
An initial AVFoundation recording had clipping/timing discontinuity and was
rejected. Preserve source/microphone clock domains; separate capture start times
cannot be subtracted to measure the speaker gap.

C3-only, Sony-only and simultaneous references were captured. Sony waveform
RMS~0.000536 vs C3~0.01322 (~28dB lower). Two-template fits to simultaneous
recordings were insufficiently stable, and C3-only controls produced false
secondary fits. Accordingly NO calibrated gap/trim is derived from them.
Requested orienting the Sony earcup opening toward/closer to the microphone for
better SNR before another bounded recording. Raw recordings and temporary
analysis tools are outside Git. No permanent microphone capture/service added.

User requested stopping acoustic tests after these inconclusive references.
No further microphone recording or test-tone playback is authorized by that
setup request; do not resume without a new request. Playback configuration is
left40ms/80kbps-per-channel, clock correctionOFF, trim0. Continue future
software-only timing/identity analysis separately from acoustic calibration.
