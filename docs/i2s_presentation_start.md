# Timestamped stereo startup and rate feedback —2026-10-30

User priority: stereo BIS reception and stereo I2S; DAC handles mono conversion.
No software downmix, unity PCM scaling, amplifier +12dB retained. Two BISes,
48kHz/100bytes/channel/10ms,2M, three copies each, native ISO API backend;
ACL-idle mode. Scheduler takeover is not part of this work.

## Confirmed live observations

Old playback started as soon as PCM was available. It read BASE presentation
delay40000us but did not enforce that target at I2S startup. User reported C3
earlier than Sony by a mostly fixed gap. Opt-in pinned write/EOF observer on C3
produced valid candidates (no observer fault), initially~4.3..4.8ms early, with
source clock relative to DMA drifting about25..30us/second. Candidates are not
calibrated DAC/acoustic phase.

`C3_CIS_RE_I2S_PRESENTATION_START` is defaultOFF. When ON it requires48k runtime,
two240sample DMA buffers and one-frame prebuffer. The output remains READY until
a valid timed first frame can be fully preloaded through public
`i2s_channel_preload_data`. A bracketed recovered controller time read maps its
presentation target into ESP time. Stale/PLC frames and targets outside7.5..35ms
lead are skipped at startup. The output task waits with RTOS delays and a bounded
short final delay, then calls public `i2s_channel_enable`; interrupts remain on.
Preload/enable failure latches refusal rather than reusing uncertain contents.
A stop after preload but before enable also refuses reuse until reset. No active
clock writes are made by timestamped startup alone.

The first trial started on concealment/short-lead data, inserted one initial
silence frame and showed~10ms candidate error. Fixed by requiring valid source
frames and refill lead, plus bounded initial producer grace. Revised40ms run:
start call within5us of target; API returned39us after target. Candidate error
began31..63us, rose to992us over~34s. Zero I2S drops/underruns/write errors;
observer_fault0; two independent BIS decode paths active. User confirms timing
much closer to Sony. Some radio losses/PLC remain; crackling is not declared fixed.

Live boot-task codec checks now cover100 and155bytes/channel, right-only portions,
left PLC and right reference bit-exact comparison; both PASS. Host tests exercise
actual output code for right-only stereo preservation, startup wrap/bracket/lead
limits, partial preload, enable failure, cancellation and READY-never-started end.
Per-channel peak/rail/nonzero counts are observational; gain and samples unchanged.

## Advertised delay changes

User requested25ms, then30ms. Sender/mac driver shared setting is now
`/Volumes/Projects/mac-bis-output/include/bis_presentation.h`,30000us. nRF sets
public QoS pd before BASE creation; CoreAudio stream latency derives at48kHz.
25ms firmware/driver were installed and verified: C3 BASE25000, CoreAudio1200
frames. C3 stereo startup at25ms again produced~31..63us initial candidates and
no I2S underruns in the short capture. Source/USB loss and later PLC bursts mean
that capture is not a clean long-run quality qualification.

30ms nRF package and driver installed on2026-10-30. C3 BASE reports30000us;
CoreAudio query reports1440frames at48kHz (output buffer36frames/0.75ms).
C3 reads delay from BASE, not a Sony-specific or hardcoded40ms offset. For30ms,
C3 initially used a12ms recovery deadline, later found too short for stereo
task draining; the corrected listening profile uses16ms. The25ms experiment
used an even more aggressive8ms deadline. Receiver playback delay
and advertised CoreAudio property are not total host-to-acoustic latency.

## Automatic correction design and evidence

Default-OFF `C3_CIS_RE_I2S_AUTO_RATE` uses physical DMA sample count from the
known preloaded origin versus nearby source presentation references. It does not
claim that a write completion proves which PCM DMA read. Lost EOF chronology,
PCM drops/underruns/partial writes, invalid source generation or clock-map
uncertainty freeze feedback. PLC references are excluded. One-second mean
phase differences remove a constant DMA/IRQ offset; bounded PI requests<=1ppm
per window, +/-100ppm. Public `i2s_channel_tune_rate` executes only in the output
task. Driver failure latches feedback fault and retains last successful request.
No per-packet allocation or ISR logging/control work.

Static SDK evidence is mixed: public header says READY-only; test_i2s.c
rate tests call the API after channel_enable, and the I2S USB example also makes
an initial live adjustment. Its ongoing loop recommends disable/tune/enable to
avoid plosive sounds. C3 LL has a temporary-divider2 workaround. Thus live
bounded tuning is experimental; public tests establish an intended runtime path,
not glitch-free C3/DAC operation. Physical/acoustic phase remains unqualified.

Host simulations cover30min at0,+29,+50,-50ppm; actual task-side feedback/API code
runs against mock SDK, including tune failure and missed EOF freeze. Hardware
servo qualification is pending. `C3_CIS_RE_I2S_START_RATE_PPM` is an independent
fixed READY-state calibration option, default0; auto mode requires it zero.


## 2026-10-30 automatic-mode bring-up

CONFIRMED: both receiver builds and full host gate pass. The automatic-mode
stereo image fits its 1MiB app partition. nRF application-only DFU completed;
C3 parses BASE presentation_delay_us=30000. Installed CoreAudio HAL query is
1440frames/30ms at48kHz, buffer36frames/0.75ms. This property describes the
presentation-delay component, not total source/USB/codec/acoustic latency.

The first55s capture had zero I2S drops, underruns or errors, no decoder errors,
and writer minimum free stack1272bytes. It exposed a feedback freeze: the
one-second controller/local clock fit was also used as a stale anchor; its
conservative projection uncertainty left fewer than20 usable samples in a
window. The last valid phase was74us, with no driver errors or lost EOFs.
This is a software observation-path defect, not a baseband failure.

Fix: task-side draining takes a fresh bracketed controller timestamp, retains
the independently fitted one-second slope, and reanchors a feedback-only map.
It admits the fresh anchor only with <=50us bracket and <=100us residual
against the existing fit. The 100us feedback uncertainty limit, minimum20
samples, continuous EOF ordinal, source-generation, PLC and output-fault guards
remain unchanged. ISR work is unchanged. Added fault-reason/last-phase logs;
a mocked runtime test now exercises the actual fresh-anchor path with25us
clock uncertainty. No direct clock-register access is introduced.

Reproduce the stereo profile with default player options plus:
I2S_WRITE_TRACE=ON, I2S_PRESENTATION_START=ON, I2S_AUTO_RATE=ON,
I2S_START_RATE_PPM=0, DUAL_BIS_BACKEND=ON, DUAL_BIS_RECOVERY=ON,
RX_DUAL_BIS_FIRST_COPY=ON, RX_PAIR_WINDOW_US=780, RX_DEADLINE_US=750,
SDU_DELAY_US=12000 (all options prefixed C3_CIS_RE_).
This hardware test uses the existing ACL-idle backend; it is not a test of the
custom global scheduler or continuous ACL coexistence.

Final fresh-anchor55s capture CONFIRMED:46windows,7424accepted samples,
28successful driver calls, errors/fault0, writer free stack1272B. I2S
4821pushed/4810consumed, no drops/underruns/writeerrors, PCM rails0/0.
RX4801decoded/7missing/0decodererrors. Candidate DMA error11..133us; physical
DAC/acoustic timing is not calibrated. Requests near0ppm quantized to nominal
12,288,000Hz; do not interpret API-call counts as a measured nonzero rate change.
Longer drift/quantization and listening tests remain required, especially because
the SDK warns of plosive sounds from live tuning. Automatic mode stays opt-in;
the installed stereo test enables it. Playback left running and serial closed.

C3 application SHA256:
41e4b021d7960a2fe5fb60ff1467b8bbc85bf25c3c0f91137e3f30a40f40e86c
nRF30ms DFU package SHA256:
063dcc02aac13de75b4c54e81a3dd630ec9994eeba0bdc44588cd20741594bfc
Builds/images/captures remain outside the repository.


2026-10-30 listening regression investigation: the preceding summary's
4801decoded/7missing describes BIS1 ONLY. Full stereo counters in that same
capture are valid4801/3748, lost7/1060. It is NOT a stereo quality pass.
User reports intermittent choppiness. Follow-up capture reproduces predominant
BIS2 loss while I2S has no underruns/errors. nRF consecutive console summaries
advance BIS1/BIS2 equally by500 with no change in USB underflow/gap/CRC counters.
This does not rule out over-air or receiver-side loss. Per-channel admission
late/stale/rejected counters added to task-side progress snapshots. Automatic
live tuning disabled temporarily for an otherwise unchanged stereo comparison;
30ms presentation and timestamped startup retained. Cause/fix pending.


## Stereo late-arrival regression (2026-10-30)

CONFIRMED by admission counters: with automatic tuning OFF and12ms recovery,
2397/1948valid and6/455lost frames were reported at29s. BIS1/BIS2 late first
arrivals were0/1343, rejected0/0, with no I2S drops/underruns/write errors.
Right-channel copies reached the task but missed the shortened SDU cutoff;
this is not evidence of RF loss. Sender consecutive500-frame summaries advanced
both BIS send counters equally, with USB underflow/gaps unchanged.

The corrected listening profile restores SDU_DELAY_US=16000. Presentation
remains30000us from BASE, stereo DAC output remains independentL/R, hardware
gain+12dB/unity PCM. I2S_AUTO_RATE stays OFF for the controlled comparison and
until live-tune artifacts/quantized no-op requests are addressed. Timestamped
startup remains ON. This supersedes the earlier12ms/automatic-ON listening
profile above. Per-channel late/stale/rejected counts now appear in progress
logs to avoid hiding BIS2 losses behind the legacy BIS1-only missing count.


2026-10-30 stereo choppiness correction: CONFIRMED receiver task-side late
admission, not merely presumed radio loss. With auto tuning OFF and12ms SDU
cutoff,29s capture reached valid2397/1948, lost6/455, late0/1343. At16ms,
55s capture reached valid4794/4791, lost13/16, late15/18, rejected0/0;
I2S drops/underruns/writeerrors0, decoder errors0. Some initial losses and sparse
later losses remain, so this is a large regression reduction, not lossless
qualification. No crashes/asserts observed. Per-channel admission telemetry added
to preallocated task progress records; no ISR logging/allocations added.
30ms BASE/Mac delay, stereo DAC, +12dB/unity unchanged. Installed listening
profile: I2S_AUTO_RATE=OFF, PRESENTATION_START=ON, SDU_DELAY_US=16000.
Clock servo implementation retained but active tuning deferred for controlled
listening and elimination of needless quantized no-op divider rewrites.
Playback left running, capture closed. C3 application SHA256:
36cea3aa448d25f8f728183d695be5c573e495ff6829103954b2a24c560607ed
Next: user listening comparison; separate decode/drain scheduling if sparse late
arrivals remain; requalify automatic actuation independently of stereo recovery.


2026-10-30 user requested automatic clock tuning re-enabled after recovery fix.
Rebuilt/flashed I2S_AUTO_RATE=ON with SDU_DELAY_US=16000 retained. No controller,
radio-window, codec, stereo mapping, presentation-delay or gain changes in this
step. The source/Mac advertised delay remains30ms. Task-side bounded feedback,
fresh clock anchors, continuity guards and public tuning API are unchanged.
Image SHA256:420a23570b441f10926427972dd27354d98d2c3edc2567f70b7d93e73cf82220.


2026-10-30 automatic tuning re-enabled at user's request, recovery deadline16ms
retained, presentation30ms/stereo/+12dB/unity unchanged. Build and flash hash
verification PASS.55s hardware capture:46feedback windows/9408samples,
28successful tuning calls, no feedback faults/driver errors; I2S
4810pushed/4801consumed, drops/underruns/writeerrors0. Stereo valid4794/4795,
lost8/7 (includes startup), admission late0/0, rejected0/0, decoder errors0.
Commands near0ppm quantized to nominal12,288,000Hz; this is not proof of nonzero
physical correction or long-term/acoustic synchronization. Playback left
running, serial closed. Image SHA256:
420a23570b441f10926427972dd27354d98d2c3edc2567f70b7d93e73cf82220.


## Redundant live-divider writes (2026-10-30)

User reports close but audible Sony/C3 offset and glitches after automatic mode.
Do not infer inter-device acoustic phase from the C3 DMA candidate range.
Before the fix, feedback made13successful driver calls in22windows while the
reported actual MCLK remained12,288,000Hz. A separate nRF7s console capture
showed USB underflow79->80; source load_stereo_pair substitutes LC3 silence for
both BISes on that condition. Neither observation alone proves which audible
glitch the user heard. PCM full-scale rail samples were also present in the
pre-fix capture; no attenuation/gain change was made.

Fix: use the pinned SDK's arithmetic-only i2s_hal_calc_mclk_precise_division
(same calculator as i2s_channel_tune_rate) and the driver's exact integer actual
MCLK calculation before any live API request. If the rounded result equals the
last actual MCLK, record the requested command and skip the write. This avoids
needless divider disturbances while leaving feedback and real corrections on.
The internal HAL dependency is explicit/private; no direct MMIO writes or driver
structure access added. SDK source evidence: esp_driver_i2s/i2s_common.c tuning
path and esp_hal_i2s/esp32c3/include/hal/i2s_ll.h temporary-divider2 sequence.
Hardware-affecting calls still use the public tuning API from the output task.

Tests: host drift simulation and actual task/API failure injection PASS; added
coarse-quantization fixture verifies1/2/0ppm requests make no driver calls when
rounding returns nominal, and a distinct10ppm request still reaches the driver.
Full receiver host gate PASS. Same16ms recovery,30ms presentation, stereo and
+12dB/unity profile built/flashed. Acoustic alignment and source-underflow fixes
remain separate work; no blind presentation-delay adjustment made.


2026-10-30 redundant I2S divider writes suppressed; user listening result:
"Glitches reduced". Automatic tuning remains ON, recovery16ms/presentation30ms,
stereo/+12dB/unity unchanged. Full receiver host gate and focused mocked policy
regressions PASS; build/flash hash verification PASS.55s live capture:
46feedback windows,9416accepted samples,24real tuning API calls,15rounded-away
requests skipped; command5ppm, actualMCLK12,288,058Hz (about+4.72ppm vs nominal),
errors/fault0. Stereo valid4797/4797, lost5/5 including startup, late0/0,
rejected0/0, decoder errors0. I2S drops/underruns/writeerrors0, writer stack
1272B minimum free. This is real nonzero rate actuation, not acoustic phase
qualification. No crashes/asserts observed; playback remains running, C3 serial
capture closed. Image SHA256:
b3c2b7f609b0259bb03024eda95936d096a0c7b3a2aa51ab44f0d180c05ab836.

Remaining: user hears close but distinct Sony/C3 timing gap with unknown sign;
no blind delay trim made. Measure inter-device acoustic/pin latency separately.
nRF7s console also showed USB underflow79->80; source inserts10ms LC3 silence
on underflow. Sparse receiver losses, real live-divider changes and source
silence insertion are distinct remaining glitch candidates. No sender firmware
or Mac driver edits in this step. Internal SDK HAL used only for arithmetic;
actual actuation still uses the public driver API, documented in
i2s_presentation_start.md. No stock Bluetooth scheduling or controller changes.
