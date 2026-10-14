# BIG anchor/channel preparation — 2026-09-30

## Implemented and confirmed

- c3_bis_channel.c: fixed CSA#2 ISO state, event/subevent selection, used-map
  index retained. Core sample vectors pass: full-map event0=25/1/16/36,
  event1=20/36/12/34, sparse two-channel event11 alternates1/2.
- c3_bis_plan.c: one unencrypted/unframed2M BIS, BN1/PTO0, NSE1..3,
  IRC=NSE, one-PDU-sized SDU. Unsupported shapes rejected. Computes AA/CRC,
  channels and candidate subevent times. Task-side advancement handles elapsed
  events and full controller-clock wrap; no scheduler or radio writes.
- BIGOffset is a LOWER bound; true anchor may be one unit later. Planner
  retains uncertainty_hus=60 or600. Units300 is rejected below491460us offset.
  This uncertainty is additional to clock drift and timestamp-reference error.

## C3 timestamp evidence

ROM symbols: lld_sync_env=3fcdfc44, lld_exp_sync_pos_tab=3fcdfc94,
sdk_cfg_priv_opts=3fcdf96c. ROM4002814c..400281ac reads PHY at sync_env+88
and computes fine=624-(descriptor+12 &1023)-2*table[PHY], with an optional
extra subtraction from sdk options+62. It decrements28-bit coarse and adds625
until fine is nonnegative, then stores corrected time at env+68/+72.
Descriptor coarse is+8/+10. Export:20260930_ghidra_c3_periodic_fields.c.
Linked stub400012f0 jumps to40028072; the archive copy is discarded.

Live2M records report nativePHY1, correction28us, extra0. Snapshot intervals
are224 coarse ticks plus3HUS (~70001.5us); payloadCount advances7, consistent
with10ms BIG/70ms periodic advertising. Arithmetic/coherence CONFIRMED; exact
antenna packet-start reference required by BIGOffset remains LIKELY pending
real BIS reception or independent timestamp comparison.

Startup BIGInfo used offset6632/units300 and payloadCount0 for an event nearly
2s ahead. Another record described the same first event with a lower-bound
change within one300us unit. Do not hardcode steady-state offset83/30us.

## Ownership handoff

Default-off CONFIG_C3_CIS_RE_BIS_HANDOFF_TEST captures an immutable first
accepted candidate, calls public ble_gap_periodic_adv_sync_terminate, observes
known slot1 becoming NULL, then advances the candidate to at least20ms ahead.
Periodic acquisition cancels scanning through NimBLE. No new radio event is
inserted. This proves release of that slot, not all possible controller activity.

Two live handoffs passed: terminate rc0, slot1 released, future plan accepted.
Latest:20260930_bis_handoff_uncertainty_serial.log, uncertainty600HUS.
Source-absent capture20260930_bis_handoff_serial.log safely skipped after10s.
No assert/watchdog/reset or trace drops captured. Logger free stack868bytes.

## Next

Connect cached AA/CRC, first-subevent channel and future anchor to the guarded
idle RX fixture. Require successful periodic termination, known slot release,
no ACL and stock object ownership. Widen initial RX for offset-unit uncertainty,
preparation and drift. Begin with one subevent per10ms event; planner support
for three subevents does not prove rapid hardware retuning. Compare raw payload
with Debian HCI data and replace synthetic PRBS9-only validation for this test.
Retain bounded end-request/TestEnd cleanup; stop on instability.
Receiver integration is NOT implemented yet; no real BIS packet is claimed.

## Primary references

- [Core6.1 LL](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/link-layer-specification.html):4.4.6.11,4.5.8.3.
- [Zephyr lll_chan.c](https://github.com/zephyrproject-rtos/zephyr/blob/main/subsys/bluetooth/controller/ll_sw/lll_chan.c):CSA#2 and Core vectors. Download SHA256 b0fd6cd6a6887d63318cba687aa7b9a57bf30c3699b7e16facc86881128aae34.
- [Zephyr ull_sync_iso.c](https://github.com/zephyrproject-rtos/zephyr/blob/main/subsys/bluetooth/controller/ll_sw/ull_sync_iso.c):offset referenced to packet start. Download SHA256251141668738f334a4edc2ab89abfe48175c79908af260c9927210e580088820.


## 2026-09-30 — first real Debian BIS payload reception

ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643, C3 v0.4,
controller 51d9dfd. Build config: baseline/sdkconfig.bis_live; reproducible
build/flash command is tools/build_bis_live.sh. Image SHA256:
ceba657ee15975a4c35404ff8934b15580ff871b4d536943788d8dfd3c4ee1eb.

CONFIRMED: live BIGInfo handoff into the guarded DTM-backed fixture received
real unencrypted BIS-format PDUs from the Debian MT7925 kernel-owned BIG.
Task sink delivered six 40-byte payloads (240 bytes); four complete logged
payloads match notes/evidence/20260930_bis_payload40.bin exactly, byte for byte.
Debian btmon ISO TX carries that same source file. This is packet reception,
not LC3 audio reception, ISOAL completeness or sustained standards conformance.

CONFIRMED: public scan inactive and sync slot released did not clear all manager
activity state. Read-only snapshot after 200 ms: state64 bytes 06 00 00.
ROM r_llm_no_activity examines table [p_llm_env+8], stride68, state byte64,
count from SDK options byte13, rejecting any nonzero record. Initial RX tests
returned HCI Command Disallowed 0x0c before the LLD constructor. A stock NimBLE
ble_hs_startup_go() reset changed states to 00 00 00 and RX startup returned0.
Exact declaration comes from ble_hs_startup_priv.h. No manager state was forced.
LIKELY: state06 is a retained configured activity; its enum/ownership remains
UNKNOWN. Reset is a diagnostic handoff, not an ACL coexistence implementation.

CONFIRMED: reset elapsed3546us, measured controller clock shift2HUS,
pair spans5/7us; no rebase required in this run. Test End confirmed status0,
and advertising resumed. Its received_packets=0 is a DTM counter and does not
represent the component's copied normal-format payloads.

Limitations: 65 starts, 57 missed-anchor skips, seven data completions, six task
payloads, one ring drop. Most empty events advanced20ms; deadline-to-completion
can consume the next10ms slot. Only first subevent/channel is programmed,
not all three subevents. RF end remains unbounded after quota until Test End.
No captured panic/assert/watchdog/HCI corruption. Initial serial bytes include
pre-reset output; evaluate this experiment after the reset boot banner.

Tests: source-off safely skipped; two pre-reset active attempts rejected0x0c;
manager-reset active capture passed payload comparison; embedded build and flash
hash verified. Broad private-header compile failure fixed with narrow header.
Evidence: 20260930_bis_live_manager_active_serial.log and
20260930_bis_live_manager_hci.log. Ports closed, diagnostic image left installed.
Next: improve empty-event completion/cadence, remove task ring drop, repeat
real payload reception, then carry actual LC3 frames. CIS still needs LLCP,
ACK/sequence behavior, timing and ACL coexistence.


## 2026-09-30 — cadence improvement and real LC3 BIS payloads

IDF fff9895c82d744c7237be8847347bdd1b07c6643; C3v0.4;
controller51d9dfd. Live image SHA256:
a78d9ebb3c3e1f3a64ed9671b077f04fcab53a8c278aa2484f086289ba4d60cf.
Build/flash verified with tools/build_bis_live.sh and baseline/sdkconfig.bis_live.

Change1: diagnostic deadline6ms ->2ms. Change2: cache first four payloads in
fixed task-owned storage and log after TestEnd. No new controller ABI/layout,
ISR logging or packet-path allocation. Existing first-subevent RX fixture only.
Broadcaster warmed up5s before C3 reset to avoid startup data availability as a
confounder. Thus improvement cannot be attributed solely to deadline change.

CONFIRMED: known-pattern repeat delivered61*40=2440bytes, zero ring drops,
61 cadence deltas10ms and three20ms skips across64 completions. Four dumped
payloads match source and HCI exactly using tools/verify_bis_payloads.py.
Evidence: 20260930_bis_live_2ms_active_serial.log / _hci.log.

CONFIRMED: actual LC3 payload reception via real Debian BIG. Installed Debian
liblc3-dev/liblc3-1 version1.1.3+dfsg-1. Host-only plain-C fixture
 tools/debian_lc3_source.c generates200 raw40-byte frames from a1kHz tone,
mono48kHz,10ms; independently calls host lc3_decode for every generated frame,
requiring success. Library declarations read from installed /usr/include/lc3.h;
primary API reference https://github.com/google/liblc3/blob/main/include/lc3.h.
No LC3/container header sent; isotest sends one40-byte raw frame per10ms SDU.
Fixture file notes/evidence/20260930_lc3_40.bin SHA256:
211957eb34565e97a09d30fec5f3ca638f97178df942a98ee62f1c8ddd9007d3.

C3 delivered61 LC3-sized payloads/2440bytes, zero ring drops, bad_shape=0,
bad_time=0. Four complete dumps match generated LC3 frames and actual Debian
HCI ISO bytes exactly. Verifier parsed2962 HCI packets. Source remote directory:
/root/debian_bt_logs/20260930_bis_lc3. Local evidence:
20260930_bis_lc3_active_serial.log and 20260930_bis_lc3_hci.log.
Only dumped packets are byte-verified; other57 delivered payloads are not
claimed individually content-verified or decoded. PRBS bad_payloads remains
unmeaningful in this configuration. Reception uses raw valid-shape filtering,
not a completed CRC-status/ISOAL conformance implementation.

Stock reset elapsed3524us, measured shift1HUS; states cleared, RX accepted.
TestEnd status0, advertising resumed. No captured assert/panic/watchdog.
Serial closed; diagnostic image remains installed; remote sources bounded.

Remaining blocker: three empty completions arrived up to~6.9ms after the2ms
request and forced skips. Packet completions were<=19.5us after request.
Shortening deadline does not guarantee hardware event termination. Quota still
leaves event65 live until TestEnd. Do not call this sustained10ms receiver or
ACL coexistence. Next: task-side C3 LC3 decoding after allocator/stack audit,
missing-frame accounting/PLC, bounded completion and longer reception with
all required subevents and channel-map/control handling. CIS LLCP/ACK remains.


## 2026-09-30 — BIS-counter gaps, PLC and prompt quota cleanup

IDF fff9895c82d744c7237be8847347bdd1b07c6643, C3v0.4,
controller51d9dfd. Latest live BIN SHA256:
f3017a18c84b52cfa0593ab6c05110780cafea40428306d001d98791fa2d1bc6.
Build/flash/hash verified; baseline/sdkconfig.bis_live unchanged.

Implementation: latch component-owned scheduled BIS16-bit event counter at
owned RX start (separate from mutable next-event counter), copy2bytes into
preallocated record before ring publication, forward to the task sink. No new
undocumented ABI/layout writes. Task compares counters modulo65536, suppresses
same-counter duplicates and inserts up to8 PLC frames for forward gaps; larger
or backward jumps count resync without an unbounded catch-up loop. Counter is
our scheduling counter inferred from BIGInfo, not an on-air field validation.
First packet establishes baseline; leading/trailing loss is not accounted yet.

CONFIRMED: PLC-active capture delivered62 actual frames plus4 successful PLC
frames, zero errors/drops/duplicates/resync,63360PCMbytes, maximum batch5148us,
free stack2376bytes. Four actual payload dumps match source and HCI exactly.
Evidence:20260930_bis_lc3_plc_active_serial.log and _hci.log.
Two empty events plus two skipped anchors explain four missing event counters.
Max timing now includes PLC catch-up and current decode, not single-frame CPU
execution time. Preemption is included. PCM overwritten in fixed buffer; no
I2S/output queue, so PLC currently advances decoder state and counters only.

Cleanup experiment: task detects64 completions instead of waiting4s. Immediate
TestEnd submitted rc0 but never confirmed after3s. No captured crash/assert.
DISPROVEN: immediate quota stop reliably completes. Test suspended, stock ROM
stop/frame paths inspected, hardware reset via verified flash before retry.
ROM r_lld_test_stop4002a888 branches on raw environment byte42: zero removes
and sends completion; one sets hardware bit26 then byte42=2; frame ISR handles
byte42=2 completion. These bytes are raw evidence, not declared C structures.
A queued/start transition race is LIKELY, exact cause UNKNOWN. Disassembly:
20260930_test_stop.dis and20260930_test_frame_isr.dis.
Initial compile failure used private quota macro in app; replaced with own
component bool getter, build passed. No controller guard override introduced.

Task-only50ms settling delay before stock TestEnd passed live:64 copied frames,
64 successful decodes, zero PLC/gaps/ring drops/errors,61440PCMbytes,
max measured decode4782us/free stack2376bytes. Cadence64*10ms, no skips.
Quota detected1739ms, TestEnd confirmed1799ms; RX began1099ms. Advertising
resumed2309ms, decoder closed rc0. Four full dumps match source/HCI exactly.
Evidence:20260930_bis_lc3_settle_active_serial.log and _hci.log.

CONFIRMED: prompt cleanup works in this run and avoids the former multi-second
post-quota interval. UNKNOWN: race-free cleanup under all timing, strict RF
bounds. Event65 still starts and is stopped by stock TestEnd after settling;
it has no component packet delivery/end-request quota. Do not claim it removed.
No captured assert/panic/watchdog; serial closed, diagnostic firmware retained;
Debian source bounded25s. Real LC3 source unchanged, generated file hash in
previous entry. No nRF change.

Next: resolve queued/running ownership at TestEnd, account leading/trailing
loss, deliberate-loss PLC and wrap/duplicate checks, then longer reception
and subevent/control handling. C3 PCM output proved in RAM only; I2S and CIS
LLCP/ACK/ACL coexistence remain unfinished. No full decoder heap audit claim.
