# ESP32-C3 RMT Hardware Timing, Sequencer & Radio Profiler

Beyond standard BLE interrupts and controller HS/HUS timers, `components/c3_cis_re` includes an optional, default-OFF **hardware RMT peripheral suite** (`c3_rmt_*`) designed for zero-CPU deterministic subevent timing, dead-man arrival watchdogs, and nanosecond-resolution RF activity/drift measurement on physical ESP32-C3 hardware.

> [!NOTE]
> **Status & Scope (2026-12-01)**
> - All RMT modules are **default-OFF** CMake options targeting the experimental mixed ACL/BIS controller-stream diagnostic path (`C3_CIS_RE_ACL_CONTROLLER_STREAM` in `c3_acl_controller_rx.c` and `c3_acl_controller_noop.c`).
> - They are **not** compiled into default [`examples/auracast_speaker`](../examples/auracast_speaker/README.md), [`examples/iso_receiver`](../examples/iso_receiver/README.md), [`examples/bis_player`](../examples/bis_player/README.md), or [`examples/scheduler_baseline`](../examples/scheduler_baseline/README.md) firmware builds.
> - Encoding, finite-state recovery logic, watchdog timeout math, and drift PPM estimation are host-verified under ASan/UBSan in [`tools/check_receiver_host.py`](../tools/check_receiver_host.py) (`rmt_features`, `rmt_watchdog`, `rmt_copy_recovery`).

---

## 1. 4-Channel Physical Hardware Allocation (`c3_rmt_core.c`)

The ESP32-C3 embeds **4 independent RMT channels** clocked from the **80 MHz APB bus** (`C3_RMT_APB_CLK_HZ`), with `48` 32-bit symbol words (`C3_RMT_MEM_WORDS_PER_CH`) of dedicated hardware SRAM (`RMTMEM`) per channel. [`c3_rmt_core.c`](../components/c3_cis_re/c3_rmt_core.c) serializes shared peripheral clock/reset/memory acquisition (`c3_rmt_core_acquire()` / `c3_rmt_core_release()`) so the sub-modules never stomp each other's channels:

```mermaid
flowchart LR
    APB["80 MHz APB Clock + RMTMEM (4 x 48 words)"]
    APB --> CH0["RMT Ch 0 (TX, 1 MHz / 1 µs tick)<br/>c3_rmt_sequencer + c3_rmt_copy_recovery<br/>Copy 1 -> Copy 2 -> Copy 3 deadlines &amp; debug GPIO"]
    APB --> CH1["RMT Ch 1 (TX, 320 kHz / 3.125 µs tick)<br/>c3_rmt_watchdog<br/>BIS-arrival timeout (1 ms .. 3,000 ms)"]
    APB --> CH2["RMT Ch 2 (RX, 80 MHz / 12.5 ns tick)<br/>c3_rmt_radio_prof<br/>GPIO-matrix RF burst high/low min/max/sum ns"]
    APB --> CH3["RMT Ch 3 (RX, APB tick)<br/>c3_rmt_radio_prof<br/>Interval edge-to-edge PPM clock drift tracker"]
```

| Physical Channel | Direction | Clock / Resolution | Module(s) | Purpose |
| --- | --- | --- | --- | --- |
| **Ch 0** | TX | `1 MHz` (`1 µs/tick`) | [`c3_rmt_sequencer.c`](../components/c3_cis_re/c3_rmt_sequencer.c), [`c3_rmt_copy_recovery.c`](../components/c3_cis_re/c3_rmt_copy_recovery.c) | Hardware-timed BIS subevent hop sequencer & Copy 1 → Copy 2 → Copy 3 deadline engine |
| **Ch 1** | TX | `320 kHz` (`80 MHz / 250 = 3.125 µs/tick`) | [`c3_rmt_watchdog.c`](../components/c3_cis_re/c3_rmt_watchdog.c) | Non-blocking hardware BIS-arrival deadline watchdog (`1,000 µs` to `3,000,000 µs`) |
| **Ch 2** | RX | `80 MHz` (`12.5 ns/tick`) | [`c3_rmt_radio_prof.c`](../components/c3_cis_re/c3_rmt_radio_prof.c) | Hardware GPIO-matrix RF pulse profiler (counts, min/max/sum ns, last 16 symbols) |
| **Ch 3** | RX | APB clock | [`c3_rmt_radio_prof.c`](../components/c3_cis_re/c3_rmt_radio_prof.c) | Isochronous interval capture & continuous sender-vs-local PPM drift estimator (`c3_rmt_drift_t`) |

---

## 2. How Each RMT Subsystem Works

### A. Subevent Sequencer & Hardware-Timed Copy Recovery (`Ch 0`)
Normally, retrying a missed BIS copy (`C1 -> C2 -> C3` inside a 10 ms interval) relies on controller IRQ timing or software timers. When `C3_CIS_RE_RMT_SEQUENCER=ON` and `C3_CIS_RE_RMT_COPY_RECOVERY=ON`:
- `c3_rmt_seq_build_program()` encodes up to **16 programmable microsecond delays** (`2 .. 65,534 µs` per hop, with optional loop count up to `1023`) directly into RMT Ch 0 TX symbols (`c3_rmt_seq_hop_t`), raising TX threshold/TX-end interrupts in IRAM with microsecond precision (and optionally pulsing a logic-analyzer debug GPIO).
- `c3_rmt_copy_recovery_build()` translates a `c3_bis_plan_t` (`C3_RMT_REC_DEFAULT_RX_DEADLINE_US = 580 µs`, `C3_RMT_REC_MIN_HOP_US = 500 µs`, copy duration `1900 HUS`) into RMT Ch 0 hop tags (`C3_RMT_REC_TAG_DEADLINE_BASE | idx`).
- At runtime in ISR context, the state machine (`c3_rmt_rec_on_hop`, `c3_rmt_rec_on_copy_eof`, `c3_rmt_rec_on_copy_retired`, `c3_rmt_rec_on_slot_start`) decides deterministically whether to abort an overdue RX slot, rearm Exchange Memory for Copy 2 or Copy 3, skip late slots, or cancel remaining copies early once CRC succeeds.

### B. BIS-Arrival Hardware Watchdog (`Ch 1`)
Enabled via `C3_CIS_RE_RMT_WATCHDOG=ON`:
- Runs RMT Ch 1 at `80 MHz / 250 = 320 kHz` (`3.125 µs` per tick), encoding timeouts from **1 ms to 3 seconds** across up to `16` RMT symbols (`c3_rmt_wdog_encode_timeout_us()`).
- Each valid BIS packet or control deadline pets (`c3_rmt_wdog_pet()`) Ch 1 from ISR/task without FreeRTOS timer jitter; if the stream stalls past `timeout_us`, RMT Ch 1's hardware TX-end interrupt fires the configured IRAM callback immediately and records `last_gap_us` / `max_gap_us` / `timeouts`.

### C. Nanosecond Radio Activity Profiler & PPM Drift Tracker (`Ch 2` + `Ch 3`)
Enabled via `C3_CIS_RE_RMT_RADIO_PROF=ON`:
- Uses the ESP32-C3 GPIO matrix to snoop internal baseband/RF TX/RX activity signals onto RMT RX Ch 2 (`12.5 ns` ticks) and periodic ISO anchor edges onto RMT RX Ch 3 without touching controller ROM code.
- Ch 2 feeds `c3_rmt_prof_ingest_symbols()` to track bursts, high/low widths (`high_min_ns`, `high_max_ns`, `low_min_ns`, `low_max_ns`), and a rolling 16-symbol capture buffer.
- Ch 3 feeds `c3_rmt_drift_observe_ticks()`, rejecting missing-interval outliers and computing real-time broadcast clock drift in parts-per-million (`c3_rmt_radio_prof_get_ppm()`) over `drift_window_intervals`.

---

## 3. Relationship to Interrupt Shaping & Default Scheduler Paths

- **Controller timers vs. RMT**: The default **Mode A** BIS overlay and the **Mode B** replacement global scheduler (`c3_sched_*`) use the BLE controller's native **HS** and **HUS** hardware timers (`c3_sched_alarm_native` / `c3_sched_timer_native`), leaving the RMT peripheral free for user applications (IR, LED strips, etc.).
- **Mixed IRQ Priority Shaping (`C3_CIS_RE_IRQ_PRIORITY_SHAPING=ON`, [`c3_intr_priority.c`](../components/c3_cis_re/c3_intr_priority.c))**: Companion option for the mixed controller-stream experiment that configures CPU interrupt priorities across BLE, I2S audio, and RMT interrupts so watchdog/sequencer IRQs preempt non-critical tasks deterministically.

---

## 4. CMake Options Reference

All options live in [`components/c3_cis_re/CMakeLists.txt`](../components/c3_cis_re/CMakeLists.txt) and default to `OFF`:

| CMake Flag | Module(s) Enabled | Verification |
| --- | --- | --- |
| `C3_CIS_RE_RMT_SEQUENCER=ON` | `c3_rmt_sequencer.c` + `c3_rmt_core.c` | Host unit suite `rmt_features` PASS (ASan/UBSan) |
| `C3_CIS_RE_RMT_COPY_RECOVERY=ON` | `c3_rmt_copy_recovery.c` (plus hooks in `c3_acl_controller_*`) | Host unit suite `rmt_copy_recovery` PASS (ASan/UBSan) |
| `C3_CIS_RE_RMT_WATCHDOG=ON` | `c3_rmt_watchdog.c` + `c3_rmt_core.c` | Host unit suite `rmt_watchdog` PASS (ASan/UBSan) |
| `C3_CIS_RE_RMT_RADIO_PROF=ON` | `c3_rmt_radio_prof.c` + `c3_rmt_core.c` | Host unit suite `rmt_features` (stats + PPM drift math) PASS |
| `C3_CIS_RE_IRQ_PRIORITY_SHAPING=ON` | `c3_intr_priority.c` | Host unit suite `hw_features` PASS |
