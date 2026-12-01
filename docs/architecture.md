# Architecture Deep-Dive

This document explains how `components/c3_cis_re` implements Bluetooth 5.2 Isochronous Channels (BIS / CIS) and LE Audio GATT services on the ESP32-C3 while preserving Espressif's stock RF calibration, PHY, hopping, and NimBLE host stack.

---

## 1. High-Level Stack & Design Rules

Every runtime layer inside `components/c3_cis_re` follows three hard constraints:
- **No heap allocation or logging in controller callbacks / ISRs**: ISR-context probes write fixed descriptors into preallocated static rings and decode/drain on FreeRTOS tasks.
- **Confirmed retirement before reuse**: Neither Exchange Memory records nor controller activities are recycled until hardware/queue retirement is explicitly verified (`c3_native_receiver_retire()`).
- **Official ESP-IDF public headers first**: Applications program against ESP-IDF's `esp_ble_iso_common_api.h` and `esp_ble_audio_*_api.h`, keeping ESP32-C3 ABI reconstruction encapsulated inside `components/c3_cis_re`.

![System Architecture](assets/stack_architecture.svg)

---

## 2. BIS Acquisition & Owner Lifecycle

Because the ESP32-C3's stock RW-BLE arbiter does not run general concurrent ACL + BIS yet on the qualified path, BIS acquisition uses a strict single-owner task model (`c3_bis_owner_task` -> `c3_native_receiver_owner_start` -> `c3_native_receiver_stream_run`):

```mermaid
stateDiagram-v2
    [*] --> PERIPHERAL_IDLE: NimBLE Sync -> ExtAdv ("ESP32-C3 Auracast")
    PERIPHERAL_IDLE --> ACL_CONNECTED: Phone connects & SC Just-Works bonds
    ACL_CONNECTED --> PERIPHERAL_IDLE: Phone disconnects (no active BASS sync)
    ACL_CONNECTED --> HANDOFF_GRACE: BASS Add/Modify Source (PA_Sync != 0)
    HANDOFF_GRACE --> ACL_IDLE: 300 ms notify flush -> stop ACL & ExtAdv
    PERIPHERAL_IDLE --> ACL_IDLE: 8 s idle auto-scan (AUTO_SCAN=y) -> stop ExtAdv
    ACL_IDLE --> ACQUIRING: c3_bis_owner_task_start / request_start
    ACQUIRING --> RECEIVING: PA Sync -> BASE + BIGInfo admit -> RX descriptors armed
    RECEIVING --> RETIRING: Broadcast ends / timeout / BASS Stop
    RETIRING --> PERIPHERAL_IDLE: Confirmed radio retirement -> Resume ExtAdv
```

Important execution detail learned from `esp-emu` testing: `c3_bis_receiver_service_run_controlled()` executes session 1 before entering its `wait_start()` idle loop. Therefore, peripheral-first applications such as `examples/auracast_speaker` launch `c3_bis_owner_task_start()` lazily when the first BIS session is requested (after `acl_idle` holds), rather than racing boot-time Extended Advertising.

---

## 3. Two Controller Scheduling Modes

### Mode A: Qualified BIS Overlay (Default in Speaker Examples)
Enabled via [`components/c3_cis_re/cmake/receiver_defaults.cmake`](../components/c3_cis_re/cmake/receiver_defaults.cmake).
- Keeps Espressif's ROM RW-BLE arbiter (`r_sch_*`) intact.
- Inserts reconstructed RX descriptors (`c3_rx_param_probe` + `c3_dtm_probe`) when ACL and Extended Advertising are idle (`acl_idle == true`).
- Supports **1 BIS** (16/24/32/48 kHz mono or packed 2-channel) or paired **2 BIS** (`FL` on BIS1 + `FR` on BIS2 at 48 kHz 100/120 B with 3-copy recovery).
- Verified on physical ESP32-C3 v0.4 silicon.

### Mode B: Experimental Replacement Scheduler (`c3_sched_*`, Default-OFF)
Developed in [`c3_sched_engine.c`](../components/c3_cis_re/) and verified in [`examples/scheduler_baseline`](../examples/scheduler_baseline/README.md).
- Pure fixed-storage arbiter, planner, slice engine, independent HS/HUS GPTimer alarm owners, and full 38-route `r_ip_funcs_p` table takeover.
- Passed live ESP32-C3 v0.4 ACL + GATT takeover (`2` connections, `31` reads, `30` writes, `0` faults).
- Not yet wired into `auracast_speaker` or `c3_native_receiver_owner`; enabling concurrent ACL+BIS playback through this unified engine is ongoing integration work.

See [**Replacement Global Scheduler (`scheduler.md`)**](scheduler.md) for the vector architecture, reusable [`c3_sched_owner`](../components/c3_cis_re/include/c3_sched_owner.h) wrapper, 9-step atomic `r_ip_funcs_p` takeover diagram, and silicon receipts, [`scheduler_explained.md`](scheduler_explained.md) for the stock-arbiter BIS overlay (`Mode A`), or [`rmt_hardware.md`](rmt_hardware.md) for optional hardware RMT sequencer/watchdog/profiling timers.

---

## 4. RX Data Plane & I2S Synchronization

![10 ms ISO Interval Timeline](assets/radio_timing_10ms.svg)

1. **PHY Capture**: Within each 10 ms ISO interval (`BN=1, NSE=IRC=3`), up to three RF subevent copies per BIS are captured with CRC qualification and hardware anchor timestamps.
2. **Deduplication & Recovery (`c3_bis_encoded` + `c3_bis_sdu_task`)**: Multiple RF copies of the same SDU event counter are coalesced; if copy 1 is lost, copy 2 or 3 transparently fills the slot before the `C3_CIS_RE_SDU_DELAY_US` deadline without emitting PLC. Missing intervals emit explicit `valid = false` frames so LC3 PLC runs smoothly.
3. **Host API Dispatch (`c3_native_iso_relay`)**: Populates `esp_ble_iso_recv_info_t` (`seq_num`, `ts`, `flags`) and delivers through `esp_ble_iso_chan_ops_t.recv` or `c3_native_stream_config_t.frames`.
4. **Audio Output (`audio_output.c` + `c3_lc3_*`)**: Opens mono `c3_lc3_decoder_t` or dual/packed-stereo `c3_lc3_stereo_t`, scales 16-bit PCM using atomic VCS `volume`/`mute` state, and drives `c3_bis_pcm_output`. Optional fractional I2S clock tuning ([`i2s_fractional_actuator.md`](i2s_fractional_actuator.md)) tracks broadcast anchor drift.

---

## 5. LE Audio GATT & Official API Layer

Enabled via two CMake switches in [`components/c3_cis_re/CMakeLists.txt`](../components/c3_cis_re/CMakeLists.txt):
- **`C3_CIS_RE_LE_AUDIO_GATT=ON`**: Reusable NimBLE GAP peripheral + GATT server exposing `DIS (0x180A)`, `CAS (0x1853)`, `TMAS (0x1855, BMR 0x0020)`, `PACS (0x1850)`, 2-slot `BASS (0x184F)` with subgroup metadata echo & `Bad_Code` reporting, `VCS (0x1844)`, and host-tested standalone `ASCS` (`c3_le_audio_ascs.c`).
- **`C3_CIS_RE_BAP_RX_CONTRACT=ON`**: Implements **52 official `esp_ble_audio_*` APIs** (14 `esp_ble_audio_bap_base_*`, 6 stream/adv TX, 7 `esp_ble_audio_bap_scan_delegator_*`, 12 `esp_ble_audio_vcp_vol_rend_*`, 10 `esp_ble_audio_pacs_*`, and 3 `esp_ble_audio_tmap_*`) without linking Zephyr/Bluedroid H4 archives.
