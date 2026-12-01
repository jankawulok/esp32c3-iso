# Documentation Index

A categorized guide to architecture notes, build instructions, validation receipts, and historical reverse-engineering records in `docs/`.

---

## Start Here (Current Architecture & Usage)

| Document | Description |
| --- | --- |
| [**Architecture Deep-Dive**](architecture.md) | 5-layer overview, ACL/BIS handoff state machine, Stock Overlay vs Replacement Scheduler, and audio pipeline |
| [**Replacement Global Scheduler (`c3_sched_*`)**](scheduler.md) | Vector architecture, 38-route `r_ip_funcs_p` atomic takeover, separated leases, and live ACL+GATT silicon results |
| [**Stock-Arbiter BIS Overlay**](scheduler_explained.md) | Plain-language explanation of the default ROM arbiter BIS overlay and coexistence limits |
| [**API & Integration Guide**](integration.md) | CMake flags, `esp_ble_iso_common_api.h` / `esp_ble_audio_*` integration, and two-BIS stereo setup |
| [**Speaker Discovery & GATT**](speaker_discovery.md) | LE Audio Extended Advertising, `CAS`/`TMAS`/`PACS`/`BASS`/`VCS`/`DIS`, `esp-emu` test status, and ACL handoff limits |
| [**LE Audio Receiver Plan**](le_audio_receiver_plan.md) | Qualification roadmap from exclusive BIS to concurrent ACL+BIS and CIS |

---

## Status, Validation & Audio Timing

| Document | Description |
| --- | --- |
| [**Status Summary**](status.md) | Current snapshot + chronological hardware/host milestone log |
| [**Validation Log**](validation.md) | Exact silicon/emulator/host test receipts, binary SHA-256 hashes, and stack/timing numbers |
| [**Implementation Audit (2026-10-28, Historical)**](implementation_status_audit.md) | Point-in-time October 2026 baseline audit (see `README.md` for current `21/21` ISO & `52` BLE Audio status) |
| [**I2S Fractional Actuator**](i2s_fractional_actuator.md) | Fixed-point I2S MCLK/BCLK drift tracking and playout timing |
| [**I2S Presentation Start**](i2s_presentation_start.md) | Broadcast anchor -> I2S sample-clock alignment design |
| [**I2S Playout Models**](i2s_playout_models.md) & [**Rate Planner**](i2s_rate_planner.md) | Drift modeling and rate-center bounds |
| [**I2S Sync Diagnosis**](i2s_sync_diagnosis.md), [**Plan**](i2s_sync_implementation_plan.md), [**Progress**](i2s_sync_progress.md), [**Candidate Pipeline**](i2s_candidate_pipeline.md), [**Write Observer**](i2s_write_observer.md), [**AirPlay Review**](airplay_i2s_sync_review.md) | Audio playout synchronization analysis and instrumentation |

---

## Feature & Bring-Up Technical Notes

| Document | Description |
| --- | --- |
| [**Receiver Startup**](receiver_startup.md) | Owner task, PA synchronization, and failure retention contracts |
| [**BAP Source Adapter**](bap_source_adapter.md) | Source-level BAP stream state & metadata adapter contract |
| [**ISO Timestamps**](iso_timestamps.md) | Derivation of controller-clock microseconds modulo $2^{32}$ |
| [**RMT Hardware Timing & Profiling**](rmt_hardware.md) | Optional 4-channel ESP32-C3 RMT peripheral suite (copy-recovery sequencer, watchdog, RF/PPM drift profiler) |
| [**Dual-BIS Progress**](dual_bis_progress.md) | Simultaneous `BIS1` + `BIS2` FL/FR stereo bring-up |
| [**CIS Feasibility**](cis_feasibility.md) | Assessment of connected isochronous stream (CIS) constraints on ESP32-C3 |
| [**Power Debug**](power_debug.md) | Early RF/power findings during bring-up |
| [**Reverse-Engineering Folder**](reverse_engineering/) | Raw RW-BLE Exchange Memory, ROM symbol maps, scheduler route tables, and coexistence proofs |
