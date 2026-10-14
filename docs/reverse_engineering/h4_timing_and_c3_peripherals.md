# H4 timing inspiration and alternate C3 peripherals — 2026-09-30

## Scope and environment

Read-only H4/C3 disassembly and current SDK source; one default-off C3 raw
status observer added. ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643,
C3 v0.4/controller51d9dfd. No H4 function, register address or layout ported.
No DMA, watchdog, NMI, RTC clock, PHY or RF calibration changed.

## H4 evidence recovered in this pass

**CONFIRMED raw behavior:** H4 app58.o `KufRRL...` disables bit0 at
600c11f4, sets bits0/1/8 at600c1054, sets bit13 at600c1060, clears
600c120c/1210, programs low10bits100 and bit31 at600c11fc, and sets
bit0 at600c11f8/1200. It clamps the ISO coexistence-protection input to at
least5000, transforms it, writes low24bits of600c1214, then setsbit31.
It transforms literal1000, writes low20bits at600c1234, then setsbit31.
This demonstrates multiple independently configured ISO-associated modem
controls. Names such as timeout/protection comparator are LIKELY; exact
register semantics and units UNKNOWN. Evidence:20260930_h4_iso_thresholds.dis.

**CONFIRMED conversion path:** app109.o `197u...` subtracts context+4 from
input, calls common10.o `iN19...` on signed magnitude, and adds/subtracts
from context+0. Common helper applies left/right shifts from a shared byte.
Thus the written values are transformed, not simply the literal5000/1000.
Physical time units/clock calibration ownership remain UNKNOWN.
Evidence:20260930_h4_threshold_transform.dis /20260930_h4_time_scale.dis.

**CONFIRMED separate transaction:** app110.o `veM5...` forms a pointer into
40800000 from record+4, reads pointed+16, writes pointer|bit31 to600c10d8,
polls completionbit30 and testsbit31, then processes timing fields. Exact
meaning and anyCIS-to-this-record identity UNKNOWN. This is a hardware
handshake used by scheduler transactions, not a generic FreeRTOS timer.

**DISPROVEN direct offset transplantation:** C3 `r_emi_em_base_init` allocates
1260bytes, clears it, encodes its pointer with selector0x1400 and writes
60031214. H4's +0x214 write is a transformed threshold; C3's corresponding
numerical offset is a buffer mapping. Similar modem apertures do not imply
register equivalence. Evidence:20260930_c3_emi_base_init.dis.

Design inspiration: keep event transactions, protocol receive window,
coexistence protection, and software fallback as distinct mechanisms.
Recover equivalent C3 consumers rather than cloning H4 offsets.

## Peripheral feasibility matrix

| Candidate | Evidence/status | Useful role / remaining gate |
|---|---|---|
| Controller HS/HUS timers | CONFIRMED C3 setters: HS writes600310e8; HUS writes600310ec/f0 with624-fine. Controller mask/ack bits and rwip_env updated | Best clock domain for anchors, but shared scheduler ownership must be recovered; cannot steal the current timer |
| GPTimer + IRAM ISR | CONFIRMED current experiment:8ms request at about8004–8005us; hardware completion may follow roughly7ms later | Already useful for fallback and measurement. More interrupt priority does not by itself fix measured post-request delay |
| SYSTIMER alarm1 | LIKELY candidate: C3 has3alarms; selected single-core tick setup uses0, esp_timer uses2 | Source suggests1may be free; verify all owners and runtime state before allocating. Sharing the counter avoids a new clock conversion, but BB still must complete |
| FreeRTOS tasks/timers | CONFIRMED selected config100Hz (10ms ticks) | Configuration, draining, loss reporting; packet boundaries use controller callbacks/IRAM interrupts. Raising tick rate would not change BB abort behavior |
| Interrupt matrix / priority | CONFIRMED separate RWBLE/BB and timer interrupt sources; GPTimer priority selectable | Measure mask/priority-induced latency; use supported allocation and minimalISR. NMI ownership/context is not recovered, so it is not a proven seam |
| General GDMA | CONFIRMED SDK peripheral selectors:SPI2/UHCI/I2S/AES/SHA/ADC; reservedIDs1/4/5,9..63invalid | No exposed BLE/timer trigger. Reserved-ID behavior UNKNOWN. Existing BB descriptor/buffer machinery is the stronger packet path; timer-to-MMIO DMA writes are not established |
| ETM / autonomous timer-to-BB route | SDK C3 does not expose SOC_ETM_SUPPORTED or GPTimer ETM capability | No documented route; physical absence not inferred. Need actual routing or controller call-site evidence before writes |
| RTC timer / slow clock | CONFIRMED RTC timer,48-bit LP timer and slow-clock-dependent machinery | Sleep/anchor preservation and long deadlines after clock conversion. No demonstrated tighter active radio completion control |
| RTC memory | CONFIRMED8KiB SRAM in RTC in datasheet | Potential compact reset-persistent crash/trace records. Does not launch/terminate RF events |
| RTC/TG watchdog interrupt | CONFIRMED stage/interrupt controls in headers | Could detect a stalled experiment. No direct BB completion route established; replacing watchdog behavior would also change reset supervision |
| Existing BLE RX/TX engine | CONFIRMED descriptors and four packet-triggered10ms event retirements | Highest-priority route: proper RX end/window mode, safe TX/Null descriptor ownership, native completion and reservation |

General GDMA lacks a published BLE selector; this is NOT evidence that the
baseband lacks its own DMA or hidden functionality. No unsupported selector
was tested. Likewise no claimed impossibility follows from absentSDK ETM.

## Concrete next experiments

1. Read60031060 at first8 end requests and real endISR entries. Stock
   reset-try helper reads it without clearing, masks20001 before reset.
   Record raw values only; do not name bits or force reset. Distinguish
   pending engine state from timer/CPU request latency.
2. Recover record receive-window/duration/end consumers in C3 normal RX
   modes, especially how stock ACL/sync ends while DTM remains continuous.
   Align arbiter reservation with occupancy beforeACL coexistence.
3. Continue H4's threshold/transaction consumers to identify their actual
   end/skip interrupt behavior, then look for C3 functional counterparts.
4. Extend fixed-buffer packet-triggered retirement beyond proofquota with
   loss/missed-anchor accounting and explicit controller resource ownership.
5. Recover native timed Null response path; external timers alone do not
   establish RX-to-TX turnaround or correct packet descriptor ownership.

## Sources

Local: soc/esp32c3/soc_caps.h and gdma_reg.h; freertos/port_systick.c;
esp_timer_impl_systimer.c; GPTimer source/header; rtc_cntl_reg.h; archive
and ROM disassembly above. Exact source evidence is isolated in this component.

Official references checked:
[ESP32-C3 datasheet](https://documentation.espressif.com/esp32-c3_datasheet_en.html),
[TRM](https://www.espressif.com/sites/default/files/documentation/esp32-c3_technical_reference_manual_en.pdf),
[GPTimer guide](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32c3/api-reference/peripherals/gptimer.html).
Local6.1headers, not older guide signatures, govern implemented code.

## Wi-Fi reverse-engineering comparison and observer validation

Source: https://arxiv.org/html/2501.17684v3 (sections 4.1–4.4), read 2026-09-30. The paper combines archive undefined-symbol renaming/hooks, volatile MMIO analysis, QEMU register-access logging, and physical validation. Transfer the method, not its Wi-Fi register semantics. QEMU models can expose software sequencing but cannot establish unimplemented Bluetooth hardware behavior or timing. Its Wi-Fi DMA mechanism does not establish a GDMA-to-BLE trigger route.

Next targeted analysis: inventory Bluetooth MMIO consumers/writers in ROM and archive, correlate candidate timeout/abort operations with packet and event boundaries, and compare H4 operations by data flow rather than numerical register offsets. Keep hook ABI evidence and callback records inside this component; no Wi-Fi controller replacement.

CONFIRMED (bounded source-off observation): `evidence/20260930_bbstatus_idle_serial.log` contains 65 starts, 64 deadline requests, zero timer arm errors, and a clean return to advertising. First eight samples of 0x60031060 are zero at request and completion. Request-to-end latency is about 985–996 us. UNKNOWN: status bit meanings and whether active-source delayed completion produces a different pattern. This observation does not validate continuous CIS reception or ACL coexistence.

## 2026-09-30 follow-up: targeted ROM inventory

Added `tools/mmio_comment_inventory.py`, a read-only host indexer of explicit objdump address annotations. Output: `evidence/20260930_c3_rom_mmio_annotations.md`. It deliberately does not infer addresses from incomplete register data flow. Computed accesses are missing; this is not an exhaustive MMIO map. Executed against the rev3 ROM disassembly successfully.

Revalidated the ROM BLE packer: PC40030cb6 reads input+26; 40030dac shifts it by8 on the input+28==0 branch; 40030de6..dec truncates and stores the packed control halfword at mapped base+16*slot; 40030d88 submits slot|0x80000000 to60031100. Existing installed archive packer evidence already establishes the analogous mapping (see findings and scheduler_layout); this is cross-checking, not a newly discovered API. UNKNOWN: what this control bit means in activity mode29. Earlier setting alone did not bound reception.

Revalidated ROM frameISR40029f68: first calls IP+1720 with env and1; branches on env+42==2 for cleanup; otherwise updates priority/flags and calls IP+1712 for reinsertion, clearing env+42 on successful return. Thus altering env+42 to2 would request cleanup rather than a reusable bounded receive window; keep current experiment's separation between hardware bit26 and lifecycle state. No new controller write or replacement was introduced.

Active-source BB status correlation is prepared but requires reloading the quota-expired nRF transmitter via physical DFU reset. Normal BLE image remains installed pending that step.

### Active-source result and C3 software correction

The BB status observer remains zero forfirst8 active request/end pairs. A subsequent full-run cadence counter showedfour10ms intervals followed bysixty20ms intervals. Continuing guarded packet-triggered completion after the four-copy storage fills yielded64 successive10ms anchor intervals (65starts/64requests) with clean recovery. See20260930_postcapture_active_serial.log and findings.md. This is a C3 software-path improvement using its existing baseband completion and scheduler; it does not require borrowing H4 MMIO, RTC, watchdog or GDMA. No continuous payload or loss-handling claim.

## Ghidra transaction cross-check

Export20260930_ghidra_h4_transactions.c exposes literal assertion path `stack/src/base/sched/sched_txn.c`, consistent with generic scheduler transaction code. Observed mode-dependent signed offsets from hardware-record+28/+32/+36, record timestamp+16, context+64 timing, and arithmetic with control low9/high9 bitfields suggest timing correction (LIKELY); physical units and CIS-specific necessity UNKNOWN. Do not interpret600c10d8 as proof of mandatory ISO-only hardware. Export is inferred C; original110.o relocation/disassembly remains authoritative.

## Current interpretation after receive tests

Timing is split: controller software computes/submits anchors and descriptors; baseband executes radio work and reports completion; our GPTimer issues an additional software fallback stop request. A request is not a completed hardware boundary. Latest6000/8000us comparisons inevent_completion_timing.md show variable source-phase behavior; neither establish a universal abort bound.

H4 has a confirmed separate CIS software procedure/event path entering the shared controller scheduler, plus ISO-associated modem register programming in its coexistence module. Separate software and ISO-associated controls do not prove an independent CIS radio engine. The missing static edge remains CIS scheduled record -> actual RX/TX descriptor -> packet-end/subevent transition. Generic sched_txn MMIO handshake is not assigned ISO-only meaning. Exact packet-format selector, automatic CIS turnaround/window settings and equivalents on C3 remain UNKNOWN.

Priority comparison: recover that H4 edge and find functional C3 equivalents for bounded receive-window/end conditions and preprogrammed response; compare masks/field consumers/dispatch conditions, never numerical offsets. C3 already receives the synthetic CIS-compatible header/payload using its existing RX engine; that narrows packet reception feasibility but not mandatory response, hopping, encryption or ACL coexistence.
