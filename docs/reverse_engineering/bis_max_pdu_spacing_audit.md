# BIS `Max_PDU = 225` Compatibility Margin & `Max_PDU == SDU` (`120 B` / `80 B`) Failure Audit

**Date:** 2026-12-26  
**Scope:** Read-only code audit of the companion nRF52840 SoftDevice broadcaster (`mac-bis-output`) and ESP32-C3 flat-RT BIS receiver (`esp32c3-iso`), plus a temporary live OTA verification of `Max_PDU == SDU` (`120 B`) on ESP32-C3 rev v0.4 (with nRF52840 immediately restored to `225 B` and re-verified). Zero production C files modified.

---

## 1. nRF52840 Broadcaster (`mac-bis-output`) Padding & Timing Audit

Source files audited: `/Volumes/Projects/mac-bis-output/nrf/ble_bis_source/src/main.c`, `prj.conf`, and `include/bis_presentation.h`.

### 1.1 Exact Configured Parameters
- **Actual LC3 payload passed to `bt_bap_stream_send()`:** `LC3_OCTETS = 120U` bytes (`main.c:214, 468`, 48 kHz / 10 ms / 96 kbps per channel).
- **Declared BIG parameters (`main.c:245–251, 754–768`):**
  - `BIG_MAX_SDU = 225U`, `BIG_MAX_PDU = 225U`
  - `BIG_NSE = 3U`, `BIG_BN = 1U`, `BIG_IRC = 3U`, `BIG_PTO = 0U`
  - `BIG_ISO_INTERVAL_UNITS = 8U` (`10 ms`), `PHY = 2M` (`CONFIG_BAP_BROADCAST_48_4_1=y`), `encryption = 0` (`CONFIG_BROADCAST_CODE=""`), `packing = BT_ISO_PACKING_INTERLEAVED` (`CONFIG_ISO_PACKING_INTERLEAVED=y`), `MAC_BIS_PRESENTATION_DELAY_US = 10000U`.
- **Padding confirmation:** **`BIG_MAX_SDU = BIG_MAX_PDU = 225U` is the sole artificial BIG timing margin added for ESP32-C3 compatibility.** (`CONFIG_BT_CTLR_SDC_MAX_CONN_EVENT_LEN_DEFAULT=2000` and `CONFIG_BT_CTLR_SDC_PERIODIC_ADV_EVENT_LEN_DEFAULT=2000` in `prj.conf` cap SoftDevice ACL/PerAdv events for headphone coexistence, not BIG subevent spacing.)

### 1.2 Exact SoftDevice Controller `2M PHY` Timing Breakdown

Unencrypted LE 2M packet airtime: `4 × (11 + N) µs` (`2 B` preamble + `4 B` AA + `2 B` header + `N B` payload + `3 B` CRC). For 2-BIS Interleaved (`0x01`), `NSE = IRC = 3`, `BN = 1`, `PTO = 0`, `ISO_Interval = 10 ms`, `T_MSS = 150 µs`:

| Timing Metric | `Max_PDU = 225 B` *(padded for C3, actual `120 B`)* | `Max_PDU = 120 B` *(`96 kbps / 10 ms`, `Max_PDU == SDU`)* | `Max_PDU = 80 B` *(`64 kbps / 10 ms`, `Max_PDU == SDU`)* |
|---|---:|---:|---:|
| Real packet airtime (`real_pkt_us`) | `524 µs` | `524 µs` | `364 µs` |
| SDC reserved airtime (`MPT = 4×(11+Max_PDU)`) | `944 µs` | `524 µs` | `364 µs` |
| `bis_spacing_us` (`MPT + 150 µs`) | **`1,094 µs`** (`2,188 hus`) | **`674 µs`** (`1,348 hus`) | **`514 µs`** (`1,028 hus`) |
| `sub_interval_us` (`2 × bis_spacing_us`) | **`2,188 µs`** (`4,376 hus`) | **`1,348 µs`** (`2,696 hus`) | **`1,028 µs`** (`2,056 hus`) |
| `BIG_sync` (`bis_sp + 2×sub_int + MPT`) | **`6,414 µs`** | **`3,894 µs`** | **`2,934 µs`** |
| Real inter-packet dead air (`bis_sp - real_pkt`) | **`570 µs`** (`1,140 hus`) | **`150 µs`** (`300 hus`) | **`150 µs`** (`300 hus`) |
| Free MPSL gap in `10 ms` (`10000 - BIG_sync`) | **`3,586 µs`** | **`6,106 µs`** | **`7,066 µs`** |

---

## 2. ESP32-C3 (`esp32c3-iso`) Failure Path on Tight `Max_PDU == SDU` Streams

### 2.1 Hard Policy Gates & Exact `stream_poll()` Fallback Chain
1. **Batch duration & spacing floor:**
   - `components/c3_cis_re/priv_include/c3_rmt_copy_recovery.h:9`: `C3_RMT_REC_COPY_DURATION_HUS = 1900u` (`950 µs`).
   - `components/c3_cis_re/c3_acl_controller_rx.c:830` (`c3_acl_controller_rx_rmt_recovery_batch()`, Interleaved path): `if (dist < 1900u || dist > 10000u) return false;` rejects `Max_PDU = 120` (`dist = 1348 hus < 1900u`) and `Max_PDU = 80` (`dist = 1028 hus < 1900u`).
   - `components/c3_cis_re/c3_acl_protection.c:91` (`c3_acl_protection_selection()`, Interleaved 4/6-slot validator): identical `if (dist < 1900u || dist > 10000u) ilv = false;` gate (and `min_dist = 1900u` at line 66 for 2-slot stereo pairs).
2. **Exact fallback inside `stream_poll()` (`components/c3_cis_re/c3_acl_controller_preflight.c:340–433`):**
   - Line 341 (`with_bis2=true, bis2_three_copy=true`) returns `false` (`batch_built = false`).
   - Line 400 falls through to **single-BIS 3-copy** (`with_bis2=false`). For `BIS1` alone, copies are spaced by `sub_interval = 2696 hus >= 1900u` (`120 B`) or `2056 hus >= 1900u` (`80 B`), so **`BIS1` admits as a 3-slot batch (`planned = 07`)**.
   - Once `BIS1 c0` wins (`~0.8 ms`) and rearms, `next_bis` alternates to `BIS2`. In `c3_acl_controller_rx_request()` (`c3_acl_controller_rx.c:663–669`), `BIS2 c0` (`674 µs`) and `BIS2 c1` (`2022 µs`) are inside `rec_lead = 3400 hus` (`1700 µs`), so it selects **`BIS2 c2` (`copy = 2`, `3370 µs`)**.
   - Because `stream_request.copy == 2 != 0`, `stream_poll()` enters the `else` branch (`line 409`) and line 422 admits **single-slot `count = 1` (`planned = 01`)** for `BIS2 c2` — permanently stripping all RF retransmission recovery from `BIS2`.
3. **Downstream timed-I2S audio startup deadlock (`examples/bis_player/main/controller_stream_audio.c:267–274`):**
   - For `Max_PDU = 120`, `BIG_sync (3894 µs) + pres_delay (10000 µs) = 13894 µs` (`27788 hus`).
   - Because `BIS2` arrives on `c2` (`3370 µs + 524 µs` air `+ ~200 µs` wake `≈ 4094 µs = 8188 hus`), remaining `lead_hus ≈ 19600 hus < 20000u` (`10 ms`).
   - Line 267 (`bool too_late_for_start = C3_SAMPLE_TIMED_START && both_ready && (lead_hus < 20000u ...)`) rejects every initial stereo pair forever → **`frames = 0, valid = 0/0`** (zero audio output despite continuous RF reception).

### 2.2 Why Upfront `c3_rt_sched` Reservation Does Not Solve `T_MSS = 150 µs`
- While `standalone_commit_locked()` (`c3_acl_controller_noop.c:559–617`) inserts all 4/6 arbiter nodes upfront into `c3_rt_sched`, the hardware path:
  1. Leases only **one** `EM_BLE_CS` (`sid = 8u`, `c3_acl_controller_noop.c:988`, `c3_coex_probe.c:414`, `RX_BACKING_ACTIVITY = 8u` at `c3_acl_controller_rx.c:77`).
  2. Serializes `sch_prog` to **1 active `ET` slot at a time** via the `empty` (`PROG_COUNT == 0`) check and `c3_acl_controller_rx_interleaved_defer()` (`rmt_rec_deferred`, `c3_acl_controller_noop.c:180–208`, `c3_acl_controller_rx.c:1303`).
  3. Uses RMT strictly as a 1-hop `RFTEST_ABORT` (`0x60031000 |= 0x04000000`) RX timeout (`start_locked()` → `rmt_seq_hop_cb()`, `c3_acl_controller_rx.c:1237–1259, 1509–1518`).
- **Single-CS dead-air floor:** `EOF/end_after + EM rearm (~52 µs)` + `lead_ok >= 390 hus (195 µs, c3_acl_controller_rx.c:1328, 1592)` + `C3_BIS_RX_PRE_START_US (175 µs, c3_acl_controller_rx.c:72)` ≈ **`422 µs`** vs. **`150 µs` `T_MSS`** (`272 µs` deficit).
- **`start_locked()` pre-start constant check:** Verified `c3_acl_controller_rx.c:1502, 1522` **already uses `C3_BIS_RX_PRE_START_US` (`175u`), NOT hardcoded `250u`**. Observed max `bis_air ≈ 2151–2158 hus` (`1075–1079 µs`) on missed packets is `175 µs` pre-start + `580 µs` `C3_RMT_REC_DEFAULT_RX_DEADLINE_US` (`c3_rmt_copy_recovery.h:8`) + `~320 µs` `RFTEST_ABORT → ENDEVTINT` HW teardown (good packets early-end at `~747 µs = 1494 hus`).

### 2.3 Workaround Assessment (Audit Only — Not Implemented)
- **Strided RX (`c0 → c2` / skip-1):**
  - `2 × 674 = 1348 µs` (`824 µs` dead air, `120 B`) and `2 × 514 = 1028 µs` (`664 µs` dead air, `80 B`) both clear the `422 µs` single-CS floor cleanly (confirmed live on `Max_PDU = 120` in §3).
  - **Limitations:** On `NSE = 3`, at least one BIS loses `c0` (requires relaxing `too_late_for_start`'s `20000 hus` gate in `controller_stream_audio.c:267`) and loses 1–2 recovery copies. On **`NSE = 2`** (`[B1c0, B2c0, B1c1, B2c1]`), striding can only visit `[B1c0, B2c1]` — **zero RF recovery** for either BIS (missing `B1c0` and retrying `B1c1` forces dropping `B2` for that interval).
- **Multi-CS Upfront HW `ET` Queuing (`c3_activity_guard_acquire_standalone_slots` + `r_sch_prog_push`):**
  - `c3_activity_guard_acquire_standalone_slots()` (`c3_activity_guard.c:165–221`) already supports up to 7 free activity IDs, and `r_sch_prog_push` (`0x40030df6`) queues up to 14 `ET` entries (`EM 0x0000..0x00FF`).
  - **Previously thought infeasible — OVERTURNED & CONFIRMED GO via `FORMAT=3` + scoped `TIMGENCNTL` (see §4):**
    1. `r_sch_prog_push` (`0x40030e1a..0x40030e5c`) enforces distinct **`312.5 µs` (`625 hus`) half-slot** `RAWSTP` timestamps (not `625 µs`), so both `120 B` (`674 µs = 2.16` HS) and `80 B` (`514 µs = 1.64` HS) satisfy distinct `RAWSTP` cleanly.
    2. Using `FORMAT=3` (Slave ACL) with `cs[12] = 0x4000` (`LAST_EMPTY`), `cs[16] = 1`, `cs[20] = expected_wire_bytes()`, scoped `TIMGENCNTL (0x600310e0) = 0x010e00f0` (`PREFETCH = 240 hus = 120 µs`, `PREFETCHABORT = 270 hus = 135 µs`), `+16 hus` (`+8 µs`) `ET` shift, and a dummy tail `ET[n]` achieves **true `T_MSS = 150 µs` (`bis_spacing = 674 µs`) with `TOTAL_TX = 0` and 3-copy recovery on both BIS channels**!

---

## 3. Live Silicon Receipts (`Max_PDU = 120` Temporary OTA & Restored `225 B`)

### 3.1 Temporary `Max_PDU = 120U` Live OTA Against Unmodified `examples/bis_player`
- **nRF52840 (`/dev/cu.usbmodem14101`):** `BIG_MAX_SDU = BIG_MAX_PDU = 120U`, `SOURCE_STATUS BIS1_sent=8509 BIS2_sent=8509 pair_overruns=0`.
- **ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, unmodified `examples/bis_player` `aba65ff`, BLE console `status` at `t ≈ 64 s`):**
  - `W (1714) c3_acl_ctrl_lease: standalone acquired slot=8 stage_ok=1 rx_enabled=1`
  - `[DIAG] lease=1 batch=1 fault=0/0 planned=07 st=0000222 late=0/0 miss_all=0/0 restarts=0` *(6-slot `3f` rejected; degraded to 3-slot `BIS1` + single-slot `BIS2 c2`)*
  - `[STAT] rx_ev=12439 good=6227/6208 miss=0/4 copy=6213/14/6208 rt_ins=25343 rt_max=16/54/54us acl_itvl=9 phy=2/2` *(every `BIS2` packet received on `copy[2] = 6208`, zero recovery copies for `BIS2`)*
  - `[STAT] frames=0 valid=0/0 plc=0/0 drop=0 i2s_u=0 dec=0/0us ppm=27 ram=74784` *(timed I2S startup permanently deadlocked at `frames=0` by `lead_hus < 20000u`)*
  - `bis_air=1477..2151(1494)hus(n=12270)`

### 3.2 Restored `Max_PDU = 225U` Verification
- Restored `BIG_MAX_SDU = BIG_MAX_PDU = 225U` in `/Volumes/Projects/mac-bis-output/nrf/ble_bis_source/src/main.c`, reflashed `/Volumes/Projects/mac-bis-output/nrf/build/mac-bis-source.zip` (`Device programmed.`), and verified clean ESP32-C3 lock + I2S startup:
  - `W (2279) c3_acl_ctrl_lease: standalone acquired slot=8 stage_ok=1 rx_enabled=1`
  - `W (2283) c3_cis_baseline: BIS standalone ready: frame=120B BIG_sync=6414us pres=10000us trim=0us free_ram=74788B ble_console=1`
  - `W (2340) bis_i2s: presentation_start target=1582577 before=1582579 after=1582634 skip=0`

### 3.3 Follow-Up Fix: Timed I2S Startup Lead Gate (`too_late_for_start` Deadlock Resolved)
- **Root cause:** Three coupled legacy thresholds (`20000 hus` pre-decode and `15500 hus` post-decode in `controller_stream_audio.c`, plus `15000 hus` single-frame floor in `c3_playout_start_target()`) predated raising `REFILL_GRACE_US` to `8000 µs` on the `10 ms` (`2×240`-sample) I2S DMA ring.
- **Fix:** Replaced hardcoded values with `BIS_AUDIO_START_MIN_LEAD_HUS = 14000u` (`7.0 ms`), `BIS_AUDIO_START_MIN_POST_DEC_HUS = 8500u` (`4.25 ms`), and `c3_playout_start_target()` single-frame floor `8000u` (`4.0 ms`; leaves `>= 2.0 ms` margin before `REFILL_GRACE_US = 8.0 ms` on Frame 1).
- **Live re-verification (`examples/bis_player`, ELF SHA-256 `4d2567c57f8c6a7d6006406a8cd694adfc568173ea5d82d964254857158db5c6`):**
  - **Temporary `Max_PDU = 120U` OTA:** `BIG_sync=3894us pres=10000us`, `bis_i2s: presentation_start target=778996 before=778998 after=780280 skip=0`, `frames=3001 PLC=0/36 dPLC=0/5 stale=0 future=0 drop=0 err=0 avg_dec=2210 max_dec=6174 ph=1385(1293..1763) fw=591`, `hw_u=0 sw_u=0`, `RMT_REC b0=3003/2979/23/1/0/1 b1=0/0/0/0/0/0 chain_late=0`. Deadlock completely resolved (`BIS2` still runs single-slot `c2` with zero recovery copies due to the `422 µs` single-CS floor).
  - **Restored `Max_PDU = 225U` baseline:** `BIG_sync=6414us pres=10000us`, `bis_i2s: presentation_start target=716790 before=716793 after=716851 skip=0`, `frames=3000 PLC=0/0 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=2614 max_dec=4318 ph=109(52..139) fw=606`, `hw_u=0 sw_u=0`, `RMT_REC b0=3001/2999/2/0/0/0 b1=3001/2988/13/0/0/0 chain_late=0`.

---

## 4. Confirmed Silicon Solution: `FORMAT=3` Upfront Multi-CS `ET` Queuing + Scoped `TIMGENCNTL` (`Max_PDU == SDU = 120 B`, `T_MSS = 150 µs`) (2026-12-30)

### 4.1 Hardware Findings (ESP32-C3 rev v0.4)
- **`TIMGENCNTL (0x600310e0)` units & hard limits (CONFIRMED):**
  - Default `0x0190012c` (`[8:0] PREFETCH = 300 hus = 150 µs`, `[25:16] PREFETCHABORT = 400 hus = 200 µs`).
  - `PREFETCH` must stay `> 200 hus` (`RADIOPWRUPDN1.RXPWRUP1 = 100 µs`); setting `PREFETCH = 180 hus` triggered `FSMERR:0000000a` (`BLE assert rwble.c 513`). Lowering `RXPWRUP1` (`0x60031084`) from `100 µs` to `80 µs` lost RX sync (`d1=0x0081`).
  - Minimum HW gap from `ET[k]` `PREFETCHABORT` to `ET[k+1]` `RW_RX_ON` rising edge is **`51.0 µs`** (measured via `GPIO_PIN_RW_RX_ON` / `RW_TX_ON` edge profiler at 160 MHz).
  - Setting `TIMGENCNTL = 0x010e00f0` (`PREFETCH = 240 hus = 120 µs`, `PREFETCHABORT = 270 hus = 135 µs`) with `ET` targets shifted **`+16 hus` (`+8 µs`)** relative to nominal packet start `sh` (while `phase_clock` still tracks unshifted `sh` for zero-phase I2S lock) fires `PREFETCHABORT` at **`sh + 674 + 8 - 135 = sh + 547 µs`**:
    - **`+18 µs` past `120 B` demodulator EOF** (`524 µs` air + `~5 µs` flush; the earlier `PREFETCHABORT = 290` / shift `0` setting aborted at `529 µs` and tripped `d1 = 0x00a8` `RXCRCERR` on `+2 hus` clock quantization steps).
    - **`16.4 µs` before `RW_TX_ON`** (`524 + 39.4 = 563.4 µs`), plus a dummy tail `FORMAT=3` `ET[n]` (`rxwinsz = 25 µs`, bogus AA) at `last_sh + 674 + 8 µs` silences the last slot's `T_IFS` TX (`TOTAL_TX = 0` verified across 600/600 slots on GPIO 5).
    - **`cs[20] = expected_wire_bytes()`** (`120 B`, not `251 B`) prevents a bit-flipped received header length byte from holding the receiver open past `524 µs`.

### 4.2 Production Live OTA Receipts (`examples/bis_player` vs. nRF52840 `Max_PDU == SDU = 120 B`)
- **Broadcaster:** nRF52840 SoftDevice `BIG_MAX_SDU = BIG_MAX_PDU = 120U`, `120 B` LC3 48 kHz / 10 ms stereo, Interleaved `0x01`, `bis_spacing = 674 µs`, `sub_interval = 1348 µs`, `BIG_sync = 3894 µs`, `pres_delay = 10000 µs` (`6.11 ms` free gap per 10 ms interval!).
- **Standalone bench probe (`c3_f3_bis_probe` V4, 100 events / 600 slots):** `SLOTS CRC_OK = 598/600 (99.67%)`, `per_slot = [99, 99, 100, 100, 100, 100]`, `AUDIO FRAMES = BIS1: 100/100, BIS2: 100/100`, `TOTAL_TX = 0`, `ERR_EVS = 0`.
- **Production `examples/bis_player` idle 30 s soak (`Max_PDU = 120 B`):**
  - `standalone acquired slots=7 stage_ok=1 rx_enabled=1`
  - `FORMAT=3 multi-CS upfront ET mode active: bis_sp=674us sub=1348us wire=120B slots=6+1`
  - `bis_i2s: presentation_start target=786143 before=786145 after=786146 skip=0` (`1 µs` launch)
  - `frames=3000 PLC=0/0 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=3544 max_dec=5541 ph=0(-10..78) fw=1213`
  - `RMT_REC b0=st/c1/c2/c3/m/late=3000/2966/34/0/0/0 b1=3000/2960/40/0/0/0 chain_late=0`
- **Production `examples/bis_player` extended 150 s soak incl. 60 s live macOS BLE console (`itvl=59`, `phy=2/2`, `dle=80/680/251/2120`):**
  - `ACL connected` + 60 s BLE console: `astreak` delta `+0` post-connect (`9 -> 9`), `fault=0/0`, `plate=0`, `ov=0/0`, `hw_u=0`, `restarts=0`, `frames=6001 PLC=3/3 dPLC=0/0` (1 connect-window drop + 2 single-channel RF blips; `0` drops over final 32.5 s connected).
  - Continued to `t = 152 s`: `frames=15001 PLC=3/3 dPLC=0/0 stale=0 future=0 drop=0 err=0 ph=0`, `RMT_REC b0=15028/14882/144/0/2/0 b1=15028/14889/137/0/2/0 chain_late=0` (**11,171 consecutive zero-PLC stereo frames / 112 s spotless**).
