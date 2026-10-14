## Estimated BIS synchronization and presentation references — 2026-10-02

CONFIRMED: added plain-C c3_bis_timing.c/h, restricted to the existing
unencrypted one-BIS, unframed, BN1/PTO0, 2M, 10 ms fixture. It derives
BIG_Sync_Delay from accepted BIGInfo, validates the subevent spacing, and
preserves estimated BIG anchor, SDU synchronization reference and presentation
reference in each fixed output record. Missing intervals receive references too;
duplicate copies do not create a new reference. BASE Presentation_Delay is
copied into the worker configuration before its static task starts. No RF,
controller ABI, callback, timer or scheduler programming changed.

Standards evidence (checked against Core 6.1, not inferred from symbol names):
- Vol 6 Part B 2.1 and 2.6: an unencrypted 2M packet occupies
  4*(2-byte preamble + 4-byte AA + 2-byte header + Max_PDU + 3-byte CRC) us.
- Part B 4.4.6.4: BIG_Sync_Delay is (Num_BIS-1)*BIS_Spacing +
  (NSE-1)*Sub_Interval + maximum packet time. One BIS removes the first term.
- Part G 3.2.2: this unframed BIS synchronization reference is the associated
  BIG reference anchor plus BIG_Sync_Delay.
- BAP 7.1.1: Presentation_Delay measures the interval from that reference to
  presentation. It includes implementation processing delays.

Sources:
[Core 6.1 Link Layer](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/link-layer-specification.html)
[Core 6.1 ISOAL](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/isochronous-adaptation-layer.html)
[BAP 7.1](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/16212-BAP-html5/out/en/index-en.html)

Supported-fixture calculation: Max_PDU=155 gives 664 us packet duration;
NSE=3 and Sub_Interval=814 us give 2,292 us BIG_Sync_Delay. BASE adds
40,000 us, so the estimated presentation reference is anchor+42,292 us.
The new output ring occupies 1,472 bytes rather than 1,344; immutable worker
timing adds eight bytes. No new allocation in reception/decode paths.

ASan/UBSan host tests PASS for the fixture calculation, clock wrap, too-tight
spacing, unsupported PHY/framing/multiple BIS/PTO, single-subevent duration,
and out-of-range BASE delay. Target build/flash PASS. IDF
fff9895c82d744c7237be8847347bdd1b07c6643, controller 51d9dfd, C3 revision 0.4.
Installed/tested image SHA256:
16f4925d5e4fa4b32cffe8da040a3867c79e4ba7c72d9effbbf5ae48785334b6.

Ten-second live run: 880 decoded + 121 concealed = 1,001 consumed outputs;
zero codec errors, pending records or input/output drops. Worker maximum emission
lateness 974 us. All 2,002 jobs retired, zero bad receipts and clean owned stop.
PCM maximum readiness 16,653 us after estimated anchor; zero estimated
presentation misses, minimum margin 25,639 us. Selected copies: 851 first,
29 third, zero middle. Frame loss 121/1,001 = 12.09%; this timing change does
not resolve RF loss. No assert/reset observed; source stopped, serial closed.
Evidence: evidence/20261002_bis_timing_{setup,live}.log.

CONFIRMED formula implementation and bounded-run accounting. LIKELY useful
presentation-reference estimates. UNKNOWN absolute RF anchor accuracy,
inter-receiver skew and actual audio presentation: no I2S/output scheduler is
implemented. Do not equate a positive calculated margin with compliance.
Current 16-bit fixture counter is not full 39-bit BIS ISOAL payload ownership.
Unsupported encrypted BIGInfo is rejected by the existing decoder before this
helper; the helper itself accepts already-decoded unencrypted parameters only.

Next: validate recovered anchor against independent radio timing when nRF access
returns; retain these typed references in the receiver API. Middle-copy receive
requires its own ownership/timing changes and remains unfinished. No I2S yet.

## Clock tracking update — 2026-10-02

Live bounded first/third receiver now slews future reference anchors from copied
RX timestamps.10s: residual51..53HUS, correction407HUS,904LC3decoded,
99missing,1readydeadlineover10ms. See [clock_tracking.md](clock_tracking.md).
The +/-800HUS cumulative policy limit prevents claiming continuous tracking.
Presentation/I2S clocks and absolute RF timestamp calibration remain unfinished.

# BIS/LC3 timing and multiple speakers

## Standards timing

LC3 raw frame bytes carry encoded samples, not wall-clock playback timestamps.
BIS/BIG scheduling provides a common radio timeline; ISOAL provides the SDU
synchronization reference. For our unframed BN1 configuration:

SDU synchronization reference = BIG reference anchor + BIG_Sync_Delay.
Playback time = SDU synchronization reference + BASE Presentation_Delay.

References: Bluetooth Core6.1 Vol6 PartG3.2.2 and3.3
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/isochronous-adaptation-layer.html
and BAP7.1
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/16212-BAP-html5/out/en/index-en.html

Framed ISOAL has explicit time offsets and a different formula. Do not apply
these unframed equations to unsupported framed payloads. Raw arrival time is
not presentation time. Retransmitted copies of one SDU must keep the same
presentation reference, not receive a new deadline.

## Current implementation

Each copied record now carries the component-owned scheduled BIS counter and
estimated BIG anchor (coarse/fine), restored from the400us early acquisition
margin. ISR uses only32-bit arithmetic and fixed record writes. Task compares
anchor, callback observation time, sink invocation and PCM-ready time.

Anchor uncertainty field is BIGOffset quantization60/600HUS, not a proven bound
on antenna timing or total phase error. Our descriptor timestamp normalization
was cross-checked with stock sync arithmetic, but absolute RF phase is not
calibrated. Current timestamp is not a finished ISOAL SDU reference.

100Hz RTOS tick /10ms drain capture:63 frames,2PLC, zero errors/drops, queue
mean4409us/max4446us, observation relative estimated anchor489..515HUS,
PCM ready max9965us after anchor, zero over10ms. These are local processing
measurements in one bounded run, not source-to-speaker latency. No I2S yet.
Evidence:20260930_bis_lc3_timing_serial.log. Image SHA256
5cac7da179f17413702048bafe6422592ed208560bb036b84539643b4df9a7b5.

## Multiple C3 speakers — remaining implementation

One BIS can deliver identical audio to multiple independent sinks without one
ACL per sink. Each maps the same source event/SDU to its own local clock.
Receivers need not share identical numeric local clock values. Each renders
the same sample at the shared source-relative presentation deadline.

Needed before a synchronization claim:
1. Recover accurate RF/SDU reference and BIG_Sync_Delay from supported timing.
2. Read or deliberately configure common presentation delay; current isotest
   source is a rawBIG fixture, not a complete BAP BASE audio broadcaster.
3. Keep periodic/BIG timing refreshed or use accurately recovered RX timestamps
   to estimate phase/rate. Current one-shot BIGInfo/reset drops periodic sync;
   long-term oscillator drift is not corrected.
4. Fixed PCM queues, timed I2S DMA start, calibrated DAC/output delay.
5. Compensate independent sample-clock drift, using supported clock adjustment
   or task-side resampling; do not reset DMA on every packet.
6. PLC for loss preserves sample positions/deadlines; never shift subsequent
   playback later because a packet was lost.
7. Measure two receivers on the same source using a shared logic analyzer or
   oscilloscope. No two-receiver synchronization test has been performed.

RTOS task timing is used for decode; hardware/DMA must pace sample playback.
No BASE parser, presentation scheduler, clock servo, or multi-speaker output
exists yet. A10ms codec frame is not a10ms end-to-end latency promise.


## 2026-09-30 — estimated anchors and local delivery latency

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3v0.4;
controller51d9dfd. Latest image SHA256:
ad66d744b5bd2f35daf999dc42b94fe573b9eef93589ee9f6d1bcab43122c369.
Embedded build/flash/hash verified. baseline/sdkconfig.bis_live now uses
CONFIG_FREERTOS_HZ=1000; live task drains every1ms,4s cap retained. Radio
scheduler/PHY unchanged. Higher RTOS interrupt load and power not quantified.

Copied fixed records now include estimated scheduled BIG anchor and its
BIGOffset quantization uncertainty. Start callback restores400us early RX
margin using32-bit arithmetic; task calculates signed observation offset,
observation-to-sink queue age, and anchor-to-PCM-ready delay modulo controller
clock wrap. No callback logging/heap/task notification was added. Other
fixture modes supply zero BIS metadata and ignore it.

CONFIRMED:100Hz/10ms-drain timing capture received63, PLC2, zero errors/drops,
queue mean4409us/max4446us, observed-anchor489..515HUS, ready max9965us,
zero >10ms. Timing image5cac7da179f17413702048bafe6422592ed208560bb036b84539643b4df9a7b5.

CONFIRMED:1kHz/1ms-drain repeat received60, PLC8, zero errors/drops,
queue mean1012us/max1042us, observed-anchor488..515HUS, ready max6502us,
zero >10ms, max decode+PLC batch5172us, free task stack2328bytes.
Three complete parsed payload dumps match source/HCI exactly (the fourth dump
was interleaved with another logger and not counted by the verifier). TestEnd confirmed0,
advertising resumed, decoder closed0. No captured panic/assert/watchdog.
Four empty events/four skipped anchors still exist; no reliability improvement
claimed from the tick change. These two timing runs are not controlled drift/
latency benchmarks over every possible scheduler load.

Source started prematurely during the full tick-change rebuild expired before
initial capture: no BIGInfo, safe skip after10s. Restarted bounded source after
flash and repeat passed. Do not classify that source-absent run as RX failure.
Serial closed; diagnostic image retained; Debian repeat source bounded40s.
Evidence:20260930_bis_lc3_timing_serial.log / _hci.log;
20260930_bis_lc3_1ms_serial.log (source absent);
20260930_bis_lc3_1ms_retry_serial.log / _hci.log.

UNKNOWN: microphone-to-speaker latency, absolute RF phase accuracy and
inter-speaker skew. Current anchor uncertainty60HUS=30us is quantization only,
not total error. Current metadata is not yet ISOAL SDU synchronization reference.
For unframed BIS Core6.1 PartG3.2.2 specifies SDU reference as BIG reference
anchor+BIG_Sync_Delay. BAP7.1 adds common BASE Presentation_Delay for rendering.
LC3 raw bitstream supplies no wall-clock presentation deadline. Decoder-ready
measurement here is relative to our estimated BIG anchor, not a BAP playback
measurement. Primary references and remaining speaker synchronization steps
are recorded in notes/audio_timing.md.

Multiple receivers can listen to the same BIS. Each must map source event/SDU
timing to local clock, decode ahead, and render at a common deadline. Needed:
calibrated timestamp/reference, BASE or explicit presentation configuration,
source-clock tracking after initial sync, timed static I2S DMA, DAC delay and
sample-clock drift compensation. Current one-shot BIGInfo/reset drops PA sync,
so long-term radio/audio drift is not corrected. No multi-device synchronized
playback is implemented or tested.

Next: stop queued/running ownership for longer tests; update source phase/rate
tracking from valid RX timestamps; supported ISOAL/presentation metadata; then
fixed PCM/DMA playback. CIS negotiation/ACK/ACL coexistence still unfinished.
