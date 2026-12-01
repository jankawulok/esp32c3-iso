# ESP32-C3 Auracast Broadcast Sink Speaker Example

Modular reference speaker application built on `components/c3_cis_re` and ESP-IDF's `esp_ble_iso_common_api.h`, using the reusable `C3_CIS_RE_LE_AUDIO_GATT` component module so an Android phone or other LE Audio Broadcast Assistant can pair, inspect capabilities, control persisted volume, and delegate Auracast broadcasts.

## Architecture

| File / Module | Responsibility |
| --- | --- |
| [main.c](main/main.c) | NVS volume load/save, NimBLE host bring-up, `c3_native_receiver_owner`, official `esp_ble_iso_*` BIG sync + data path callbacks |
| [speaker_control.c](main/speaker_control.c) | Pure-C ACL/BASS/BIGInfo coordination state machine (grace timer, idle auto-scan, `bis_sync_req` resolution, encrypted `Broadcast_Code` gating) |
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

Two-BIS stereo (`FL`/`FR` with runtime 1-BIS fallback):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_AURACAST_TWO_BIS=ON build
```

Explicit payload-only build:

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON build
```

## Verification Status

- **Host unit tests** (`auracast_gatt_core`, `auracast_speaker_control`, `le_audio_ascs`, `bap_scan_delegator_api`, `vcp_pacs_tmap_api`, `base`, `bis_profile`): PASS on host (`tools/check_receiver_host.py`).
- **ESP-IDF `esp32c3` builds**: mono LC3+I2S, dual-BIS, and payload-only builds verified via `tools/check_examples_build.py`.
- **`esp-emu --ble-hci` + Google Bumble virtual phone**: Full end-to-end LE Audio verification PASS (`tools/test_auracast_emu.py` — Extended Advertising scan, SC Just-Works pairing, ATT MTU 256, `DIS`/`CAS`/`TMAS`/`PACS` reads, `VCS` control/notifications, and `BASS Add Source` metadata echo + ACL handoff to BIS start).
- **On-air Android & RF playback**: Pending physical ESP32-C3 hardware test (with `acl_idle` handoff under the default Mode A overlay).
