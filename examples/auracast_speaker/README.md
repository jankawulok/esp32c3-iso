# ESP32-C3 Auracast Broadcast Sink Speaker Example

Modular reference speaker application built on `components/c3_cis_re` and ESP-IDF's `esp_ble_iso_common_api.h`, using the reusable `C3_CIS_RE_LE_AUDIO_GATT` component module so an Android phone or other LE Audio Broadcast Assistant can pair, inspect capabilities, control persisted volume, and delegate Auracast broadcasts.

## Architecture

| File / Module | Responsibility |
| --- | --- |
| [main.c](main/main.c) | NVS volume load/save, NimBLE host bring-up, Mode A (`c3_native_receiver_owner` + `esp_ble_iso_*`) or Mode B (`speaker_sched`) selection |
| [speaker_control.c](main/speaker_control.c) | Pure-C ACL/BASS/BIGInfo coordination state machine (grace timer, idle auto-scan, `bis_sync_req` resolution, encrypted `Broadcast_Code` gating, concurrent Mode B flag) |
| [speaker_sched.c](main/speaker_sched.c) | Opt-in Mode B (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`) `c3_sched_owner` lifecycle installer (`C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS`), multi-session BIS controller worker, and task-context AES-CCM decryption |
| [speaker_stream_pair.c](main/speaker_stream_pair.c) | Pure-C 1-BIS (mono/BIS2/packed stereo) and 2-BIS stereo pairing window (39-bit counter wrap + 16 ms deadline PLC) |
| [audio_output.c](main/audio_output.c) | Static LC3 mono/stereo decode, VCS volume/mute PCM scaling, and I2S output via `c3_bis_pcm_output` (or payload-only fallback) |
| `c3_cis_re/c3_le_audio_peripheral.c` | Reusable NimBLE GAP peripheral, SC Just-Works bonding (`NVS_PERSIST`), Extended Advertising (`CAS`, `BASS`, `PACS`, `VCS`, `TMAS`, Appearance `0x0841`) |
| `c3_cis_re/c3_le_audio_gatt.c` | Reusable NimBLE GATT server for `DIS`, `CAS`, `TMAS`, `PACS`, 2-slot `BASS` (with subgroup metadata echo), and `VCS` |
| `c3_cis_re/c3_le_audio_gatt_core.c` | Host-tested pure-C VCS, 2-slot BASS, PACS, and TMAS protocol engine |

## GATT, Audio Profile & Adaptive Format Detection

- **Bonding & NVS**: LE Secure Connections (`sm_sc=1`, `sm_bonding=1`, `NoInputNoOutput`) in NVS (`MAX_BONDS=4`, `MAX_CCCDS=32`); VCS volume & mute state persist in NVS namespace `"auracast"`.
- **Services**:
  - **DIS (`0x180A`)**: Manufacturer (`Espressif`), Model (`ESP32-C3 Auracast`), Firmware (`c3_cis_re`).
  - **CAS (`0x1853`)** & **TMAS (`0x1855`)**: Role = Broadcast Media Receiver (`0x0020`).
  - **PACS (`0x1850`)**: Sink PAC LC3 **16 / 24 / 32 / 48 kHz**, 10 ms, 1–2 ch, 40–155 octets (`FL | FR`), Available/Supported contexts = Unspecified \| Conversational \| Media.
  - **BASS (`0x184F`)**: 2 Broadcast Receive State characteristics (`0x2BC8`) with subgroup metadata echo & `Bad_Code` reporting, forwarding requested `bis_sync_req` bitmasks (e.g., BIS 1, BIS 2, or paired BIS 1+2).
  - **VCS (`0x1844`)**: Volume Control Point (`0x2B7E`), Volume State (`0x2B7D`), and Volume Flags (`0x2B7F`, Notify enabled).
- **Dynamic reception**:
  - Automatically detects **16/24/32/48 kHz** sample rate, bitrate (`frame_bytes`), and packed 1-BIS mono vs stereo from BASE + BIGInfo.
  - Dual-BIS builds (`-DC3_AURACAST_TWO_BIS=ON`) fall back cleanly to 1-BIS broadcasts at runtime when no second BIS is selected/present.
  - Encrypted broadcasts without a `Broadcast_Code` transition the BASS slot to `BCODE_REQ` so the controller phone can prompt for the passphrase.

## Build Options

Default build (auto-detects `esp_audio_codec` next to `IDF_PATH`, falling back to `C3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON`):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 build
```

Two-BIS stereo (`FL`/`FR` with runtime 1-BIS fallback, Mode A `acl_idle` handoff):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_AURACAST_TWO_BIS=ON build
```

Mode B — Opt-in replacement global scheduler (`c3_sched_owner` `LE_AUDIO_BIS` profile) for concurrent phone ACL/GATT + multi-session dynamic 1-BIS/2-BIS and encrypted (`Broadcast_Code`) Auracast reception (automatically enables `-DC3_AURACAST_TWO_BIS=ON` and uses `sdkconfig.sched.defaults`):

```sh
idf.py -C examples/auracast_speaker -B /tmp/c3-auracast-sched \
  -DSDKCONFIG=/tmp/c3-auracast-sched.sdkconfig -DIDF_TARGET=esp32c3 \
  -DC3_AURACAST_REPLACEMENT_SCHED=ON build
```

*(Mode B current scope: supports concurrent ExtAdv + phone ACL/GATT alongside dynamic 1-BIS/2-BIS 10 ms / 2M unencrypted or encrypted (`Broadcast_Code` with task-context AES-CCM, `BCODE_REQ`, and `Bad_Code`) streams with fail-closed multi-session reset (`c3_acl_controller_stream_reset_for_next()`); requires controller modem sleep disabled (`CONFIG_BT_CTRL_MODEM_SLEEP=n`) and requests a BIS-friendly ACL interval (`160..240` slots) without disconnecting the phone.)*

Explicit payload-only build:

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON build
```

## Verification Status

- **Host unit tests** (`auracast_gatt_core`, `auracast_speaker_control` including multi-session BASS switching and `test_concurrent_acl_bis_mode()`, `auracast_speaker_mode_b` covering 1-BIS/2-BIS pairing, 39-bit wrap/deadline PLC, multi-session resets, and TinyCrypt AES-CCM decryption/Bad_Code check, `le_audio_ascs`, `bap_scan_delegator_api`, `vcp_pacs_tmap_api`, `base`, `bis_profile`): PASS on host (`tools/check_receiver_host.py`).
- **ESP-IDF `esp32c3` builds**: Mode A (mono LC3+I2S, dual-BIS, payload-only) and Mode B (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`, `0xbd930` B / `26%` app partition free, `298,499 / 321,296` B DRAM / `22,797` B free, ELF SHA-256 `be777c5973aafa35560c6845bcd0150e93198c41c8f2d9f2a067c2c2e546790e`; `check_scheduler_rt_closure.py` PASS across 27 RT roots / `160` ELF functions / `37,422` B, zero flash leaks, zero `__udivdi3`/`__umoddi3`) verified via `tools/check_examples_build.py` (`6/6` PASS).
- **`esp-emu --ble-hci` + Google Bumble virtual phone**: Full end-to-end LE Audio verification PASS (`tools/test_auracast_emu.py` — Extended Advertising scan, SC Just-Works pairing, ATT MTU 256, `DIS`/`CAS`/`TMAS`/`PACS` reads, `VCS` control/notifications, and `BASS Add Source` metadata echo + ACL handoff to BIS start).
- **ESP32-C3 v0.4 live silicon & remaining RF checks**: Clean Mode B image flashed to ESP32-C3 rev `v0.4` (`BT MAC: 3c:84:27:ad:29:9a`, controller `[51d9dfd]`) passed a 30-second live concurrent `ExtAdv` + `ExtScan` soak (`adv=246/0`, `scan=327`, `bis_state=1`, `fault=0`, zero `BLE_ERR`/panics/IWDT). A/B macOS `CoreBluetooth` control (`BCM_4378`, `extendedScanAndConnect` unavailable on macOS) confirmed neither Mode A nor Mode B `legacy_pdu=0` / `2M` Extended Advertising is discovered by macOS `CoreBluetooth`. Live AE-capable central (Android/iOS/Linux BlueZ) GATT/VCS/BASS interop and live RF PA Sync + BIS audio playback (against an nRF5340 Auracast transmitter) remain pending.
