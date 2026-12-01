# ESP32-C3 scheduler replacement for a reusable LE Audio receiver

## Current Progress Snapshot (2026-12-01)

| Step | Milestone | Current Status |
| --- | --- | --- |
| **1. Replacement scheduler** | Fixed-storage arbiter, planner, slicer, HS/HUS timer owners & 38-route `r_ip_funcs_p` swap | **Live ACL + GATT takeover PASS** on ESP32-C3 v0.4 (`examples/scheduler_baseline`, default-OFF; see [`scheduler.md`](scheduler.md)); concurrent ACL+BIS integration pending |
| **2. Official ISO APIs & SDU delivery** | `esp_ble_iso_common_api.h` callbacks, fixed SDU queues, stats, LC3/I2S decode | **21/21 ISO APIs** + `c3_native_receiver_get_rx_stats` + mono & 2-BIS stereo silicon reception PASS (under stock-arbiter `acl_idle` overlay) |
| **3. LE Audio GATT (`PACS`/`BASS`/`VCS`)** | Phone discovery, capabilities, Scan Delegator, volume persistence & BASS BIS delegation | `C3_CIS_RE_LE_AUDIO_GATT=ON` + **52 `esp_ble_audio_*` APIs** + [`examples/auracast_speaker`](../examples/auracast_speaker/README.md) **verified end-to-end in `esp-emu --ble-hci` + Bumble** (`acl_idle` handoff); physical Android interop & live concurrent ACL+BIS playback pending |
| **4. CIS & Unicast ASCS** | CIG central, CIS peripheral, TX SDU submission, ASCS GATT core | Host/API boundary & `c3_le_audio_ascs` implemented and host-tested; live on-air CIS RX/TX turnaround & LLCP qualification pending (see [`cis_feasibility.md`](cis_feasibility.md)) |

## Deliverables

Ship a reusable C3 ESP-IDF component using the pinned `esp_ble_iso_common_api.h`.
First qualify two-BIS stereo with a live BAP Broadcast Assistant ACL. Then
qualify one receive-only CIS with its associated ACL and BAP unicast control.
The component owns arbitration and timer dispatch and retains the native
LLD, RF calibration, PHY, hopping, encryption services and programmer.

## Qualification order

1. Run the [scheduler takeover plan](reverse_engineering/scheduler_execution_plan.md).
2. Route encoded SDUs through the official BIG, channel and data-path operations.
   Verify sequence, valid/lost status and timestamp semantics. Keep fixed radio
   pools and compact interrupt records in the component. Decode and play in the
   example, with an optional read-only timing and receive statistics interface.
3. Use the C3 source-level BAP adapter for PACS, connectable speaker discovery
   and BASS. Keep PA available for BASE and BIGInfo updates. Verify Assistant
   source add, BIS selection, stop and removal over ACL during stereo playback.
   Test pinned SDK Broadcast Sink source compatibility with the C3 host adapter.
4. Prove the CIS peripheral response on air with ACL active before exposing CIS
   support. Implement live LLCP, acknowledgment/retry, ISOAL and official CIS
   server callbacks for one CIG and CIS. Verify PACS/ASCS and encrypted playback
   with an independent central. Advertise only qualified profiles and return
   explicit errors for unsupported operations.

## Release gates

Use pinned ESP-IDF v6.1 and C3 revision 0.4 initially. Pass 120-second ACL/BIS
phase tests and one 30-minute stereo playback run with actual Assistant/GATT
traffic, at most 1% steady-state SDU loss per BIS on the controlled source,
zero unexpected disconnects, ownership faults or PCM drops, and clean source
loss, reacquisition and repeat startup. Require CIS establishment, acknowledged
SDU delivery, controlled-loss recovery and termination with ACL still usable.
Record the first failing timing or ownership condition and update API coverage
and example instructions as hardware gates pass.
