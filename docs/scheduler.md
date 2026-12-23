# Replacement Global Scheduler (`c3_sched_*`)

The **ESP32-C3 Replacement Global Scheduler** (`c3_sched_*` in [`components/c3_cis_re`](../components/c3_cis_re/)) is a fixed-storage, IRAM-closed controller arbiter, event dispatcher, planner, slicer, and dual hardware-timer owner that takes over the ESP32-C3 RW-BLE scheduler safely through an atomic `r_ip_funcs_p` route-table transaction.

> **Scheduler Backends at a glance**
>
> | Scheduling Mode | Status & Default | Where It Runs | What It Replaces |
> | --- | --- | --- | --- |
> | **Mode A — Qualified BIS Overlay** ([`scheduler_explained.md`](scheduler_explained.md)) | **Default-ON** in speaker/receiver examples | [`auracast_speaker`](../examples/auracast_speaker/README.md), [`iso_receiver`](../examples/iso_receiver/README.md), [`bis_player`](../examples/bis_player/README.md) | Keeps the stock RW-BLE arbiter intact and inserts reconstructed BIS RX descriptors while ACL is idle (`acl_idle`). |
> | **`rt_flat` (V3) — Active Target Scheduler** (`schedulers/rt_flat/c3_rt_sched.c`) | **Active target** for concurrent ACL + BIS/CIS | [`auracast_speaker`](../examples/auracast_speaker/README.md) (`C3_AURACAST_SCHED_V3=ON`), [`bis_player`](../examples/bis_player/README.md) (`C3_BIS_PLAYER_SCHED_V3=ON` / `C3_BIS_PLAYER_CONTINUOUS=ON`) | Compact flat IRAM arbiter/programmer route replacement with family-aware directional guards, retained-program tracking, bounded ACL deferral, and shared `c3_rt_sched_standalone_cutoff()`. |
> | **Mode B — Global Replacement Scheduler** (`schedulers/global_mode_b/c3_sched_*`) *(this guide)* | **Frozen reference implementation only**; no new development | [`examples/scheduler_baseline`](../examples/scheduler_baseline/README.md) (`C3_SAMPLE_SCHED_LIVE_ACL=ON`), [`examples/bis_player`](../examples/bis_player/README.md) (`mixed_acl_bis_replacement.cmake`), opt-in [`examples/auracast_speaker`](../examples/auracast_speaker/README.md) (`C3_AURACAST_REPLACEMENT_SCHED=ON`) | Swaps **38 scheduler & programmer routes** in the 633-word ROM `r_ip_funcs_p` table, takes over HS/HUS timers, and preserves all **595** stock RF/PHY/AES/HCI words. |

---

## 1. Architecture Overview

![Replacement Scheduler Engine](assets/scheduler_engine.svg)

`c3_sched_*` follows five hard real-time design constraints so Bluetooth ISRs never corrupt Exchange Memory or race task-level teardowns:

1. **Zero heap & zero ISR logging**: Every queue, node table, conflict matrix entry, and callback ledger lives in fixed static storage (`c3_sched_engine.c`, `c3_sched_events.c`, `c3_sched_bridge.c`). ISR paths never allocate or log to UART.
2. **Three separated lifetimes**: Callback execution, arbiter slot ownership, and hardware programmer queue ownership (`r_sch_prog_push`) are tracked independently so frame completion and `sch_arb_remove` can happen in either order without ABA bugs or premature descriptor reuse.
3. **Separate HS & HUS hardware timer owners**: Coarse half-slot alarms (`c3_sched_alarm_native.c`) and fine half-microsecond timers (`c3_sched_timer_native.c`) maintain distinct hardware masks, sleep mirrors, and compare targets, transitioning explicitly from `NATIVE` -> `TRANSFER` -> `COMPONENT`.
4. **Fail-closed uncertainty latching**: Any contradictory programmer queue count, unknown callback outcome, reentry, or timer readback mismatch latches a sticky fault (`fault=1`) and stops new admission/dispatch rather than forcing unsafe storage retirement.
5. **IRAM closure**: All 39 real-time callback/ISR roots in `examples/scheduler_baseline` pass static placement verification across **276 ELF functions (83,134 bytes)** with zero flash instruction fetches inside interrupts.

---

## 2. Separated Lifetimes & Event Dispatch Loop

A classic hazard in RT BLE arbiters is treating an inserted element, an active radio frame, and a cleanup call as one shared boolean. On real silicon, the baseband ISR can finish programming a frame **before or after** the link layer requests `sch_arb_remove()`.

```mermaid
stateDiagram-v2
    [*] --> WAIT: sch_arb_insert() admits non-conflicting element
    WAIT --> DUE: HS / HUS alarm fires or runtime pass evaluates now >= target
    WAIT --> CANCELED: Conflict / preemption removes waiting element -> cancel_cb
    DUE --> ACTIVE: Start callback executes (Callback Lifetime entered)
    ACTIVE --> PROG_QUEUED: 1 approved r_sch_prog_push (0x40001540) + Arbiter Lease held
    PROG_QUEUED --> FRAME_DONE: Baseband finish / frame_return releases Programmer Lease
    ACTIVE --> ARB_RELEASED: sch_arb_remove() releases Arbiter Lease
    PROG_QUEUED --> ARB_RELEASED: sch_arb_remove() can arrive BEFORE finish/frame_return
    FRAME_DONE --> RETIRED: Arbiter Lease also released -> Retired & Safe to Reuse
    ARB_RELEASED --> RETIRED: Programmer Lease also released -> Retired & Safe to Reuse
    CANCELED --> RETIRED: Callback return confirmed
```

Because **Arbiter Lease** and **Programmer Queue Lease** (`c3_sched_program_observe.c` + `c3_sched_program_guard.c`) retire independently, backing memory is never recycled until **both** leases reach idle and `c3_sched_callback_owner` confirms no ISR callback is still unwinding.

---

## 3. Atomic `r_ip_funcs_p` Takeover Transaction

Rather than binary-patching ROM code, `c3_sched_route_handoff` swaps the global RW-BLE indirect dispatch pointer (`r_ip_funcs_p`), replacing only the **38 scheduler & programmer slots** (34 core scheduler routes + 4 programmer prerequisites) while keeping the other **595 ROM/blob function pointers** (RF calibration, PHY, hopping, AES, HCI, LL state machines) byte-for-byte identical.

![Atomic r_ip_funcs_p Takeover Transaction](assets/scheduler_takeover_flow.svg)

### Failure boundaries (`c3_sched_route_handoff.c`)
- **Steps 1–3 (Pre-Store, Abortable)**: If `btdm_power_state_active()` is false, BLE interrupts are pending, programmer queues are non-empty, HS/HUS hardware timers are not disabled, or the 633-word baseline drifts between reads, the installer aborts with **zero** native writes (`C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON` verifies refusal paths directly).
- **Step 4 (`fence rw,rw` → single aligned `sw` → `fence rw,rw`)**: This single store to `r_ip_funcs_p` under `MSTATUS_MIE` exclusion is the irreversible boundary.
- **Steps 5–9 (Post-Store Verification & Teardown)**: Any readback mismatch latches sticky uncertainty and leaves both tables pinned safely. On clean stop, `scheduler_baseline` waits for all leases to drain (`retired=1`, `queue=5/5/0` / idle), restores the original `r_ip_funcs_p` pointer bit-for-bit (`restored_exact=1`), and verifies `post_idle=1`.

---

## 4. Module Map (`components/c3_cis_re/c3_sched_*.c`)

| Subsystem | Key Modules | Responsibility |
| --- | --- | --- |
| **Core Engine & Events** | [`c3_sched_engine.c`](../components/c3_cis_re/c3_sched_engine.c), `c3_sched_events.c`, `c3_sched_bridge.c`, `c3_sched_native_event.c` | Fixed-storage wait/active/deferred queues, priority/conflict rules, and native `sch_arb_elt` layout bridging |
| **Dispatcher & Retry** | [`c3_sched_dispatch.c`](../components/c3_cis_re/c3_sched_dispatch.c), `c3_sched_retry.c`, `c3_sched_kick.c`, `c3_sched_runtime.c`, `c3_sched_runtime_native.c` | Bounded runtime passes, busy repost preservation, wakeup kick classification, and MIE-safe ISR dispatch |
| **Planner & Slicer** | `c3_sched_plan.c`, `c3_sched_plan_entry.c`, `c3_sched_slice.c`, `c3_sched_slice_entry.c`, `c3_sched_acl_capture.c` | Conflict-free interval/offset search (including in-place ACL duration sync) and slice slack computation |
| **Programmer Lifecycle** | [`c3_sched_program_observe.c`](../components/c3_cis_re/c3_sched_program_observe.c), `c3_sched_program_guard.c`, `c3_sched_program_finish.c`, `c3_sched_frame.c` | Tracks FIFO producer/consumer indices across the 1 approved `r_sch_prog_push` (`0x40001540`) call, `frame_return`, and `finish` |
| **Dual Timer Owners** | [`c3_sched_timer_owner.c`](../components/c3_cis_re/c3_sched_timer_owner.c), `c3_sched_alarm.c`, `c3_sched_alarm_native.c`, `c3_sched_timer_native.c`, `c3_sched_timer_readback.c` | Independent HS (half-slot) and HUS (half-µs) hardware timer ownership, sleep mirrors, and transfer-ticket verification |
| **Route Table & Handoff** | [`c3_sched_route_handoff.c`](../components/c3_cis_re/c3_sched_route_handoff.c), `c3_sched_route_bundle.c`, `c3_sched_entry_catalog.c`, `c3_sched_bootstrap_services.c` | 633-word validation, 38-route catalog bundling, MIE-masked atomic `r_ip_funcs_p` swap, and ordered service binding |
| **Reusable Component Owner** | [`c3_sched_owner.c`](../components/c3_cis_re/c3_sched_owner.c), [`c3_sched_owner.h`](../components/c3_cis_re/include/c3_sched_owner.h), [`scheduler_global_defaults.cmake`](../components/c3_cis_re/cmake/scheduler_global_defaults.cmake) | Fixed-DRAM lifecycle wrapper (`prepare`, `install`, `retire`, `capture_idle`), built-in `ACL_PERIPHERAL` / `LE_AUDIO_CONTROL` / `LE_AUDIO_BIS` / `PREFLIGHT_REFUSE` / `CUSTOM` profiles, and opt-in CMake preset |

*(Deep binary provenance for each slot is archived in [`docs/reverse_engineering/scheduler_engine.md`](reverse_engineering/scheduler_engine.md) and [`docs/reverse_engineering/scheduler_route_handoff.md`](reverse_engineering/scheduler_route_handoff.md). For the separate optional 4-channel hardware RMT timing/watchdog/profiling peripheral suite used in mixed-stream experiments, see [`docs/rmt_hardware.md`](rmt_hardware.md).)*

---

## 5. Verified Hardware, Static ELF & Host Receipts

![ESP32-C3 v0.4 Silicon & Static Verification Receipts](assets/scheduler_live_acl_results.svg)

Summary from [`docs/validation.md`](validation.md):

- **Live Mode B Concurrent ExtAdv + ExtScan & iPhone `nRF Connect` Silicon Verification (2026-12-02, ESP32-C3 v0.4, `auracast_speaker`)**:
  - Final `-O2` Mode B image (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`, `auracast_speaker.bin` `0xbeb80` B / `26%` free, `DRAM` `302,835 / 321,296` B / `18,461` B remaining, ELF SHA-256 `30ef39472a398bed2a29ff4bcfdce4821e2d2afb3e79427803bf225e9033c2aa`) passed `tools/check_scheduler_rt_closure.py` across 27 linked RT roots (`direct_code_placement_pass: true`, `174` ELF functions / `42,870` B, `0` flash leaks, `0` `__udivdi3`/`__umoddi3`).
  - **Live iPhone interop**: Verified BLE 5.0 Extended Advertising discovery & connect, LE Secure Connections pairing & NVS bond (`Encryption change status=0`), BIS-friendly ACL interval (`160..240` slots), encrypted VCS volume read/write (`2B7D` / `2B7E` -> `vol=192 -> 128` persisted across reboot), and ~5 min concurrent `ACL + ExtScan` (`con=567`, `scan=5554`, `fault=0`).
  - **Sustained 30 s `-O2` live boot + concurrent `ExtAdv` + `ExtScan`**: On C3 rev `v0.4` (`BT MAC: 3c:84:27:ad:29:9a`, controller `[51d9dfd]`): `LE Audio extended advertising started (ESP32-C3 Auracast)`, `adv=2/0 -> 244/0`, `scan=0 -> 344`, `bis_state=1`, persisted `vol=128`, `fault=0` through `29,508 ms`, **zero `BLE_ERR`**, zero panics/traps/IWDT (after fixing cancel-callback reentrant retry, eliminating `O(N^3)` validation, adding aligned word `copy()` in `c3_sched_program_guard.c`, and applying `-O2` across all 39 hot RT/ISR files).
- **Live ACL + GATT Silicon Takeover (2026-11-24, ESP32-C3 v0.4 + Mac `bleak` central)**:
  - Passed two full BLE connections (`connects=2`, `disconnects=2`), `31` GATT reads, `30` GATT writes, and `1` live connection parameter update (`itvl=9 -> 36`, `upd_status=0`) under component scheduling.
  - `adv_inserts=32`, `con_inserts=261`, `removes=295`, `pushes=293`, `starts=293`, `finish_completed=293`, `frame_returns=293`, `slice_completed=18`, `plan_completed=7`, `runtime_passes=586`.
  - Clean retirement & exact restoration: `fault=0`, `retired=1`, `can_disable=1`, `restored_exact=1`, `owners=1:3/1:3`, `post_idle=1`, `step=9/9`, `stack_hwm=1384`, zero panics/traps/IWDT timeouts.
- **Live No-Radio Silicon Takeover (2026-11-21, ESP32-C3 v0.4)**:
  - `pass=1`, `installed=1`, `cb_calls=1`, `cb_in_isr=1`, `delta_hs=2`, `engine_alarms=1`, `runtime_passes=1`, `fault=0`, `retired=1`, `restored_exact=1`, `post_idle=1`, `step=9/9`, `stack_hwm=1440`.
- **Static ELF Audits**:
  - [`tools/audit_scheduler_direct_calls.py`](../tools/audit_scheduler_direct_calls.py) (`--require-no-app-transfers --allow-rom-publisher`): **PASS** (`0` unapproved app direct transfers, `1` approved `push -> 0x40001540 r_sch_prog_push`, `39` ROM transfers, `rom_ip_0x860_loads: []`).
  - [`tools/check_scheduler_rt_closure.py`](../tools/check_scheduler_rt_closure.py): **PASS** across **39 RT roots**, **276 ELF functions (83,134 bytes)**, zero flash code placement failures, zero `udivdi3`/`umoddi3` calls.
- **Host ASan / UBSan Test Suites (`tools/check_receiver_host.py`)**:
  - **420,000** differential conflict/priority cases, **40,000** compact dispatch transactions, **10,000** insertion + **10,000** retry invariants, **65,536** kick byte pairs, and **6** in-place ACL duration sync fixtures — all PASS.

---

## 6. Building & Running `examples/scheduler_baseline`

`examples/scheduler_baseline` uses [`c3_sched_owner`](../components/c3_cis_re/include/c3_sched_owner.h) (`C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL`, `C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL`, `C3_SCHED_OWNER_PROFILE_CUSTOM`, or `C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE`), while [`examples/bis_player`](../examples/bis_player/README.md) (`mixed_sched_activator.c`) uses `C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS` with controller-RX finish observer hooks. Both require controller modem sleep disabled (`sdkconfig.defaults` + `sdkconfig.defaults.exclusion`). Always pass a per-variant `-DSDKCONFIG=/tmp/...` so reused defaults (such as `CONFIG_BT_NIMBLE_EXT_SCAN=y` in `sdkconfig.defaults.le_audio_ctrl`) do not leak across builds. Components using `c3_cis_re` directly can include [`components/c3_cis_re/cmake/scheduler_global_defaults.cmake`](../components/c3_cis_re/cmake/scheduler_global_defaults.cmake) to enable the `c3_sched_*` flags cleanly. With the pinned ESP-IDF v6.1 environment sourced:

```sh
# 1. Installer preflight & pre-store refusal verification
idf.py -C examples/scheduler_baseline -B /tmp/c3-sched-preflight \
  -DSDKCONFIG=/tmp/c3-sched-preflight.sdkconfig \
  -DIDF_TARGET=esp32c3 -DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON build

# 2. Live no-radio HS timer & atomic route-table takeover
idf.py -C examples/scheduler_baseline -B /tmp/c3-sched-noradio \
  -DSDKCONFIG=/tmp/c3-sched-noradio.sdkconfig \
  -DIDF_TARGET=esp32c3 -DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_NO_RADIO=ON build

# 3. Full live BLE Advertising + Peripheral ACL + GATT takeover
idf.py -C examples/scheduler_baseline -B /tmp/c3-sched-acl \
  -DSDKCONFIG=/tmp/c3-sched-acl.sdkconfig \
  -DIDF_TARGET=esp32c3 -DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_ACL=ON build

# 4. LE Audio Control Producers (ExtAdv primary/aux + ExtScan + PA Sync + Peripheral ACL)
idf.py -C examples/scheduler_baseline -B /tmp/c3-sched-le-audio-ctrl \
  -DSDKCONFIG=/tmp/c3-sched-le-audio-ctrl.sdkconfig \
  -DIDF_TARGET=esp32c3 -DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL=ON build
```

---

## 7. Current Scope vs. Next Steps (ACL + BIS Integration)

| Capability | Verified Today | Remaining Work Before Enabling by Default |
| --- | --- | --- |
| **Table handoff & exact teardown** | Yes — 9-step atomic `r_ip_funcs_p` transaction verified on C3 v0.4 silicon | Add modem-sleep / wake handover hooks (`CONFIG_BT_CTRL_MODEM_SLEEP=n` currently required) |
| **Advertising, ACL & GATT** | Yes — 2 sessions, 31 GATT reads, 30 writes, param updates, 0 faults | Qualify multi-link / scan+ACL stress scenarios and close remaining indirect call-site checks |
| **ExtAdv (Primary + Aux), ExtScan & PA Sync (`LE_AUDIO_CONTROL`)** | Built, host-tested (`check_receiver_host.py`), and audited for direct calls + IRAM closure on C3 ELF (`c3_scheduler_baseline.elf`); scan/deadline arbitration fixed in `c3_sched_insert_service.c` | Run live ESP32-C3 v0.4 silicon soak (`C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL=ON`) alongside an active PA source and central |
| **Concurrent ACL + BIS Audio (`LE_AUDIO_BIS`)** | `C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS` powers [`examples/bis_player`](../examples/bis_player/README.md) (`mixed_sched_activator.c`, `c3_bis_player.bin` `0xb5530` B / `29%` app free, `304,047 / 321,296` B DRAM / `17,249` B free) and opt-in Mode B in [`examples/auracast_speaker`](../examples/auracast_speaker/README.md) (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`, `0xbeb80` B / `26%` app free, `302,835 / 321,296` B DRAM / `18,461` B free, ELF SHA-256 `30ef39472a398bed2a29ff4bcfdce4821e2d2afb3e79427803bf225e9033c2aa`, RT IRAM closure `174` ELF functions / `42,870` B, `0` flash leaks); **live iPhone Mode B ACL + SC pairing + VCS GATT + concurrent `ACL + ExtScan` & 30 s `-O2` ExtAdv+ExtScan soak PASS** (`adv=244/0`, `scan=344`, `fault=0`, zero `BLE_ERR`) | Live phone BASS `Add Source` + physical ESP32-C3 v0.4 live RF PA Sync + BIS playback on `bis_player` and `auracast_speaker` Mode B against an nRF5340 Auracast transmitter |
