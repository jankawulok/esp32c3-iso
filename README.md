<p align="center">
  <img src="docs/assets/hero_banner.svg" alt="ESP32-C3 BLE ISO &amp; Auracast" width="100%"/>
</p>

<p align="center">
  <strong>BLE 5.2 Isochronous Channels (BIS / CIS), LE Audio GATT Services &amp; Auracast Broadcast Sink for ESP32-C3</strong><br/>
  Built as a reusable ESP-IDF component (<a href="components/c3_cis_re"><code>components/c3_cis_re</code></a>) pinned to ESP-IDF v6.1 (<code>fff9895c</code>), ESP32-C3 rev 0.3+/0.4, controller <code>51d9dfd</code>.
</p>

---

## Why This Project Exists

The **ESP32-C3** ROM and prebuilt controller binary ship Bluetooth 5.0 LE without Espressif's stock HCI Isochronous (`CONFIG_BT_ISO`) / LE Audio (`CONFIG_BT_AUDIO`) controller support. As a result, standard ESP-IDF Auracast and BAP examples normally refuse to run on ESP32-C3.

This repository bridges that gap in [`components/c3_cis_re`](components/c3_cis_re):
- Implements **21 of 21 functions** in Espressif's official [`esp_ble_iso_common_api.h`](#official-iso-header-coverage) alongside **52 official `esp_ble_audio_*` APIs** and a reusable **NimBLE LE Audio GATT peripheral** (`CAS`, `TMAS`, `PACS`, 2-slot `BASS`, `VCS`, `DIS`).
- Extends the stock ESP32-C3 RW-BLE controller, scheduler, and Exchange Memory descriptors to receive live unencrypted Auracast BIS audio (16 / 24 / 32 / 48 kHz LC3 -> I2S PCM) while preserving stock RF calibration, PHY, hopping, and NimBLE bonding/GATT.
- Includes both hardware-verified C3 firmware examples and a zero-hardware virtual test suite powered by **`esp-emu --ble-hci` + Google Bumble**.

---

## Architecture & How It Works

![System Architecture](docs/assets/stack_architecture.svg)

### Two-Layer Controller Extension Design

Rather than rewriting the entire Bluetooth controller or RF calibration stack, `c3_cis_re` separates clean host/API contracts from two controller-extension modes:

1. **Flat Real-Time Scheduler (`schedulers/rt_flat/c3_rt_sched.c` — default & sole active concurrent scheduler)**:
   - Default in [`auracast_speaker`](examples/auracast_speaker/README.md) (`C3_AURACAST_REPLACEMENT_SCHED=ON`) and [`bis_player`](examples/bis_player/README.md) (V1 `stock_overlay/` and `C3_SCHED_V3` ifdefs have been removed).
   - Replaces only the arbiter/programmer routes while reusing stock RF/PHY/AES and hardware timers, allowing concurrent phone ACL/GATT alongside 1/2-BIS audio.
2. **ACL-idle Official-API Overlay (`-DC3_AURACAST_REPLACEMENT_SCHED=OFF`, [`iso_receiver`](examples/iso_receiver/README.md)) & Frozen V2 Reference (`schedulers/global_mode_b`)**:
   - `-DC3_AURACAST_REPLACEMENT_SCHED=OFF` remains available in `auracast_speaker` for ACL-idle official-API builds and `esp-emu` (`tools/test_auracast_emu.py`).
   - `schedulers/global_mode_b` (`c3_sched_*`) is retained untouched as a **frozen reference implementation only** (`examples/scheduler_baseline` continues to build it).

See [Architecture Deep-Dive](docs/architecture.md), [**Replacement Scheduler (`c3_sched_*`)**](docs/scheduler.md), and [Stock-Arbiter BIS Overlay](docs/scheduler_explained.md) for module-by-module details and diagrams.

### 10 ms Over-the-Air BIS Pipeline

![10 ms ISO Interval Timeline](docs/assets/radio_timing_10ms.svg)

Each 10 ms BIG event schedules three physical subevent copies per BIS (`C1`, `C2`, `C3`) plus a `BIG Control` slot inside a bounded 9 ms window. CRC-qualified payloads are copied once into fixed pools, ordered/deduplicated across retransmissions by `c3_bis_sdu_task`, decoded by `esp_audio_codec` LC3 (or forwarded raw via `esp_ble_iso_chan_ops_t.recv`), scaled by VCS volume/mute, and pushed to I2S DMA.

### Auracast Speaker Phone -> BASS -> BIS Lifecycle

```mermaid
sequenceDiagram
    participant Phone as LE Audio Phone (Android / Bumble)
    participant Periph as c3_le_audio_peripheral (NimBLE)
    participant GATT as LE Audio GATT (PACS/BASS/VCS)
    participant Owner as c3_native_receiver_owner (ISO/BIS)
    participant Out as LC3 Decoder + I2S DAC

    Periph->>Phone: Extended Adv ("ESP32-C3 Auracast", 0x0841, CAS/BASS/PACS/VCS/TMAS)
    Phone->>Periph: ACL Connect + LE SC Just-Works Pairing (bonded in NVS)
    Phone->>GATT: Read DIS / TMAS (BMR) / PACS (LC3 16/24/32/48 kHz, FL|FR)
    Phone->>GATT: Write VCS Control Point (Volume / Mute) -> Saved to NVS
    Phone->>GATT: Write BASS Add Source (Broadcast_ID, BIS_Sync mask, Metadata)
    GATT-->>Phone: Notify BASS Receive State (src_id, echoed metadata)
    Note over Periph,Owner: Default (rt_flat): keep phone ACL + GATT active alongside BIS<br/>(-DC3_AURACAST_REPLACEMENT_SCHED=OFF: 300 ms grace delay, then stop ACL & ExtAdv)
    Owner->>Owner: Scan Ext/Periodic Adv -> Parse BASE + BIGInfo -> BIG Sync
    Owner->>Out: Decode 10 ms LC3 frames (+ PLC & VCS volume scaling) -> I2S PCM
    Note over Owner,Periph: On broadcast stop/loss -> retire radio cleanly -> resume ExtAdv
```

---

## Examples Overview

| Example | Purpose | Audio / I2S | LE Audio GATT (Phone) | Verification Level |
| --- | --- | --- | --- | --- |
| [**`examples/auracast_speaker`**](examples/auracast_speaker/README.md) | Clean, modular Android-connectable Auracast speaker using promoted `c3_cis_re` GATT modules; defaults to `rt_flat` concurrent 2-BIS stereo + live phone ACL/GATT | Default concurrent 2-BIS stereo, ACL-idle mono/dual (`-DC3_AURACAST_REPLACEMENT_SCHED=OFF`), or payload-only fallback | `DIS`, `CAS`, `TMAS`, `PACS`, 2-slot `BASS`, `VCS` (NVS volume) | Live C3 v0.4 + iPhone `nRF Connect` verified (ExtAdv, SC, VCS, concurrent 2-BIS stereo); `esp-emu --ble-hci` + Bumble verified with `-DC3_AURACAST_REPLACEMENT_SCHED=OFF`; Android BASS UI pending |
| [**`examples/iso_receiver`**](examples/iso_receiver/README.md) | Minimal official `esp_ble_iso_common_api.h` encoded SDU receiver + optional `-DC3_ISO_RECEIVER_BAP_STREAMS=ON` frontend | No codec / no I2S (raw SDUs + stats) | None (autonomous BIS scan) | Built in default/dual/BAP modes; **bounded 30 s 2-BIS silicon check** passed on BAP frontend |
| [**`examples/bis_player`**](examples/bis_player/README.md) | Bench player & RF/coexistence diagnostic harness; defaults to `rt_flat` (`c3_rt_sched`), with `-DC3_BIS_PLAYER_CONTINUOUS=ON`, BLE UART console, and on-chip I²S/GDMA diagnostics | Mono / 2-BIS stereo LC3 + I2S | Concurrent BLE console / diagnostic ACL coex | **Silicon verified** (`99.73%` clean across 4 macOS BLE connects; brief handshake PLCs still under investigation) |
| [**`examples/scheduler_baseline`**](examples/scheduler_baseline/README.md) | Frozen V2 reference (`schedulers/global_mode_b`) route-table snapshot, alarm probe, and `r_ip_funcs_p` replacement scheduler takeover test | None | Live ACL + GATT during takeover | **Silicon verified** on ESP32-C3 v0.4 (no-radio & live ACL+GATT takeover; frozen reference only) |

---

## Quick Start

### 1. Build the Auracast Speaker (`examples/auracast_speaker`)

Activate the pinned ESP-IDF v6.1 environment first (and optionally set `C3_CIS_RE_ADF_LIBS_PATH` if `esp_audio_codec` is not adjacent to `IDF_PATH`):

```sh
source /path/to/esp-idf-v6.1/export.sh

# Default: concurrent rt_flat (c3_rt_sched) 2-BIS stereo + live phone ACL/GATT
# (auto-detects esp_audio_codec; falls back to payload-only if absent)
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 build
idf.py -C examples/auracast_speaker -p /dev/your-c3 flash monitor

# ACL-idle mono (official-API overlay, releases phone ACL before BIS)
idf.py -C examples/auracast_speaker -B /tmp/c3_mono -DIDF_TARGET=esp32c3 \
  -DC3_AURACAST_REPLACEMENT_SCHED=OFF build

# ACL-idle two-BIS stereo (FL/FR with 3-copy recovery and runtime 1-BIS fallback)
idf.py -C examples/auracast_speaker -B /tmp/c3_dual -DIDF_TARGET=esp32c3 \
  -DC3_AURACAST_REPLACEMENT_SCHED=OFF -DC3_AURACAST_TWO_BIS=ON build

# Encoded SDUs only (no esp_audio_codec / I2S needed)
idf.py -C examples/auracast_speaker -B /tmp/c3_payload -DIDF_TARGET=esp32c3 \
  -DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON build
```

Default DAC pinout (configurable for your board): `WS = GPIO1`, `BCLK = GPIO2`, `DATA = GPIO3`, `Gain = GPIO4`.

### 2. Test Without Hardware (`esp-emu` + Bumble Virtual Phone)

You can boot and test the real ESP32-C3 RISC-V firmware (Extended Advertising, SC pairing, `DIS`/`CAS`/`TMAS`/`PACS`/`BASS`/`VCS`, ATT MTU 256 notifications, and BASS BIS handoff) on macOS/Linux without an ESP32-C3 board using [espressif/esp-emulator](https://github.com/espressif/esp-emulator):

```sh
# -DC3_AURACAST_REPLACEMENT_SCHED=OFF is required for esp-emu (VHCI only)
idf.py -C examples/auracast_speaker -B /tmp/c3_auracast_emu -DIDF_TARGET=esp32c3 \
  -DC3_AURACAST_REPLACEMENT_SCHED=OFF build merge-bin

python3.12 -m venv /tmp/c3_bumble_venv && /tmp/c3_bumble_venv/bin/pip install bumble
/tmp/c3_bumble_venv/bin/python tools/test_auracast_emu.py \
  --firmware /tmp/c3_auracast_emu/merged-binary.bin \
  --elf /tmp/c3_auracast_emu/auracast_speaker.elf
```

*(Note: `esp-emu` intercepts Bluetooth at the 7 VHCI controller functions, so it verifies NimBLE, GATT, NVS, FreeRTOS, and LC3/I2S, whereas custom RW-BLE baseband BIS capture still requires real ESP32-C3 hardware.)*

---

## Current Capabilities & Honest Limitations

| Area | Works Today | Current Constraint / Pending Qualification |
| --- | --- | --- |
| **Broadcast Audio (RF)** | Unencrypted, unframed 2M/10 ms BIS (`BN=1, PTO=0, NSE=IRC=3`); **16 kHz (40 B)**, **24 kHz (60 B)**, **32 kHz (80 B)**, **48 kHz (100/120/155 B)**; packed 1-BIS stereo & paired 2-BIS `FL`/`FR` | Live encrypted (`bcode`) RF decryption is host-tested in `c3_native_concurrent_bis` only (`c3_native_iso_validate_big_sync` rejects `encryption=1` on live handoff); framed PDUs & `num_bis > 2` unsupported |
| **Phone Control (LE Audio GATT)** | SC Just-Works bonding (`NVS_PERSIST`), Extended Adv, `DIS`, `CAS`, `TMAS`, `PACS`, 2-slot `BASS` (with metadata echo & dynamic `bis_sync_req` selection), `VCS` (with NVS volume persistence); default `rt_flat` keeps ACL+GATT active alongside 2-BIS playback (live iPhone `nRF Connect` verified on C3 v0.4) | `-DC3_AURACAST_REPLACEMENT_SCHED=OFF` retains the 300 ms ACL-idle handoff (also required for `esp-emu --ble-hci`); `c3_le_audio_ascs` is host-tested standalone and not yet mounted in NimBLE GATT; live Android BASS UI interop pending |
| **ACL + BIS Coexistence** | `rt_flat` (`c3_rt_sched.c`) is the default & sole active concurrent scheduler in `auracast_speaker` and `bis_player` (V1 removed; V2 `global_mode_b` retained as frozen reference only); verified live on C3 v0.4 with iPhone `nRF Connect` (`2-BIS` stereo) and macOS BLE console (`99.73%` clean across 4 connects) | Brief single-frame connect-handshake PLCs (during `itvl=9` RX bursts) are reduced but not completely eliminated yet; occasional RF-fade PLCs remain in steady state |
| **CIS / Broadcaster** | Full host/API coverage (`esp_ble_iso_cig_*`, `esp_ble_iso_server_*`, `esp_ble_iso_big_create`, TX SDUs) + `c3_le_audio_ascs`. Default-OFF BIS Broadcaster RF foundation (`C3_CIS_RE_BIS_BROADCASTER_RF`) using `FORMAT=28` timed `RFTEST_ABORT` single-shot TX (`CS+68 == 1 && RFTESTTXSTAT == 1`) + `IP+0x798` `BIGInfo` ACAD hook passed **Phase 1 Gates #1–#5 on-chip on ESP32-C3 v0.4** | Over-the-air Gates #2/#3/#5 capture & C3-to-C3 broadcast soak await a 2nd BLE 5.2+ receiver/sniffer; CIS RF ACK remains pending |

---

## Official ISO header coverage

**21 of 21 functions are functional (100%)** at the API/host boundary within the admitted BIS receiver, BIG broadcaster, CIS peripheral server, and CIG central subsets. All 21 symbols from the pinned ESP-IDF `esp_ble_iso_common_api.h` are defined. This percentage counts functions; on-air RF qualification remains limited to the verified BIS receiver profiles (CIS peripheral/central and BIG broadcaster are host-tested at the API boundary), and does not measure Bluetooth qualification or interoperability.

### Functional receiver subset

| Official function | Supported scope |
| --- | --- |
| `esp_ble_iso_common_init` | Component receiver initialization |
| `esp_ble_iso_data_parse` | ISO LTV data parsing |
| `esp_ble_iso_big_register_cb` | BIG lifecycle callback registration |
| `esp_ble_iso_big_ext_adv_add` | BIG broadcaster extended advertising handle registration (host/API boundary) |
| `esp_ble_iso_big_ext_adv_delete` | BIG broadcaster extended advertising handle removal while idle (host/API boundary) |
| `esp_ble_iso_big_create` | BIG broadcaster creation for 1–2 TX BISes (host/API boundary) |
| `esp_ble_iso_big_sync` | One selected BIS or the admitted experimental BIS1/BIS2 pair |
| `esp_ble_iso_big_terminate` | BIG receiver or broadcaster termination |
| `esp_ble_iso_cig_create` | CIG central creation for 1–2 CIS channels (host/API boundary) |
| `esp_ble_iso_cig_reconfigure` | CIG central reconfiguration while disconnected (host/API boundary) |
| `esp_ble_iso_cig_terminate` | CIG central termination and data-path cleanup while idle (host/API boundary) |
| `esp_ble_iso_chan_connect` | CIG central CIS connection initiation (host/API boundary) |
| `esp_ble_iso_chan_get_info` | Admitted BIS receiver, BIG broadcaster, CIS peripheral, and CIG central info |
| `esp_ble_iso_setup_data_path` | Receive output and CIS/broadcaster input path: HCI, transparent coding |
| `esp_ble_iso_remove_data_path` | Data-path removal (including Core Spec §7.7.5 Central path removal after disconnect) |
| `esp_ble_iso_server_register` | CIS peripheral server registration (host lifecycle; RF ACK check pending) |
| `esp_ble_iso_server_unregister` | CIS peripheral server unregistration while idle |
| `esp_ble_iso_chan_disconnect` | CIS peripheral/central disconnection and pending central connect cancellation |
| `esp_ble_iso_chan_send` | Queued CIS and BIG broadcaster TX SDU submission on fixed input ring |
| `esp_ble_iso_chan_send_ts` | Timestamped CIS and BIG broadcaster TX SDU submission on fixed input ring |
| `esp_ble_iso_chan_get_tx_sync` | Latest completed CIS or BIG broadcaster TX anchor/offset/sequence query |

### Defined but unsupported

None — all 21 official functions from the pinned `esp_ble_iso_common_api.h` header are implemented at the host/API boundary; on-air RF qualification remains limited to the verified BIS receiver profiles.

### Optional component diagnostics

`c3_native_receiver_get_rx_stats` (`c3_native_receiver_stats.h`) is a component extension reporting per-channel valid/lost SDUs, later-copy recovery, sequence rejections, callback counts/bytes, and latest ISO metadata from the owner task. Query semantics and ownership rules are documented in [API & Integration](docs/integration.md#optional-receive-statistics).

---

## Official `esp_ble_audio_*` & Reusable LE Audio GATT Coverage

| Module / CMake Option | Symbols / Scope | Verification |
| --- | --- | --- |
| **`C3_CIS_RE_BAP_RX_CONTRACT=ON`** | **52 official `esp_ble_audio_*` functions**: 14 `esp_ble_audio_bap_base_*` + 6 BAP stream/adv TX (`cb_register`, `send`, `send_ts`, `get_tx_sync`, `broadcast_adv_add/delete`) + 7 `esp_ble_audio_bap_scan_delegator_*` + 12 `esp_ble_audio_vcp_vol_rend_*` + 10 `esp_ble_audio_pacs_*` + 3 `esp_ble_audio_tmap_*`, plus BAP stream binding & sink state | Compiled into `c3_cis_re`; exercised by [`tools/check_receiver_host.py`](tools/check_receiver_host.py) (`bap_base_api`, `bap_stream_binding`, `bap_stream_tx_api`, `bap_scan_delegator_api`, `vcp_pacs_tmap_api`) & `iso_receiver` BAP build |
| **`C3_CIS_RE_LE_AUDIO_GATT=ON`** | Reusable NimBLE GAP peripheral + GATT server (`c3_le_audio_peripheral.c`, `c3_le_audio_gatt.c`, `c3_le_audio_gatt_core.c`, `c3_le_audio_ascs.c`) | Built into `auracast_speaker`; **verified end-to-end in `esp-emu --ble-hci` + Bumble** + host unit tests (`auracast_gatt_core`, `le_audio_ascs`) |

---

## Verification & Automated Gates

| Script | What It Verifies | Command |
| --- | --- | --- |
| [`tools/check_iso_api.py`](tools/check_iso_api.py) | Verifies all 21 official `esp_ble_iso_common_api.h` declarations vs component definitions and README table | `python3 tools/check_iso_api.py --idf "$IDF_PATH"` |
| [`tools/check_receiver_host.py`](tools/check_receiver_host.py) | Compiles & runs host C/Python test suites (BASE, profile, SDU queue, scheduler engine, BAP, Scan Delegator, VCP/PACS/TMAP, ASCS, GATT core, speaker control) | `IDF_PATH=/path/to/idf python3 tools/check_receiver_host.py` |
| [`tools/check_examples_build.py`](tools/check_examples_build.py) | Cleanly builds 8 ESP32-C3 target configs (`auracast_speaker` default/mono/dual/payload, `bis_player` default/continuous, `iso_receiver` default/BAP) into `/tmp` | `python3 tools/check_examples_build.py` |
| [`tools/audit_scheduler_direct_calls.py`](tools/audit_scheduler_direct_calls.py) & [`tools/check_scheduler_rt_closure.py`](tools/check_scheduler_rt_closure.py) | Audits built ELFs for unapproved direct scheduler transfers and IRAM/DRAM placement closure (zero flash leaks) | See `docs/validation.md` for exact invocations |
| [`tools/test_auracast_emu.py`](tools/test_auracast_emu.py) | Boots `auracast_speaker` (`-DC3_AURACAST_REPLACEMENT_SCHED=OFF`) in `esp-emu --ble-hci` and verifies ExtAdv, SC pairing, DIS/CAS/TMAS/PACS/VCS/BASS via Bumble | `python tools/test_auracast_emu.py --firmware ... --elf ...` |

*No UART logs, captures, vendor codec blobs, or build products belong in commits. See [NOTICE.md](NOTICE.md).*

---

## Documentation Index

- [**Documentation Map (`docs/README.md`)**](docs/README.md) — Categorized index of guides, validation receipts, and reverse-engineering records
- [**Architecture Deep-Dive (`docs/architecture.md`)**](docs/architecture.md) — State machines, owner/stream contracts, and Stock Overlay vs Replacement Scheduler
- [**Scheduler Architecture (`docs/scheduler.md`)**](docs/scheduler.md) — Active default `rt_flat` (`c3_rt_sched.c`) vs frozen V2 reference `global_mode_b` (`c3_sched_*`) and live C3 silicon results
- [**Stock-Arbiter BIS Overlay (`docs/scheduler_explained.md`)**](docs/scheduler_explained.md) — Plain-language walk-through of the ACL-idle BIS overlay vs native arbiter
- [**API & Integration (`docs/integration.md`)**](docs/integration.md) — CMake flags, `esp_ble_iso_*` / `esp_ble_audio_*` usage, and coexistence profiles
- [**Speaker Discovery & GATT (`docs/speaker_discovery.md`)**](docs/speaker_discovery.md) — Phone discovery, BASS/VCS/PACS status, and ACL handoff behavior
- [**Status (`docs/status.md`)**](docs/status.md) & [**Validation Log (`docs/validation.md`)**](docs/validation.md) — Chronological hardware receipts and open gates
- [**Reverse-Engineering Notes (`docs/reverse_engineering/`)**](docs/reverse_engineering/) — RW-BLE Exchange Memory, ROM hooks, and coexistence proofs:
  - [Controller RE Handbook (`c3_ble_controller_handbook.md`)](docs/reverse_engineering/c3_ble_controller_handbook.md)
  - [BIS TX & PerAdv `BIGInfo` RE (`bis_tx_and_per_adv_re.md`)](docs/reverse_engineering/bis_tx_and_per_adv_re.md)
  - [CEVA RW-BLE Cross-Reference (`ceva_rwble_cross_reference.md`)](docs/reverse_engineering/ceva_rwble_cross_reference.md)
