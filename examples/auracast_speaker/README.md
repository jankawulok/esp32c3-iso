# ESP32-C3 Auracast Broadcast Sink Speaker Example

Modular reference speaker application built on `components/c3_cis_re` and ESP-IDF's `esp_ble_iso_common_api.h`, with standard BLE LE Audio peripheral GATT services so a phone (such as Android LE Audio) can pair, discover speaker capabilities, control volume, and delegate an Auracast Broadcast Source via BASS.

## Architecture

| File | Responsibility |
| --- | --- |
| [main.c](main/main.c) | Orchestrates NVS, NimBLE host, BIS owner (`c3_native_receiver_owner`), official `esp_ble_iso_*` callbacks, and ACL/BIS handoff control loop |
| [ble_peripheral.c](main/ble_peripheral.c) | NimBLE GAP peripheral, LE Secure Connections Just-Works bonding (`NVS_PERSIST`), and Extended Advertising (`CAS`, `BASS`, `PACS`, `VCS`, `TMAS`, Appearance `0x0841`) |
| [le_audio_gatt.c](main/le_audio_gatt.c) | NimBLE GATT server table wiring `CAS`, `TMAS`, `PACS`, `BASS`, and `VCS` with encryption/notify enforcement |
| [le_audio_gatt_core.c](main/le_audio_gatt_core.c) | Pure-C VCS state machine, BASS Control Point parser + Receive State encoder, and PACS/TMAS payloads (host unit-tested) |
| [audio_output.c](main/audio_output.c) | Static LC3 mono/stereo decode, VCS volume/mute PCM scaling, and I2S output via `c3_bis_pcm_output` (or payload-only fallback) |

## GATT & Pairing Profile

- **Bonding**: LE Secure Connections (`sm_sc=1`, `sm_bonding=1`, `NoInputNoOutput`) persisted in NVS (`MAX_BONDS=4`, `MAX_CCCDS=32`).
- **Services**:
  - **CAS (`0x1853`)**: Common Audio Service primary declaration.
  - **TMAS (`0x1855`)**: Role characteristic (`0x2B51`) = Broadcast Media Receiver (`0x0020`).
  - **PACS (`0x1850`)**: Sink PAC (`0x2BC9`: LC3 16/24/48 kHz, 10 ms, 1–2 ch, 40–155 octets), Sink Audio Locations (`0x2BCA`: FL \| FR), Available/Supported Contexts (`0x0007`: Unspecified \| Conversational \| Media).
  - **BASS (`0x184F`)**: Broadcast Audio Scan Control Point (`0x2BC7`) supporting Remote Scan Stop/Start, Add Source, Modify Source, Set Broadcast_Code, and Remove Source + Broadcast Receive State (`0x2BC8`) notifications.
  - **VCS (`0x1844`)**: Volume Control Point (`0x2B7E`), Volume State (`0x2B7D`), and Volume Flags (`0x2B7F`).

## Build Options

Default build (auto-detects `esp_audio_codec` next to `IDF_PATH` for LC3 + I2S PCM output, falling back to `C3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON` if absent):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 build
```

Two-BIS stereo (`FL`/`FR` with three-copy recovery):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_AURACAST_TWO_BIS=ON build
```

Explicit payload-only build (no `esp_audio_codec` / I2S required):

```sh
idf.py -C examples/auracast_speaker -DIDF_TARGET=esp32c3 -DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON build
```

Configuration knobs in `idf.py menuconfig` (`Auracast Speaker Configuration`):
- `AURACAST_SPEAKER_DEVICE_NAME`: Extended Advertising name (`ESP32-C3 Auracast`).
- `AURACAST_SPEAKER_AUTO_SCAN`: Auto-tune to the first compatible broadcast after 8 s idle with no ACL connection.
- `AURACAST_SPEAKER_AUTO_DISCONNECT_FOR_BIS`: Gracefully disconnect the phone ACL 300 ms after BASS Receive State notification so exclusive BIS radio acquisition can start.
- `AURACAST_SPEAKER_INITIAL_VOLUME`: Initial VCS level (`0..255`).

## Current Limitations & Verification Status

- **Exclusive BIS radio handoff**: While actively tuned to a broadcast, the verified `c3_native_receiver_owner` path releases ACL and Extended Advertising (`acl_idle`), then restores Extended Advertising after broadcast end or stop so the phone can reconnect.
- **Verification**: Host unit tests (`auracast_gatt_core`) and ESP-IDF `esp32c3` target builds (both LC3+I2S and payload-only modes) pass; live over-the-air pairing and BASS interoperability with an Android phone are pending physical hardware testing.
