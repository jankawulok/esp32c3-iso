# Speaker discovery and broadcast selection

## Current behavior (`examples/auracast_speaker` & `C3_CIS_RE_LE_AUDIO_GATT`)

The reusable NimBLE GATT peripheral layer (`C3_CIS_RE_LE_AUDIO_GATT=ON`) and [`examples/auracast_speaker`](../examples/auracast_speaker/README.md) now implement LE Audio phone discovery and broadcast delegation on top of the verified BIS receiver:

- **Extended Advertising**: Advertises `ESP32-C3 Auracast` with Speaker Appearance (`0x0841`), 16-bit Service UUIDs (`CAS`, `BASS`, `PACS`, `VCS`, `TMAS`), CAP General Announcement (`0x1853`), and BASS Service Data (`0x184F`).
- **Bonding & GATT Services**: LE Secure Connections Just-Works bonding persisted in NVS (`MAX_BONDS=4`, `MAX_CCCDS=32`), serving `DIS (0x180A)`, `CAS (0x1853)`, `TMAS (0x1855, BMR 0x0020)`, `PACS (0x1850, 16/24/32/48 kHz 10 ms LC3 FL|FR)`, 2-slot `BASS (0x184F)` with subgroup metadata echo and dynamic `bis_sync_req` forwarding, and `VCS (0x1844)` with NVS volume/mute persistence.
- **Verification**: Full Extended Advertising scan -> SC pairing -> ATT MTU 256 -> `DIS`/`CAS`/`TMAS`/`PACS` read -> `VCS` control/notify -> `BASS Add Source` (metadata echo + ACL handoff to BIS start) passed end-to-end in `esp-emu --ble-hci` + Google Bumble ([`tools/test_auracast_emu.py`](../tools/test_auracast_emu.py)).

## Remaining radio handoff & interoperability limits

- **Exclusive BIS handoff (`acl_idle`)**: The default qualified BIS receiver overlay still requires ACL and Extended Advertising to be idle before starting exclusive BIS radio acquisition (`c3_native_receiver_owner_start`). When a phone sends `BASS Add/Modify Source`, `auracast_speaker` flushes the Receive State notification, disconnects ACL after a 300 ms grace window, and resumes Extended Advertising after the broadcast ends.
- **Concurrent ACL during playback**: Continuous phone volume/BASS control *during* active BIS playback waits on wiring the replacement scheduler (`c3_sched_*`, live ACL+GATT takeover verified in `examples/scheduler_baseline`) into `c3_native_receiver_owner`. See [ACL/BIS coexistence](reverse_engineering/acl_bis_coexistence.md).
- **Physical Android phone interop**: Live over-the-air interoperability against physical Android devices and open Auracast transmitters remains to be tested on ESP32-C3 hardware (stand-alone `c3_le_audio_ascs.c` is host-tested in case Android UI checks also require ASCS mounted).
