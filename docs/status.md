# Status and remaining work

## BLE 5.2+ CIS Central PoC — Stage 1 Implementation (2026-12-30)

- **Status: IMPLEMENTED, HOST-VERIFIED (incl. ASan/UBSan), C3-COMPILED, AND IRAM/RT-CLOSURE AUDITED — LIVE OTA BENCH TEST PENDING FLASHING** (opt-in default-OFF `C3_CIS_RE_CIS_CENTRAL_RF=OFF` / `CONFIG_C3_CIS_RE_CIS_CENTRAL_RF=n`; existing BIS builds unaffected; no board flashed yet).
- **Implemented**:
  - **CIS AES-CCM-128 crypto** ([`c3_cis_crypto.h`](../components/c3_cis_re/include/c3_cis_crypto.h), [`c3_cis_crypto.c`](../components/c3_cis_re/c3_cis_crypto.c)): BLE 5.2+ CIS CCM (`M=4, L=2`, 13 B nonce with 39-bit `cisPayloadCounter` + `directionBit`, `AAD = hdr0 & 0xA3`, `IV_CIS[0..3] = IV_ACL[0..3] ^ CIS_AA_le[0..3]`, `0 B` empty passthrough), ESP32-C3 HW-AES (`aes_hal_setkey`/`aes_hal_transform_block` serialized under `esp_crypto_sha_aes_lock_acquire/release`) on target + TinyCrypt on host, and `c3_cis_crypto_read_acl_cs()` reading `EM_BLE_CS[link_id]+44..59` (`SK` MSByte-first), `+60..67` (`IV_ACL` LSByte-first), and `CS+2[9:8]` (`TX/RXCRYPT_EN`).
  - **CIS Central LLCP codecs & 4-hook ROM shim** ([`c3_cis_llcp_central.h`](../components/c3_cis_re/include/c3_cis_llcp_central.h), [`c3_cis_llcp_central.c`](../components/c3_cis_re/c3_cis_llcp_central.c)): pure-C wire codecs (`LL_CIS_REQ` 36 B, `LL_CIS_RSP` 9 B, `LL_CIS_IND` 16 B, `LL_CIS_TERMINATE_IND` 4 B), CIS RX classifier (`c3_cis_llcp_is_cis_rx_pdu()` matching `0x1F..0x22` plus CIS-targeted `LL_REJECT_EXT_IND 0x11` and `LL_UNKNOWN_RSP 0x07`), 28-bit HS / 16-bit event wraparound anchor math (`c3_cis_llcp_compute_cis_anchor()`), static `16 × 48 B` SPSC RX ring, and pinned ESP32-C3 ECO3 (`efuse_hal_chip_revision() >= 3`) `r_ip_funcs_p` hooks (`IP+0x4e4` LE bit 28 CIS Central feature, `IP+0x394` `0x40001110` CIS LLCP RX intercept returning `1` for automatic EM RX release, `IP+0x368` `0x400010dc` unfragmented LLCP TX over 255 B ACL TX EM buffers guarded against pending `con_par+36`, `IP+0x0f8` `0x40000b70` EM buffer release redirect) plus `c3_cis_llcp_central_read_acl_anchor()` (exposing `eff_max_tx_octets` from `con_par+140`).
  - **`FORMAT=2` CIS Central RF driver & official CIG API wiring** ([`c3_cis_central_driver.h`](../components/c3_cis_re/include/c3_cis_central_driver.h), [`c3_cis_central_driver.c`](../components/c3_cis_re/c3_cis_central_driver.c), [`c3_native_iso_cig.h`](../components/c3_cis_re/include/c3_native_iso_cig.h), [`c3_native_iso_cig.c`](../components/c3_cis_re/c3_native_iso_cig.c)): pure-C BLE 5.2+ ARQ (`SN`/`NESN`/`NPI`/`CIE`/`FT`; `0 B` empty/Null PDUs & retransmissions never advance `cisPayloadCounter`), CSA#2 subevent channel hopping (`c3_bis_channel_event`/`next`), `RXDESC` hardware error filter (`0x001f` incl. `RXCRCERR 0x0008` before ARQ/CCM; ignores `RXLLIDERR 0x20`/`RXSNERR 0x40`), DLE `>= 36 B` gate before `LL_CIS_REQ`, `LL_REJECT_EXT_IND`/`LL_UNKNOWN_RSP` fast-fail disconnect, task-context TX encrypt / RX decrypt, and ESP32-C3 `FORMAT=2` runtime on `c3_rt_sched` (`Sub_Interval >= 1500 µs`, `MAXEVTIME=1`, `LAST_EMPTY=0`, per-subevent scoped `RWBLECNTL[18:19]` `NESN_DSB|SN_DSB` & `WHIT_DSB=0` restored in `cis_frame_cbk`, `CS+24[13]=!tx_sn` on `NPI=1` Nulls, leased CS slots) wired to `esp_ble_iso_cig_*` / `esp_ble_iso_chan_*` via `c3_native_iso_cig_rf_ops_t`.
  - **Host test suite** ([`test_cis_central.c`](../components/c3_cis_re/tests/test_cis_central.c), [`check_receiver_host.py`](../tools/check_receiver_host.py)): verifies Track A.2 silicon + Python `AESCCM` vectors (`C→P` & `P→C`), `AAD=0xA3` invariance, wrong-direction / tampered-MIC rejection, `0 B` passthrough & zero-length non-Null `cisPayloadCounter` invariance, LLCP round-trips against `c3_cis_parse_*`, `0x11`/`0x07` intercept filtering, 28-bit/16-bit wraparound anchor math, NACK/`RXCRCERR`/ACK+`NPI`+`CIE`/`FT=2` ARQ, and 2-way encrypted voice loopback through official `esp_ble_iso_cig_*` APIs.
- **Verification receipts (no hardware flashed)**:
  - `tools/check_receiver_host.py` (normal + ASan/UBSan): **`cis_central: PASS`** + full host suite PASS; `tools/check_iso_api.py`: **`21/21` functional PASS**.
  - ESP32-C3 RISC-V GCC 15.2.0 build (`-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_CIS_RE_CIS_CENTRAL_RF=ON`, force-linked CIS driver, ELF SHA256 `43cad5e9...`, `0x9e7e0` bytes): **0 warnings, 0 errors**.
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: **`Direct scheduler transfers {'app': 0, 'rom': 39}` PASS**.
  - `tools/check_scheduler_rt_closure.py` across all 8 CIS RT/ISR roots (`cis_evt_start_cbk`, `cis_evt_canceled_cbk`, `cis_frame_cbk`, `cis_is_node`, `cis_verify_frame`, `cis_prepared_program`, `hook_lld_con_rx_llcp_check`, `hook_llcp_tx_buf_release`): **`direct_code_placement_pass: true`**, `failures: []`, `52` reachable ELF functions (`9,920` bytes) all in `.iram`.
  - `tools/check_examples_build.py` (default-OFF `C3_CIS_RE_CIS_CENTRAL_RF=OFF`): **9/9 ESP32-C3 example builds PASS**.
- **Next step**: Live two-board Stage 1 OTA bench test (ESP32-C3 Central ↔ nRF52840 Zephyr CIS Peripheral, unencrypted then LE Secure Connections encrypted), followed by Stage 2 ASCS/BAP Unicast Client GATT integration.

## `FORMAT=2` Upfront Multi-CS `ET` Queuing for True `Max_PDU == SDU` (`T_MSS = 150 µs`) BIS Broadcaster TX (2026-12-30)

- **Status: LIVE SILICON VERIFIED ON ESP32-C3 REV v0.4 (`4,050 / 4,050` TX subevents `100.00%` clean, `skip = 0`, `miss = 0`, `ab = 0`, `late0 = 0`, `fault = 0`, `ERRORTYPESTAT = 0x00000000`, exact `T_MSS = 150.0 µs` across `120 B`, `100 B`, and `80 B` on GPIO 5 `RW_TX_ON`)** — `c3_f2_tx_probe` (scratch, outside Git) exercising production [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c) (`c3_bis_tx_bench_continuous_soak`) under `c3_rt_sched` on `/dev/cu.usbmodem13201`:
  - `RADIOPWRUPDN1 (0x60031084) = 0x00640064` (`TXPWRUP1 = 100 µs`, `TXPWRDN1 = 0`, `RXPWRUP1 = 100 µs`), `TIMGENCNTL (0x600310e0) = 0x0190012c` restored bit-for-bit (`0190012c -> 0190012c`), `RWBLECNTL` restored bit-for-bit (`0010070f -> 0010070f`), `RFTESTCNTL = 0x00000000`.
  - **`2-BIS × 3-copy, 120 B` (`bis_sp = 674 µs`, `sub = 1348 µs`)**: `ok=1200 miss=0 sk=0 ab=0 flips=199 efault=0 sfault=0`, `tx_pw_us = 624.8 µs` (`100 µs TXPWRUP1 + 524 µs` air), `tx_s2s_us = 674.0 ± 0.1 µs`, `rx_pw_us = 142.7 µs` on final slot only (`0` RX pulses on slots `0..4`).
  - **`2-BIS × 3-copy, 100 B` (`bis_sp = 594 µs`, `sub = 1188 µs`)**: `ok=1200 miss=0 sk=0 ab=0 flips=199`, `tx_pw_us = 544.8 µs`, `tx_s2s_us = 594.0 ± 0.0 µs`.
  - **`2-BIS × 3-copy, 80 B` (`bis_sp = 514 µs`, `sub = 1028 µs`)**: `ok=1200 miss=0 sk=0 ab=0 flips=199`, `tx_pw_us = 464.8 µs`, `tx_s2s_us = 514.0 ± 0.1 µs`.
  - **`1-BIS × 3-copy, 120 B` (`sub = 674 µs`)**: `ok=450 miss=0 sk=0 ab=0 flips=149`, `tx_s2s_us = 674.0 ± 0.1 µs`.
  - **`RT_SCHED` summary**: `ins=754 push=4050 end=4050 skip=0 fault=0 max_us=9/154/14`. *(Note: over-the-air CRC verification on a second BLE 5.2+ receiver at `T_MSS = 150 µs` remains a follow-up when a second C3 or receiver is attached.)*
- **Implemented**:
  - [`c3_bis_tx_driver.h`](../components/c3_cis_re/include/c3_bis_tx_driver.h), [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c): added pure-C `c3_bis_tx_compute_tight_timing()` and chronological Sequential/Interleaved `c3_bis_tx_build_batch_plan()`, `cs[16] = 1u` (`MAXEVTIME = 1`), multi-CS slot leasing (`num_bis * nse` free slots via `c3_activity_guard_acquire_standalone_slots()` with 1-slot legacy fallback), single-arbiter-node upfront `FORMAT=2` `ET` queuing (`g_tx_f2`), per-slot `dur_hus = 200u` (`EM_ET.PRIOBW = 100 µs` so `ET[k+1]` preempts `ET[k]`'s post-TX RX wait cleanly instead of skipping), scoped `TIMGENCNTL = 0x010e00f0` whenever `min_dead_air_us < 220 µs` (covering every `Max_PDU == SDU` length `1..251 B`), scoped `RWBLECNTL[18:19]` (`NESN_DSB | SN_DSB` for verbatim `CSSN[1:0]`), and CS backup/restore on teardown.
  - [`test_bis_tx_driver.c`](../components/c3_cis_re/tests/test_bis_tx_driver.c): added host unit tests covering `120 B`/`100 B`/`80 B`/`16 B` tight timing, duplicate `slot_ids` rejection, Sequential + Interleaved batch planning, 28-bit wraparound, large `225 B` `Max_PDU == SDU` (`tight_timgen == true`), and padded `Max_PDU = 225 B` / empty `0 B` PDU (`tight_timgen == false`).

## `FORMAT=3` Upfront Multi-CS `ET` Queuing for True `Max_PDU == SDU` (`T_MSS = 150 µs`) BIS Reception (2026-12-30)

- **Status: LIVE SILICON VERIFIED END-TO-END AT `Max_PDU == SDU = 120 B` (`bis_spacing = 674 µs`, `sub_interval = 1348 µs`, `T_MSS = 150 µs`, `BIG_sync = 3894 µs`, `6.11 ms` free gap per 10 ms interval)** — ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`) receiving live nRF52840 `BIG_MAX_SDU = BIG_MAX_PDU = 120U` 2-BIS stereo Interleaved (`0x01`) LC3 (`120 B`, 48 kHz / 10 ms, `pres = 10 ms`):
  - **Idle 30 s soak**: `frames=3000 PLC=0/0 dPLC=0/0 hw_u=0 sw_u=0 ph=0(-10..78) µs`, `presentation_start skip=0` (`1 µs` launch), full 3-copy recovery (`RMT_REC b0=3000/2966/34/0/0/0 b1=3000/2960/40/0/0/0 chain_late=0`, `fault=0/0`).
  - **150 s soak incl. 60 s live macOS BLE NUS console (`itvl=59`, `phy=2/2`, `dle=80/680/251/2120`)**: `astreak` delta `0` post-connect (`9 -> 9`), `plate=0`, `ov=0/0`, `hw_u=0`, `fault=0/0`, `restarts=0`, `frames=15001 PLC=3/3 dPLC=0/0` (`11,171` consecutive zero-PLC stereo frames / `112 s` spotless; `RMT_REC b0=15028/14882/144/0/2/0 b1=15028/14889/137/0/2/0`).
  - **Hardware proof (`TOTAL_TX = 0` on GPIO 5 `RW_TX_ON`)**: `c3_f3_bis_probe` V4 recorded `598/600` (`99.67%`) CRC-OK slots, `100/100` on both BIS1 and BIS2, `TOTAL_TX = 0`, `ERR_EVS = 0`.
- **Implemented**:
  - [`c3_acl_controller_rx.h`](../components/c3_cis_re/include/c3_acl_controller_rx.h), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c): leases 7 standalone CS slots (`{8, 2..7}`), automatically activates on 2M 2-BIS `nse=3` streams whenever `dead_air_us = step_us - real_air_us` is in `[135, 166] µs` (keeping padded `Max_PDU > real_pkt` streams on passive `FORMAT=29` with `TOTAL_TX = 0`), pushes `6+1` / `4+1` / `2+1` upfront `FORMAT=3` `ET`s under a single arbiter node with scoped `TIMGENCNTL (0x600310e0) = 0x010e00f0` (`PREFETCH = 240 hus`, `PREFETCHABORT = 270 hus`), `+16 hus` (`+8 µs`) `ET` shift (unshifted `phase_clock` tracking), `cs[20] = expected_wire_bytes()`, dummy tail `ET[n]` to silence last-slot `T_IFS` TX, rollback `c3_acl_controller_rx_f3_et_unbind()`, and full CS restoration on teardown.
  - [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c): clamped trailing multi-`ET` BIS `retained[]` durations to `max(desc[3], 1500u)` so trailing `ET`s do not over-extend past batch end; covered by `test_f3_et_multi_prog_retained_duration()`.
- Full hardware receipts in [`docs/reverse_engineering/bis_max_pdu_spacing_audit.md`](reverse_engineering/bis_max_pdu_spacing_audit.md#4-confirmed-silicon-solution-format3-upfront-multi-cs-et-queuing--scoped-timgencntl-max_pdu--sdu--120-b-t_mss--150-µs-2026-12-30).

## Tighter C3 BIS/ACL Margins & Adaptive Strided Dual-BIS RX (2026-12-27)

- **Status: LIVE SILICON VERIFIED (`0` steady-state `PLC_BURST`s across `64.5 s` / `>6,450` stereo frames with macOS BLE NUS `watch=ON` across `>1.5` full crystal-drift phase crossings; `bis_air=1454 hus` / `727 µs` typ over `12,942` slots, `acl_ins/acl_ends = 3.48:1` vs. `4.04:1` prior, `astreak` delta `0`, `fail` delta `0`, `plate=0`, `ov=0/0`, `hw_u=0`, `sw_u=0`, `fault=0/0`, `ph=0 µs`)** — ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`, ELF `80d460be...`) vs. live nRF52840 `Max_PDU = 205U` (`BIG_sync=5934us`, `pres=10000us`, Interleaved `0x01`, `120 B` LC3).
- **Implemented**:
  1. **Tighter per-slot BIS RX floor** ([`c3_rmt_copy_recovery.h`](../components/c3_cis_re/priv_include/c3_rmt_copy_recovery.h), [`c3_acl_protection.c`](../components/c3_cis_re/c3_acl_protection.c), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c)): lowered `C3_BIS_RX_PRE_START_HUS` `350 -> 300 hus` (`-150 µs`), `C3_BIS_RX_PUSH_MIN_LEAD_HUS` `390 -> 360 hus` (`180 µs`), and `C3_RMT_REC_COPY_DURATION_HUS` / `C3_RMT_REC_MIN_SLOT_DIST_HUS` `1900 -> 1750 hus` (`875 µs`), reducing single-CS floor by `~45 µs`/slot (`bis_air` `1502 -> 1454 hus` typ) and freeing `150 hus` (`75 µs`) from every BIS reservation.
  2. **Tighter RT scheduler ACL coexistence guards** ([`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c)): lowered `RT_BIS_NATIVE_GUARD_HUS` `1400 -> 900 hus` (`450 µs`) and `RT_BIS_AFTER_ACL_GUARD_HUS` `1800 -> 1600 hus` (`800 µs`), freeing `+850 hus` (`+425 µs`) of clean ACL coexistence headroom per `10 ms` interval (`acl_ins/acl_ends` improved from `4.04:1` to `3.48:1`). Kept `RT_BIS_OPP_GUARD_HUS = 2600 hus` (prevents ADV splicing into Gap #1) and confirmed via live A/B that `c3_rt_sched_should_wait_gap_acl()` requires `4200 hus` (`3400 hus` reproduced `59`-frame `ch=1/0 rf=0/0` `B1c0` skips; restoring `4200 hus` eliminated them completely across `>6,450` steady-state frames).
  3. **Adaptive strided 3-slot dual-BIS RX + 2-slot `chain_partner` fallback** ([`c3_rmt_copy_recovery.c`](../components/c3_cis_re/c3_rmt_copy_recovery.c), [`c3_acl_protection.c`](../components/c3_cis_re/c3_acl_protection.c), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`test_rmt_copy_recovery.c`](../components/c3_cis_re/tests/test_rmt_copy_recovery.c)): generalized `c3_rmt_ilv_*` to arbitrary chronological `{3, 4, 6}`-slot dual-BIS schedules and added `build_strided_dual_batch()` fallback (Interleaved `[B1c0,B1c1,B2c2]` / `[B1c0,B2c1,B2c2]`, Sequential `[B1c0,B1c2,B2c1]` / `[B1c0,B1c2,B2c2]` / `[B1c0,B2c0,B2c2]`, plus `NSE==2` 2-slot `chain_partner`) for tight commercial `Max_PDU == SDU` broadcasts (`120 B` / `674 µs` and `80 B` / `514 µs`; host-verified, live tight-stream OTA pending).
- [Validation details](validation.md#tighter-c3-bisacl-margins--adaptive-strided-dual-bis-rx-2026-12-27).

## Deterministic Hardware-Timed I2S Launch & Zero-Phase Convergence (`ph -> 0 µs`) (2026-12-26)

- **Status: LIVE SILICON VERIFIED (`1 µs` peak-to-peak startup jitter across 6 consecutive boots, `skip=0`, steady-state `ph` centered at `-0.4 µs` / `-2..0 µs` across 60 s `watch=ON` soak with `dPLC=0/0`, `hw_u=0`, `sw_u=0`, `fault=0/0`)** — ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`, ELF `66168686...`) against untouched nRF52840 `Max_PDU = 225U`.
- **Implemented**:
  - **Preemption-free hardware-timed launch** ([`c3_bis_pcm_output.c`](../components/c3_cis_re/c3_bis_pcm_output.c)): pre-stages I2S + GDMA via stock public `i2s_channel_preload_data()` + `i2s_channel_enable()` while holding `tx_slave_mod=1` so zero samples leak before `target`, pauses `tx_start=0` + latches master mode, then triggers `I2S0.tx_conf.tx_start = 1` from an on-demand one-shot `IRAM_ATTR` `gptimer` ISR (`intr_priority=2`, strictly below BLE/Flat-RT priority `3`, zero interrupt masking, immediately freed after launch; `1 µs` trigger window, `+2..+3 µs` from `target`).
  - **Hardware-EOF phase measurement & closed-loop PI+FF phase servo** ([`c3_bis_playout_model.h`](../components/c3_cis_re/priv_include/c3_bis_playout_model.h), [`c3_bis_playout_model.c`](../components/c3_cis_re/c3_bis_playout_model.c), [`c3_bis_pcm_output.c`](../components/c3_cis_re/c3_bis_pcm_output.c)): timestamps GDMA `desc[1]` EOF inside `IRAM_ATTR` `sent()`, subtracts ISR→task wakeup/`memcpy` latency, adds the measured `52 µs` (~2.5-sample) ESP32-C3 I2S TX AFIFO/serializer pipeline lead, and runs an overdamped 200 ms PI+FF phase servo (`Kp=1.0`, `Ki=0.20`, `±15 ppm/step` slew, bumpless RF `ff_ppm` handoff) driving DOUT phase smoothly to `0 µs` (or `trim_us`).
- [Validation details](validation.md#deterministic-hardware-timed-i2s-launch--zero-phase-convergence-2026-12-26).

## BLE CIS Feasibility Audit & Pre-PoC Silicon Gates + BIS `Max_PDU == SDU` Spacing Audit (2026-12-26)

- **BLE CIS Feasibility Verdict: CONDITIONAL GO (C3 ↔ nRF52840: GO; C3 Central → Commercial LE Audio Headphones: CONDITIONAL GO; Commercial Phone/PC Central → C3 Peripheral: NO-GO general)** — read-only static RE (`esp32c3_rev3_rom.elf` + `libbtdm_app.a`) + two-board live silicon RF gates (ESP32-C3 rev v0.4 ↔ nRF52840 raw 2M `NRF_RADIO`) + live 160 MHz HW-AES CCM benchmark; zero production C changes. Full receipts in [`docs/reverse_engineering/cis_feasibility_audit.md`](reverse_engineering/cis_feasibility_audit.md):
  - **Byte 0, `SN`/`NESN`, `150 µs` turnaround, `MAXEVTIME=1` at `124 B`:** `TXDESC+2` passes `b7,b6(NPI),b5,b4(CIE),b1:b0(LLID)` verbatim (`0xFF → 0xF3`, `0x40 → 0x40`, `0x50/0 B → 0x50/0 B`); `CS+24[12]`=`NESN`, `CS+24[13]`=`SN`, `CS+24[14]`=`LAST_EMPTY` (`0x11, len=0`). `FORMAT=3` auto-ACKs `LLID=00` at `150 µs` when a `CIS Null` descriptor is pre-staged. `MAXEVTIME=1` (`625 µs`) never truncates the 1st exchange even at `124 B + 150 µs + 84 B = 1,070 µs` (`CRC=1`, `rxcnt=1`, `rx2=0`; `MAXEVTIME=2` caused a runaway 2nd `124 B` TX). Short `< 625 µs` `FORMAT=2` Null exchanges require `SN`/early-abort handling when `CIE=1` or NACKed.
  - **`EM_BLE_CS` `SK`/`IV_ACL` & HW-AES CIS CCM:** `r_lld_con_enc_key_load` (`0x4001cc92`) stores `SK` at `CS+44..59` already reversed to **NIST FIPS-197 MSByte-first** (pass directly to `aes_hal_setkey`), and `IV_ACL` at `CS+60..67` in BLE LSByte-first. Live `IV_CIS` CCM (`AAD = hdr0 & 0xA3`, `C→P` & `P→C`) matched Python `cryptography.AESCCM` bit-for-bit (`52.5 µs` @ `120 B`).
  - **LLCP & `Sub_Interval` floor:** Encrypted `36 B` `LL_CIS_REQ` + `0x1F..0x22` RX are workaroundable via 4 `r_ip_funcs_p` hooks (`0x4e4`, `0x394`, `0x368`, `0x0f8`). C3 Central chooses `Sub_Interval >= 1.5 ms` in `LL_CIS_REQ`; C3 Peripheral's `~420–450 µs` dead-air floor (`~1,150–1,450 µs` `Sub_Interval`) blocks commercial Centrals packing to `T_MSS = 150 µs`.
- **BIS `Max_PDU = 225` Margin & `Max_PDU == SDU` (`120 B`) Audit** — full breakdown and live OTA receipts in [`docs/reverse_engineering/bis_max_pdu_spacing_audit.md`](reverse_engineering/bis_max_pdu_spacing_audit.md):
  - Confirmed `BIG_MAX_SDU = BIG_MAX_PDU = 225U` on nRF52840 (`mac-bis-output`) is the sole artificial BIG timing padding for ESP32-C3 (`bis_spacing = 1,094 µs`, `570 µs` dead air vs. `422 µs` single-CS floor; `start_locked()` already uses `C3_BIS_RX_PRE_START_US = 175u`).
  - Live temporary `Max_PDU = 120U` (`bis_spacing = 674 µs`, `150 µs` dead air) OTA against unmodified `examples/bis_player` proved: 6-slot `3f` rejected at `dist < 1900 hus` → degraded to 3-slot `BIS1` (`planned=07`) + single-slot `BIS2 c2` (`rx_ev=12439`, `good=6227/6208`, `copy=6213/14/6208`, zero recovery on `BIS2`, `fault=0/0`), while late `BIS2 c2` arrival tripped `too_late_for_start` (`lead_hus < 20000u`) and deadlocked audio at `frames=0`. Restored nRF52840 to `225U` and verified clean lock (`BIG_sync=6414us`, `presentation_start ... skip=0`).
- [Validation details](validation.md#ble-cis-feasibility-silicon-gates--bis-max_pdu--sdu-ota-audit-2026-12-26).

## Interleaved (`0x01`) + BLE Console ACL Starvation Fix & DLE `80/680` Hardening (2026-12-26)

- **Status: LIVE SILICON OTA VERIFIED (`0` steady-state `rf=0/0` `PLC_BURST` drops and `0` `astreak` delta over `73.4 s` / `>7,300` stereo frames with macOS BLE NUS `watch=ON` + periodic `status` TX; `phy=2/2`, `dle=80/680/251/2120`, `itvl=59`, `acl_ins/acl_ends = 4.04:1`, `fault=0/0`, `ov=0/0`, `plate=0`, `hw_u=0`, `sw_u=0`, `restarts=0`)** — ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`, ELF `788fadad...`) receiving nRF52840 Interleaved (`0x01`) 2-BIS (`bis_spacing=1198 µs`, `sub_interval=2396 µs`, `10 ms` PD). Step 3 (tail-sliced interleaved batch `[B2c0, B1c1, ...]`) was skipped because Steps 1 & 2 already eliminated steady-state `rf=0/0` drops and ACL starvation completely.
- **Root causes fixed**:
  1. **DLE `80/680` negotiation** ([`examples/bis_player/main/main.c`](../examples/bis_player/main/main.c), [`examples/auracast_speaker/main/main.c`](../examples/auracast_speaker/main/main.c)): logged `ble_gap_set_prefered_le_phy` / `ble_gap_set_data_len` return codes and added bounded retry (`dle_tries < 3`, `500 ms` spacing) triggered after `BLE_GAP_EVENT_DATA_LEN_CHG` / `BLE_GAP_EVENT_PHY_UPDATE_COMPLETE` whenever `max_tx_octets > 80 || max_tx_time > 680`. Confirmed `try=1 rc=0` reliably transitions macOS from `251/2120` to `dle=80/680/251/2120`.
  2. **Early-`rearm()` / Gap #2 ACL starvation loop** ([`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c)): extended `c3_rt_sched_cutoff_t` (`wait_is_acl`, `wait_dur_hus`, `wait_start_hus`), added `IRAM_ATTR` `c3_rt_sched_should_wait_gap_acl()` and `c3_rt_sched_acl_skip_streak()`, made `stream_poll()` wait instead of displacing an ACL sitting cleanly in Gap #2 of interval `N` (`gap_to_bis >= max(wait_dur, acl_max_evt_slots*1250+100) + 3600 hus`) when Interleaved rearms early (`~7–8 ms` before `N+1`), and allowed no-defer interleaved `c0_pair` once `acl_skip_streak >= 2` so mid-interval Gap #2 phases execute and reset the streak well before `acl_defer_max=8`. Covered by `test_early_rearm_gap2_acl_coex()` in [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c).
  3. **Interleaved BLE advertising discovery** ([`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c)): lowered `adv_overlap` 4-copy fallback threshold from `span6 > 15000` to `span6 > 12500 hus` (`6.25 ms`), since `6`-copy Interleaved (`13880 hus` + `±2600 hus` guards) left only `920 hus` for 3-channel BLE ADV; restored instant 1st-scan discovery/reconnect without affecting connected intervals.
  4. **Trimmed RX pre-start & Gap #2 wake margin** ([`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c)): centralized `C3_BIS_RX_PRE_START_HUS = 350u` (`-175 µs`, incl. `c3_bis_clock_acquire()` target), lowered `rec_lead` (`3950 -> 3500 hus`, secondary `3700 -> 3400 hus`), and raised `c3_rt_sched_should_wait_gap_acl()` post-ACL margin (`3600 -> 4200 hus`). Live silicon (`1f5527e6...`, `58 s` `watch=ON` against nRF52840 `MaxPDU=225` / `bis_spacing=1094 µs` + paired Sony WH-CH730N): cut `bis_air` from `1646` to **`1502 hus` (`751 µs`, `-72 µs`/slot)** with `astreak` delta `0`, `fail` delta `0`, `acl_ins/acl_ends = 3.99:1`, `dPLC=0/0` over the last `37 s`, `ov=0/0`, `plate=0`, `fault=0/0`.
  5. **Idle ADV `4-copy` early-rearm horizon bug** ([`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`examples/bis_player/main/main.c`](../examples/bis_player/main/main.c)): removed the `s->count == 6u` restriction from the early-rearm `horizon` check (`(anchor_lead < 20000u) ? (20000u + anchor_lead) : (20000u + lead)`) that previously failed `4-copy` Interleaved fits 100% of the time on ADV-overlapping intervals and collapsed `~7.4%` (`223/3002`) of idle frames into 1-copy `c0_pair` (zero RF recovery); raised the `adv_overlap` 4-copy threshold to `span6 > 13500u` (keeping full 6-copy on `MaxPDU=225` `span6=12840 hus` alongside 1-channel ADV `channel_map=0x01`) and slowed idle BLE console advertising to `300–400 ms` (`480..640`). Live `65 s` idle verification (`b5897364...`, no BLE console connected, Sony WH-CH730N paired on nRF52840): `RMT_REC` rose from `92.6%` to **`100.0%`** (`3001/3000` at 30 s with `PLC=0/0`, `6003/6001` at 60 s recovering `130` ambient RF blips), **`0` C3-side/`adv=1` drops**, and macOS BLE discovery succeeded in `2.21 s` on the 1st scan. *(The only 3 `PLC_BURST`s in `60 s` — `f=5512, 5516, 5520`, `+40 ms` spacing, `both=1 rf=1/1 late=0/3 acl=0 adv=0` — came from nRF52840 preempting whole BIG TX events on Sony's `38.75 ms` `latency=0` ACL.)*
- [Validation details](validation.md#interleaved-0x01--ble-console-acl-starvation-fix--dle-80680-hardening-2026-12-26).

## Interleaved (`0x01`) 2-BIS Stereo Reception in Flat-RT Receiver (2026-12-26)

- **Status: LIVE SILICON OTA VERIFIED END-TO-END (`99.96%` clean across `7,258` stereo frames incl. macOS BLE ACL connect + console TX; `copy=14477/31/5`, `hw_u=0`, `sw_u=0`, `fault=0/0`, `restarts=0`, `plate=0`, `ov=0/0`, `BIG_sync=7038us`, `pres=10000us`)** — nRF52840 SoftDevice broadcaster (`mac-bis-output`, `CONFIG_ISO_PACKING_INTERLEAVED=y`, `MAC_BIS_PRESENTATION_DELAY_US=10000U`, 2-BIS 48 kHz / 10 ms / 120 B, `MaxPDU=251` → `bis_spacing=1198 µs`, `sub_interval=2396 µs`, `+8 dBm`) → ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`, ELF `45bcc1df...`). All host/API/`9`-example/`19`-root IRAM closure gates PASS; sequential `0x00` paths preserved untouched.
- **Implemented**:
  - [`c3_rmt_copy_recovery.h`](../components/c3_cis_re/priv_include/c3_rmt_copy_recovery.h), [`c3_rmt_copy_recovery.c`](../components/c3_cis_re/c3_rmt_copy_recovery.c): added pure-C `IRAM_ATTR` interleaved chronological slot state machine (`c3_rmt_ilv_state_t` / `c3_rmt_ilv_*`) supporting both 6-slot (`3+3`: `[B1c0, B2c0, B1c1, B2c1, B1c2, B2c2]`) and 4-slot (`2+2`: `[B1c0, B2c0, B1c1, B2c1]`) batches with independent per-BIS early win/cancel (suppressing redundant cancel/counter work on `last_slot` wins), `slot 0` late-skip handling, `c3_rmt_ilv_on_slot_cancel()` for `PREP_LATE`/arbiter cancels, and per-slot RMT deadline hop tags.
  - [`c3_backing_observation.h`](../components/c3_cis_re/priv_include/c3_backing_observation.h), [`c3_coex_probe.c`](../components/c3_cis_re/c3_coex_probe.c): added `c3_coex_bis_seq_rearm_prepare()` pre-staging the 15-entry upper-triangular (`0 <= from < to < 6`) EM transition matrix via existing strict `before_words`/`after_words` `c3_bis_isr_rearm_prepare()`/`apply()`.
  - [`c3_acl_protection.c`](../components/c3_cis_re/c3_acl_protection.c): extended `c3_acl_protection_selection()` to validate interleaved `4`-slot and `6`-slot stereo batches (`dist in [1900, 10000] hus`, span `<= 20000 hus`) and wide single-BIS 3-copy batches (`sub_interval_us <= 5000 µs`); confirmed 2-slot `c0_pair` accepts tight `1900 hus` (`950 µs`) spacing.
  - [`c3_acl_controller_rx.h`](../components/c3_cis_re/include/c3_acl_controller_rx.h), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`c3_sync_probe.c`](../components/c3_cis_re/c3_sync_probe.c): detected interleaved dual-BIS from `BIGInfo` (`bis_spacing_us < nse * sub_interval_us && sub_interval_us >= 2 * bis_spacing_us`, logging `sub_us`, `bis_sp_us`, and `pack=seq|ilv` on discovery), wired interleaved 6/4-slot batch generation (no sequential fallthrough when `!bis2_three_copy`), per-slot defer/should-run/cancel/EM-switch/per-BIS cancel dispatch (preserving fail-closed `canceled()` ownership guards), symmetric dual-record `reported()`/`node_absent()`/`rearm()`/`cleanup()` (including `started[0]==false, skipped_all[0]==true, started[1]==true` and guarded `observe_phase_for(0u)`), and interleaved `c0_pair` (`batch[1]` = `B2c0`, trying no-defer fit before ACL deferral) + `2+2` slicing in `stream_poll()`. Also fixed a pre-existing IRAM placement leak (`expected_wire_bytes()` -> `IRAM_ATTR`, `stream_crypto_enabled` -> `DRAM_ATTR`).
  - [`test_rmt_copy_recovery.c`](../components/c3_cis_re/tests/test_rmt_copy_recovery.c), [`test_big_control.c`](../components/c3_cis_re/tests/test_big_control.c): added host unit tests covering interleaved `6`/`4`/`2`-slot (`1900 hus` `c0_pair`) and wide `3`-slot protection, all 8 interleaved recovery/cancel/all-skipped paths (incl. `last_slot` win without `early_cancels`, `PREP_LATE` cancel on final BIS2 slot, BIS1 all-late + BIS2 win), 15-entry non-adjacent EM rearm jumps (`0 -> 3 -> 5`), and `BIG_Control_Offset` (`NSE * Sub_Interval` for interleaved vs `Num_BIS * BIS_Spacing` for sequential, already implemented in `c3_big_control.c`).
- **Scope & limits**: Applies to the active flat-RT receiver (`c3_acl_controller_rx` + `c3_rt_sched` used by `bis_player` and `auracast_speaker`) when adjacent subevents satisfy `bis_spacing_us >= 950 µs` (`1900 hus`). The legacy stock-overlay `c3_rx_param_probe.c` remains sequential-only. [Validation details](validation.md#interleaved-0x01-2-bis-stereo-reception-in-flat-rt-receiver-2026-12-25).

## BIS RX vs. macOS ACL Connect & BLE Console TX Hardening (2026-12-25)

- **Status: significantly improved and stable (`4/4` macOS connects `reason=531`, `0` supervision timeouts, `0` steady-state ACL overruns, `0` `rt_arb_insert` refusals, `0` `PREP_LATE`, `68.4 s` zero-PLC window in `mcap=1` trial; occasional single-channel `len=1` PLCs remain on `CONNECT_IND` and `4`-copy Gap-#2 BIS2 slots)** — ESP32-C3 v0.4 (`/dev/cu.usbmodem13201`, `examples/bis_player`, ELF `2a27c54d...`) vs. live nRF52 2-BIS 48 kHz / 10 ms stereo broadcast + macOS CoreBluetooth BLE NUS console.
- **Step 1 telemetry & static RE findings**:
  - Confirmed in `libbtdm_app.a(lld_con.o:r_lld_con_evt_time_update)` that `EM_BLE_CS->MAXEVTIME` (`CS+32`) and `MINEVTIME` (`CS+30`) are in `625 µs` (`1250 hus`) slots and written only on param/PHY/DLE updates (`~110` slots = `68 ms` at `itvl=59`), allowing uncapped `MD=1` chaining (`acl_air` up to `7,098 hus` = `3.55 ms`, `ov=5/670` under macOS `phy=2/2`, `dle=251/2120`).
  - Confirmed `bis_player` has `CONFIG_BT_NIMBLE_NVS_PERSIST` unset and zero runtime NVS writes; deferred `auracast_speaker` NVS volume saves while concurrent BIS RX is active.
  - Confirmed `ins=0/0/0/0`, `hold=0`, `plate=0`, `aprio=0 (max=31..32)`, `pd=3`: steady-state drops were dominated by `stream_poll()` downgrading deferred intervals from 6-copy to 1-copy `c0_pair` (`89.9%` 3-copy retention) plus uncapped `acl_air` (`3.55 ms`) and `aclose` (`lead < 3500 hus`).
- **Implemented**:
  - [`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c): added `c3_rt_sched_drop_diag_t` / `c3_rt_sched_get_drop_diag()`, asymmetric `RT_BIS_AFTER_ACL_GUARD_HUS = 1800u` (`900 µs`, vs. `1400u` `BIS -> ACL`), `c3_rt_sched_set_acl_max_evt_slots()` + dynamic `CS+32`/`CS+30` (`MAXEVTIME`/`MINEVTIME`) capping in `rt_prog_push_body()` (skipping `CONNECT_IND` `NODE_DUR >= 12000 hus`, restoring pre-callback on `end`/`skip`/`push-fail`), and `prog_delay`-derived `acl_close` threshold (`(prog_delay + 1) * 625 + 300 = 2800 hus`).
  - [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c): kept `6`-copy -> `4`-copy no-defer first (so Gap #2 ACLs execute and keep `lld_con` drift windows small), then run **full `6`-copy (`3+3`)** when ACL is deferred (`98.6%` 3-copy retention vs. `89.9%` baseline).
  - [`examples/bis_player/main/main.c`](../examples/bis_player/main/main.c), [`controller_stream_audio.c`](../examples/bis_player/main/controller_stream_audio.c), [`examples/auracast_speaker/main/main.c`](../examples/auracast_speaker/main/main.c): added `BLE_GAP_EVENT_DATA_LEN_CHG`/`PHY_UPDATE_COMPLETE` tracking + `DROP` logging, explicit `2M PHY` + `80 B / 680 µs` DLE request, `acl_defer_max = 5/6/8`, `acl_max_evt_slots = 2`, and deferred `auracast_speaker` NVS volume saves during BIS RX.
  - [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c): added `test_acl_coex_guards_maxevt_and_drop_diag()` covering asymmetric guards, `acl_defer_max=4`, barrier/`PREP_LATE`/overrun accounting, `MAXEVTIME`/`MINEVTIME` static+dynamic cap & restore, `CONNECT_IND` exemption, and dynamic `acl_close`.
- **Remaining limitations**: Initial macOS `CONNECT_IND` still opens a `10.77–12.5 ms` `WinSize` RX window (`acl_air = 6.0–6.6 ms`) that physically blocks 1 overlapping 10 ms BIS frame on single-radio silicon; steady-state `4`-copy Gap-#2 frames leave BIS2 with 1 copy (rare single-channel `len=1` PLCs under ambient 2.4 GHz RF noise). [Validation details](validation.md#bis-rx-vs-macos-acl-connect--ble-console-tx-hardening-2026-12-25).

## Live Two-Board C3-to-C3 Auracast 2-BIS Stereo `1 kHz` LC3 Audio (2026-12-24)

- **Status: WORKING END-TO-END LIVE ON SILICON — occasional single-frame dropouts still audible (NOT completely eliminated yet)** — Board 2 (`/dev/cu.usbmodem13401`, `tx_bis`, `FORMAT=2`) broadcasts 2-BIS stereo **48 kHz / 10 ms / 100 B** pre-encoded `1 kHz` sine LC3 (`0x433342`, `41 B` BASE + dynamic `BIGInfo` ACAD), and Board 1 (`/dev/cu.usbmodem13201`, `examples/bis_player`, continuous flat-RT steered to `4404034`) locks in `~1.5–2.1 s` and plays continuously with **`hw_u=0 sw_u=0`** I2S underruns and **0 restarts**.
- **Key fixes**:
  - Broadcaster ([`c3_bis_tx_driver.h`](../components/c3_cis_re/include/c3_bis_tx_driver.h), [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c)): 2-BIS timing set to `sub_interval_us = 1100u, bis_spacing_us = 3300u`, `tx_pwr_idx = 8u` (`0 dBm`), 1-slot ISR-chain deferral (`g_tx_deferred_elt`), distinct fault codes (`0x20..0x60`), and `min_lead_hus`/`late_push`/`deferred_cnt` telemetry (`TX_LEAD b0=[1831/870/870] b1=[867/870/869] late=[0/0/0|0/0/0] ok=8999 sk=0 inj=56`; `LC3_1KHZ_DIFF_8_9=0`). Wider `1250/3750 µs` (`inj=7`) and `1400/4200 µs` (`inj=0`) starved `PerAdv` `BIGInfo` injection under `RT_BIS_NATIVE_GUARD_HUS=1400` + `RT_BIS_OPP_GUARD_HUS=2600`.
  - Receiver recovery ([`c3_acl_controller_rx.h`](../components/c3_cis_re/include/c3_acl_controller_rx.h), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c)): added dynamic `rmt_rec_rx_deadline_us()` (`clamp((11+wire)*4+86, 250, 580)` → `530 µs` for 100 B, keeping 120 B at `580 µs`), lowered `lead_ok` floor `440 -> 390 HUS` (`195 µs`, `+40 HUS` above native `350 HUS` push floor), gated `adv_overlap` 4-slice downgrade on `span6 > 15000 HUS` (keeping 3+3 copies on `1100/3300 µs`), and added `c3_acl_controller_rx_get_rmt_rec_stats()` / `c3_acl_controller_rx_get_isr_chain_late()` logged with the periodic `acl_stereo_audio` summary in [`controller_stream_audio.c`](../examples/bis_player/main/controller_stream_audio.c).
- **Dropouts progression (`15 s` = `1,500` stereo frames)**: `150` bursts in `18.4 s` (`8.1/s`, `1000/3000 µs, pwr=0`) → `8` bursts (`0.53/s`, `580 µs`, `c2=0` dead) → `4` bursts (`0.27/s`, `500 µs`) → **`1` burst in first `15 s` / `4` in `18.5 s` (`530 µs + 390 HUS + 6-slice`, `b0=1499/1425/54/19/0/15`, `b1=1498/1457/7/33/1/34`, `chain_late=0`, `hw_u=0 sw_u=0`, `fault=0`)**. Remaining work: occasional single-frame dropouts are still audible (notably `b1` `late=34` vs `b0` `late=15`). [Validation details](validation.md#live-two-board-c3-to-c3-auracast-2-bis-stereo-1-khz-lc3-audio-format2-2026-12-24).

## `c3_bis_tx_driver` `FORMAT=2` Migration & `BLE_DIAGSTAT bank=0x3f` RF Probe (2026-12-24)

- **Committed baseline**: `73bd200` (12 verified IEEE 802.15.4 + RE files).
- **`FORMAT=2` migration complete** ([`c3_bis_tx_driver.h`](../components/c3_cis_re/include/c3_bis_tx_driver.h), [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c), [`test_bis_tx_driver.c`](../components/c3_cis_re/tests/test_bis_tx_driver.c)): switched BIS TX to `FORMAT=2` (`cs[2]=0x0005` for 2M, `cs[13]=0x0010`, `RFTESTCNTL=0`, `C3_BIS_TX_ABORT_MARGIN_US=400` watchdog only, `ok = (frame_status != 4u && !abort_fired)`). All **6/6** verification gates PASS. Next: C3-to-C3 Auracast OTA soak.
- **`bank=0x3f` (`0x60031054`) 3-bit decode CLOSED NO-GO for `127 B` RX**: `bits[5:0]` is a 6-bit `±1`-stepping, `mod 64`-wrapping baseband monitor (drifted `+2` LSBs between runs: `57.1..57.5` → `59.1..60.5`, swinging only `±1..1.5` LSBs at `250 kHz` on `PAT_0F`), not a hard-sliced 2 Mbps bitstream. `F25`/`F127` Mode B decode failed (`no_sfd best=18..27`, `F127 squelch timeout`), and `GPIO_LC_DIAG0..2` stayed stuck (`e=[0,0,0], h=[4096,0,4096]`). [Validation details](validation.md#ble_diagstat-bank0x3f-3-bit-waveform-decode--f25f127-mode-b-test-2026-12-24).

## Alternative Long-Frame (>25 B / 127 B) IEEE 802.15.4 TX Paths & `FORMAT=28` Closure (2026-12-24)

- **Status: TWO unbounded 127 B TX paths CONFIRMED GO on ESP32-C3 v0.4; `FORMAT=28` definitively closed NO-GO** (two-board OTA, `13401` TX -> `13201` RX, temporary `/tmp/c3_longtx_re` probes, zero tracked C changes):
  1. **`FORMAT=28` (`TXTEST`) `act_id=0` `0x00..0x0F` sweep (NO-GO)**: 16/16 nibbles emitted hardware DTM patterns (`0=PRBS9, 1=0x0F, 2=0x55, 3=PRBS15, 4=0xFF, 5=0x00, 6=0xF0, 7..F=0xAA`), never `EM[TXDATAPTR]`. Confirms `c3_bis_tx_driver.c` must migrate to `FORMAT=2`.
  2. **`FORMAT=2` + `INFINITETX=1` dynamic EM ping-pong (GO)**: `RFTESTCNTL[14]/[8:0]/[15]` all work on `FORMAT=2` (`TXLENGTH=400` -> `1745 µs`, `INFINITETX=1` -> `3105 µs`). Overwriting `adv_buf[0..39]` **`512 µs` post-`RW_TX_ON` rise** dynamically arrived on `13201` (`AA=0x5A3CC3A5, hdr=0x02, len=32, h=d0d1..df, tail=aaaaa5c33c5a0220`), proving dynamic EM re-fetch on Pass 1+ wrapping at `td_len <= 255 B` (enables unbounded / `127 B` hardware GFSK 2M TX).
  3. **FE NCO direct MSK (`0x60006040`/`0x60006050`, GO)**: Pure APB MMIO (`fine=1`, `39.0625 kHz/LSB`, `±13 = ±507.8 kHz`, `80 cyc/bit` `IRAM_ATTR` loop). Achieved `cerr=0, lqi=255, rssi=-29..-30 dBm` for `25 B` @ `2450 MHz`, `127 B` (`4,256 µs`, `cyc=680,968`, opening `cerr=0`), **and `+2.0 MHz` offset synthesis -> `2452 MHz` (`CH23`, `6/6` `cerr=0/1, lqi=255`)** unlocking all 16 IEEE 802.15.4 channels (`11..26`). Cleanly restored all `0x60006xxx` registers (`st=0, fault=0`).
  4. **`dactrig` / `0x60033d90` static audit**: Written only once across `libphy.a`, `librftest.a`, and `libbtdm_app.a` (`0x000c2040` in `mac_init`); no `<=4 MS/s` divider exposed.
- [Validation details](validation.md#alternative-long-frame-25-b--127-b-ieee-802154-tx-paths--format28-closure-2026-12-24)

## BIS Broadcaster Phase 3 Continuous 3-Copy + Ping-Pong TX (2026-12-24)

- **Status: ⚠️ `FORMAT=28` blocker uncovered during C3-to-C3 OTA (`2026-12-24`)** — scheduler/ping-pong soak PASSED (`ce76d754...`, `SOAK_1BIS ok=599`, `SOAK_2BIS ok=1196`, `skipped=0, efault=0, sfault=0`), **but** live two-board OTA proved `FORMAT=28` (`TXTEST`) always emits hardware DTM patterns (`0=PRBS9, 1=0x0F, 2=0x55, 4=0xFF, 8/15=0xAA`) and **never** reads `EM[TXDATAPTR]`. Next step: migrate [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c) TX from `FORMAT=28` to **`FORMAT=2`** (which transmitted exact arbitrary EM payloads on C3 v0.4, auto-ended without `RFTEST_ABORT`, and passed `hdr0` bits `[5:4]` and `[1:0]` verbatim while masking `[3:2]`), then run C3-to-C3 Auracast OTA soak.
- **Implemented** ([`c3_bis_tx_driver.h`](../components/c3_cis_re/include/c3_bis_tx_driver.h), [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c), [`test_bis_tx_driver.c`](../components/c3_cis_re/tests/test_bis_tx_driver.c)):
  - Added pure-C `c3_bis_tx_subevent_anchor()` (incl. 28-bit HS wraparound) and `c3_bis_tx_engine_next_subevent()` ping-pong cursor/underrun helpers.
  - Replaced single-node ISR chaining with fixed 12-node ping-pong pre-queuing (`g_tx_nodes[2][2][3][9]`, `432` B static DRAM, zero heap) and `sub_interval_us = 1600`, `bis_spacing_us = 4800`, wired `on_sdu_queued` in `c3_bis_tx_driver_register_broadcaster_ops()`, and added `c3_bis_tx_bench_continuous_soak()`.
- **Silicon soak receipts** (alongside live NimBLE ExtAdv + PerAdv): `SOAK_1BIS` `ok=599 skipped=0 flips=199 efault=0 sfault=0`, `SOAK_2BIS` `ok=1196 skipped=0 flips=199 efault=0 sfault=0`, `RT_RETIRE` `ok=1 ins=3112 push=1853 end=1853 skip=0 fault=0 max_us=60/60/79`. [Validation details](validation.md#bis-broadcaster-phase-3-continuous-3-copy--ping-pong-silicon-soak-2026-12-24).

## Experimental IEEE 802.15.4 software PHY/MAC & official ESP-IDF API (2026-12-24)

- **Status: opt-in default-OFF (`CONFIG_C3_IEEE802154_ENABLE=n`) — post-review fixes applied, Gate A2 (`len > 0` `CRC_ERR` EM retention) CONFIRMED, **`FORMAT=2` TX** switched in, and two-board C3-to-C3 Mode A OTA PASSED (`11/12` frames `5/18/20/25 B`, `crc_err=0`)** on ESP32-C3 v0.4 (`13401` TX -> `13201` RX, `i154_bench` ELF `eb9f310e...`, Gate A ELF `5e35b136...`). *`FORMAT=28` `INFINITETX=1` EM ping-pong (Gate C) is NO-GO; single-shot TX is capped at `25 B` PSDU (`248 B` encoded on `FORMAT=2`). Absolute `+df`/`-df` polarity vs. standard IEEE 802.15.4 silicon still awaits an external 802.15.4 radio.*
- **Implemented**:
  - **Phase 0 API & audit**: `CONFIG_C3_IEEE802154_ENABLE` / `CONFIG_C3_IEEE802154_BENCH_PROBES` in [`Kconfig`](../components/c3_cis_re/Kconfig) and [`CMakeLists.txt`](../components/c3_cis_re/CMakeLists.txt) exporting pinned IDF `components/ieee802154/include`; [`tools/check_ieee802154_api.py`](../tools/check_ieee802154_api.py) + [`tools/ieee802154_api_coverage.json`](../tools/ieee802154_api_coverage.json) (`51/18/69` PASS).
  - **Phase 1 pure-C core**: [`c3_i154_phy.h`](../components/c3_cis_re/include/c3_i154_phy.h) / [`c3_i154_phy.c`](../components/c3_cis_re/c3_i154_phy.c) (Table 12-1 LUT, CRC-16-CCITT, `+df`/`-df` MSK TX encoder, differential 31-bit MSK-domain correlator with min pairwise Hamming distance `13` for Mode A & Mode B 1×/4× OSR, even channels `12..26`), [`c3_i154_mac.h`](../components/c3_cis_re/include/c3_i154_mac.h) / [`c3_i154_mac.c`](../components/c3_cis_re/c3_i154_mac.c) (8×128 B static RX pool, PIB, pending tables, frame filter), and [`test_i154_phy_mac.c`](../components/c3_cis_re/tests/test_i154_phy_mac.c) (ASan/UBSan PASS).
  - **Phase 3a `C3_RT_I154` & radio driver**: Added `C3_RT_I154`, `c3_rt_i154_hooks_t`, `i154_programs` exclusive tracking, and unconditional `RFTESTCNTL=0` / `WHIT_DSB=0` hygiene on end/skip in [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c); implemented [`c3_i154_radio.c`](../components/c3_cis_re/c3_i154_radio.c) (using silicon-confirmed `rxdesc_check(0u)`), [`c3_i154_api.c`](../components/c3_cis_re/c3_i154_api.c), and [`c3_i154_unsupported.c`](../components/c3_cis_re/c3_i154_unsupported.c).
  - **Phase 4 example**: [`examples/i154_bench`](../examples/i154_bench/main/main.c) (uses only `<esp_ieee802154.h>`), added to [`tools/check_examples_build.py`](../tools/check_examples_build.py) (`9/9` builds).
- **Silicon receipts**: [Validation details](validation.md#ieee-802154-software-phymac-official-api--silicon-bench-gates-ad-2026-12-24).

## BIS Broadcaster RF foundation (`FORMAT=28` TX + `BIGInfo` ACAD) & RE docs (2026-12-24)

- **Status: host-verified, C3-compiled, and Phase 1 Silicon Gates #1–#5 executed on-chip on ESP32-C3 v0.4** (`/dev/cu.usbmodem13201`, controller `[51d9dfd]`, ELF `c8111418...`) — *over-the-air RF capture/decode for Gates #2, #3, and #5 still awaits a 2nd BLE 5.2+ receiver/sniffer.*
- **Implemented (default-OFF `C3_CIS_RE_BIS_BROADCASTER_RF`)**:
  - **BIGInfo encoder & offset math** ([`c3_biginfo.h`](../components/c3_cis_re/include/c3_biginfo.h), [`c3_biginfo.c`](../components/c3_cis_re/c3_biginfo.c)): added `c3_biginfo_encode()`, `c3_biginfo_encode_ad()`, and `c3_biginfo_compute_offset()` (28-bit half-slot wraparound, `>= 2 HS` minimum offset, 30/300 µs units, 39-bit `payload_count` advancement).
  - **Dynamic `BIGInfo` ACAD hook (`IP+0x798`)** ([`c3_per_adv_biginfo.h`](../components/c3_cis_re/include/c3_per_adv_biginfo.h), [`c3_per_adv_biginfo.c`](../components/c3_cis_re/c3_per_adv_biginfo.c)): pins stock `r_ip_funcs_ro[0x798 / 4]` trampoline `0x40001b7c` (`__call_r_lld_per_adv_evt_start_chm_upd`), writes `BIGInfo` at `ext_hdr_buf + env[89] + (chm_upd_ind ? 9 : 0)` (and writes `txdesc[6]` if zero on `C3_PA_STAMP_OK`), enforces `TXAELENGTH <= 63` / `TXADVLEN <= 255` with graceful deferral for encrypted+ChMap (`70 > 63`), and updates `env+16` / `CS+32` idempotently. **Verified live on silicon (`inj=24`, `sk=0/0/0`, `dur=928`, `cs32=2`, `c3_biginfo_decode == OK`, clean restore to `0x40001b7c`).**
  - **V3 scheduler `C3_RT_PER_ADV` & BIS TX hooks** ([`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c)): added `C3_RT_PER_ADV` (`lld_per_adv_env`, `0x2e0/0x2e4/0x2ec`), `c3_rt_sched_set_bis_tx_hooks()`, wrapped `r_sch_prog_push` baseline handling (`C3_CIS_RE_SCH_PROG_PUSH_WRAPPED` -> `RT_REAL_PROG_PUSH_ADDR == 0x40001540u`), and `-Og` `em_base` copy fix in `c3_rt_sched_activate()`.
  - **`FORMAT=28` TX engine & broadcaster RF ops** ([`c3_bis_tx_driver.h`](../components/c3_cis_re/include/c3_bis_tx_driver.h), [`c3_bis_tx_driver.c`](../components/c3_cis_re/c3_bis_tx_driver.c), [`c3_native_iso_broadcaster.h`](../components/c3_cis_re/include/c3_native_iso_broadcaster.h), [`c3_native_iso_broadcaster.c`](../components/c3_cis_re/c3_native_iso_broadcaster.c)): updated to silicon-confirmed timed `RFTEST_ABORT` (`gptimer` deadline ISR, `C3_BIS_TX_ABORT_MARGIN_US = 45`, `c3_bis_tx_abort_budget_us()`) and `CS[act_id]+68 == 1 && RFTESTTXSTAT (0x600310d4) == 1` completion checking (`TXDONE` stays `0`). **Gate #1 sweep (`len = 0, 16, 60, 100, 120`) and Gate #4 (`act_id = 7`, `10/10` alongside live ExtAdv+PerAdv, `fault=0`) PASSED on-chip.**
  - **Static RE documentation**: added [`c3_ble_controller_handbook.md`](reverse_engineering/c3_ble_controller_handbook.md), [`bis_tx_and_per_adv_re.md`](reverse_engineering/bis_tx_and_per_adv_re.md), [`ble_phy_802154_feasibility.md`](reverse_engineering/ble_phy_802154_feasibility.md), and [`ble_phy_802154_long_frames_and_raw_demod.md`](reverse_engineering/ble_phy_802154_long_frames_and_raw_demod.md).
- **What remains open**:
  - Over-the-air verification with a 2nd BLE 5.2+ receiver/sniffer (Gate #2 header bits `[7:4]`, Gate #3 `WHIT_DSB=0` + custom AA/CRCInit lock, Gate #5 scanner decode of `AD Type 0x2C`), followed by Phase 3 continuous C3-to-C3 broadcast soak.
  - [Validation details](validation.md#bis-broadcaster-phase-1-silicon-gates-15-format28-timed-abort--biginfo-acad-2026-12-24)

## BIS player — `on_foreign_idle` wake, `defer=6`, and `PLC_BURST` attribution (2026-12-23)

- **Status: further reduced, NOT completely eliminated yet** — across `4/4` BLE console connects (`reason=531`, `fault=0/0`, `hw_u=0`, `sw_u=0`, `eof_late=0`, `drop=0`, `restarts=0`), `frames=6000` dropped to **`PLC=8/8` (`16` total, `99.73%` clean)** with `late=0/0` and `miss_all=0/0` through 3 connects (`1/0` at #4, `6935` frames) and live `rt_max` watermarks of `20 / 50 / 94 µs` (`insert/start/end`).
- **Implemented**:
  - **IRAM foreign-idle wakeup**: Added `c3_rt_sched_set_foreign_idle_cb()` in [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c) and `c3_acl_controller_noop_notify_radio_idle_isr()` in [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), wired in [`mixed_sched_activator.c`](../examples/bis_player/main/mixed_sched_activator.c), so clearing a foreign ACL/ADV program wakes `stream_owner` immediately instead of waiting up to 1 ms for the next tick. Covered by `test_foreign_idle_callback()` in [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c).
  - **Immediate handshake deferral (`conn_itvl <= 16`)**: Promoted `acl_defer_max` from `4` to `6` immediately in `BLE_GAP_EVENT_CONNECT` (keeping `conn_itvl == 0` at `4` for `CONNECT_IND`) and removed the delayed `conn_ticks == 4` promotion in [`main.c`](../examples/bis_player/main/main.c).
  - **Telemetry & per-`PLC_BURST` attribution**: Added `rt_max=<ins>/<start>/<end>us` + `phy=X/Y` reporting in [`main.c`](../examples/bis_player/main/main.c) (macOS CoreBluetooth negotiates `phy=2/2` on its own) and per-burst delta tags (`rf`, `late`, `prog`, `wc`, `ac`, `as`, `fail`, `plan`, `acl`, `adv`, `sk`, `air`) in [`controller_stream_audio.c`](../examples/bis_player/main/controller_stream_audio.c).
- **Unit correction (`hus` = `0.5 µs`)**: Earlier notes conflated `hus` with `µs`. Actual `CONNECT_IND` `NODE_DUR` is `21,544 hus = 10.77 ms`, and observed `acl_air` during initial connect is `10,284–19,281 hus = 5.14–9.64 ms` (while `node`/`desc` on the `CONNECT_IND` event only declared `2,658–2,694 hus = 1.33 ms`).
- **What remains open**:
  1. Every connect still produces a deterministic 2-frame (`len=1`) handshake signature: Frame A on `CONNECT_IND` (`prog=4..11`, `rf=0/0`, `air=10,284..11,402 hus`), and Frame B during `itvl=9` (`as=3..6`, `fail=2..5`, `prog=7..8`).
  2. Occasional idle/steady-state `rf=1/2 late=1/0` `both=1` bursts (`plan=3f`, `acl=0`) from external 2.4 GHz RF fades/interference.
  - [Validation details](validation.md#bis-player--per-burst-attribution-on_foreign_idle-wake--defer6-bench-2026-12-23)

## `rt_flat` (V3) consolidation & BAP/BASS hardening (2026-12-23)

- **Scheduler direction**: `schedulers/global_mode_b` (`c3_sched_*`) is retained as a **frozen reference implementation only**; `schedulers/rt_flat` (`c3_rt_sched.c`, V3) is the active target scheduler for `auracast_speaker`, `bis_player`, and concurrent ACL+BIS/CIS integration.
- **V3 `c3_rt_sched` correctness fixes & hardening**:
  - Removed `goto splice` bypass against active `curr` in `rt_arb_insert()` so wait-list chronological order and conflict checks are always enforced.
  - Excluded `finishing_mask` inside `rt_retained_blocker_fam()` so re-insertions during `rt_prog_end_isr()` / `rt_prog_skip_isr()` callbacks are not falsely blocked.
  - Armed barrier-held wait heads at their `PREP_LATE` boundary (avoiding 200 µs timer spam) and immediately re-evaluated/dispatched held heads when `bis_programs` or `PROG_COUNT` clears.
  - Tracked ACL hardware skips (`state == 6`) in `acl_skip_streak`, validated `NODE_FINE < 625`, removed the hardcoded `0x40001540` literal jump in favor of validated `stock_prog_push`, cached `rt_family()` across `rt_arb_insert()`, added `start_cycles_max`/`end_cycles_max` watermarks, and reset `bis_prog_node`/`start_dispatch_depth` in `c3_rt_sched_test_bind()`.
- **BAP/BASS interop, single-core concurrency, cutoff consolidation & LLCP pool**:
  - Added 32 kHz (`ESP_BLE_AUDIO_CODEC_CFG_FREQ_32KHZ`) mapping in `c3_bap_stream_binding.c` + `freq32` host test.
  - Added `s_bass` rollback on `add_source`/`modify_source`/`remove_source` callback refusal and aligned remote `Remove Source` (`op == 0x05`) cleared receive-state notifications with local `esp_ble_audio_bap_scan_delegator_rem_src()`.
  - Added explicit centralized 0-indexed BASS `BIS_Sync` <-> 1-indexed BAP mask helpers (`c3_bap_rx_mask_from_bass_sync()`, `c3_bap_rx_bass_sync_from_mask()`, `c3_bap_rx_select_bass()`).
  - Replaced tight `in_flight` spin in `c3_activity_guard_acquire_standalone_slots()` with a bounded yielding wait loop (`taskYIELD()` / `vTaskDelay(1)`).
  - Consolidated preflight/commit cutoff & ACL-defer window calculation into `c3_rt_sched_standalone_cutoff()` and moved `stream_poll()` request generation/workspace planning outside `mux`.
  - Expanded `c3_allocator_observer.c` from a single guarded record to a fixed 4-slot `s_pool[4]` with per-slot `0xa5` red-zones and generation tracking.

## BIS player BLE-connect & BLE-console dropout investigation (2026-12-10)

- **Status: improved, NOT fixed yet** — audible short audio dropouts during BLE connect and BLE UART console log transmission are reduced compared to baseline, but **dropouts are not completely eliminated yet**.
- **Implemented fixes & on-chip hardware diagnostics**:
  - **On-chip I²S / GDMA hardware sniffer** ([`c3_bis_pcm_output.h`](../components/c3_cis_re/include/c3_bis_pcm_output.h), [`c3_bis_pcm_output.c`](../components/c3_cis_re/c3_bis_pcm_output.c), [`test_sdk.h`](../components/c3_cis_re/tests/pcm_output_stubs/test_sdk.h)): added `on_send_q_ovf` -> `hw_u` hardware DMA queue overflow counter, unconditional IRAM `on_sent` -> `hw_sniff_eof()` EOF period min/max tracker (`eof_late` outside `3..7 ms`) and `zd` zero-block transition counters, and raised `bis_i2s` task priority to `configMAX_PRIORITIES - 3` (`22`).
  - **Audio/wake priority inversion fix & `PLC_BURST` trace** ([`c3_bt_probe.c`](../components/c3_cis_re/c3_bt_probe.c), [`controller_stream_audio.c`](../examples/bis_player/main/controller_stream_audio.c)): raised `c3_probe_sample` (`22`) and `acl_stereo` (`21`) above/matching `nimble_host` (`21`), cutting `[I2S]` phase max from `~4.05 ms` to `<= 2.02 ms`, and added a fixed 16-entry `PLC_BURST` ring drained in `controller_stream_audio_poll_health()`.
  - **Scheduler refusal telemetry & dynamic ACL defer bound** ([`c3_acl_controller_preflight.h`](../components/c3_cis_re/include/c3_acl_controller_preflight.h), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c)): added atomic `[POLL]` refusal counters (`diag_prog_busy..diag_acl_prio_max`) and `c3_rt_sched_set_acl_defer_max()` (`1..8`).
  - **Staged ACL deferral, odd steady-state ACL interval & BLE log pacing** ([`main.c`](../examples/bis_player/main/main.c), [`ble_console.c`](../examples/bis_player/main/ble_console.c)): kept `acl_defer_max=4` during initial `conn_itvl <= 16` connect handshake before promoting to `7` at `conn_ticks == 2` (~`100 ms`), moved steady-state standalone ACL requests to odd `itvl_min=99..itvl_max=115`, `latency=0`, `timeout>=500` (macOS chose `115` = `143.75 ms`, stepping `+3.75 ms mod 10 ms`) with `acl_defer_max=7`, and capped BLE console chunks to `40` bytes / `300 ms` notify cooldown (`500 ms` after subscribe).
  - **Live air-time telemetry (`[AIR]` / `AIR`)** ([`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`main.c`](../examples/bis_player/main/main.c)): added `c3_rt_sched_air_diag_t` / `c3_rt_sched_get_air_diag()` measuring `NODE_DUR(ACL)`, `desc[3]`, `acl_air`, and `bis_air` (`bis_air` `~1.63–1.74 ms`, steady `acl_air` `~0.9–5.6 ms` vs declared `NODE_DUR(ACL)` `~3.26–6.58 ms`).
  - **Trimmed directional BIS guard & tighter leads** ([`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c)): lowered `RT_BIS_NATIVE_GUARD_HUS` and preflight/commit `wait_guard` from `2600` to `1400 hus` (`0.7 ms`) for `BIS <-> ACL` and `BIS -> ADV`, while keeping `RT_BIS_OPP_GUARD_HUS = 2600 hus` (`1.3 ms`) before `BIS` for opportunistic `ADV`/`AUX`/`SCAN`/`SYNC` so advertising cannot splice into Gap #1 and cause a `PREP_LATE` cancel fault (regression test added in `test_rt_sched_v3.c`); tightened `min_lead` (`3075 -> 3000 hus`), `entry_lead`, and `rx_request` leads.
  - **ACL-defer `c0_pair` stereo fallback & anti-resonance tuning** ([`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`main.c`](../examples/bis_player/main/main.c)): clean intervals still use 6-copy or 4-copy stereo; when an ACL collision forces deferral, `stream_poll()` tries `c0_pair` (`[BIS1 c0, BIS2 c0]`, `planned=03`) first to leave Gap #2 open; moved steady-state standalone ACL requests to `itvl_min=43..itvl_max=59` (macOS selects `59` = `73.75 ms`), raised steady-state `acl_defer_max` from `7` to `8` (`1+8=9`, coprime to the 8-phase `10 ms` period, breaking `+59`-frame periodic PLC trains), and tuned initial `itvl <= 16` promotion to `conn_ticks == 4 -> 6` for reliable GATT discovery.
- **What is proven vs what remains open (dropouts NOT fixed yet)**:
  - **Proven**: Across `4/4` BLE connects (`MTU=256`, `itvl=59 lat=0 to=500`, `reason=531`, zero `BleakError`), on-chip hardware/software counters stayed clean (`hw_u=0`, `sw_u=0`, `eof_late=0`, `drop=0`, `fault=0/0`, `restarts=0`, `wclose=0`, `planned=03` verified). Dropouts are RF/radio-arbiter BIS misses (`PLC_BURST`), not I²S DMA underruns or LC3 CPU starvation. Over 60 s (`3` connects), PLCs dropped from `24/17` (`41`) -> `15/12` (`27`) -> **`5/9` (`14` total, all `len=1`, `dPLC=0/0`)**.
  - **Open (not fixed yet)**:
    1. During the initial BLE connect handshake (`itvl=9`), the controller must hold `10.3–13.1 ms` RX windows (`21.5–25.0 ms` node reservations) — wider than a 10 ms BIS frame — producing 1–4 single-frame `PLC_BURST`s per connect.
    2. During steady-state connected streaming with BLE console logging at `itvl=59, lat=0, acl_defer_max=8`, occasional single-channel `len=1` `PLC_BURST`s (`0` in Connect #3, `1` in Connect #1, `2` in Connect #2, `7` in Connect #4) still remain and are faintly audible on the speaker.
  - [Validation details](validation.md#bis-player--ble-connect--hardware-i2sgdma-dropout-bench-2026-12-10)

## V3 flat scheduler & `auracast_speaker` live concurrency (2026-12-08)

- **Scheduler organization (`components/c3_cis_re/schedulers/`)**: Split all scheduler backends into dedicated directories under [`components/c3_cis_re/schedulers/`](../components/c3_cis_re/schedulers/README.md):
  - `rt_flat/` (`c3_rt_sched.c` + `include/c3_rt_sched.h`, `1,652` lines): active small hardware-leveraging flat V3 scheduler (`31` IRAM funcs / `7.3 KB`, `205.8 KB` total app DRAM, reusing `sch_arb_env`, 16-slot `sch_prog_env`, native HUS/HS timers, and RMT copy recovery).
  - `stock_overlay/` (`c3_sched.c`): default Mode A ROM arbiter overlay (ACL-idle BIS).
  - `common/` (`c3_iso_scheduler.c`, `c3_iso_sched_metrics.c`, `c3_iso_scheduler_probe.c`): shared slot/geometry helpers.
  - `global_mode_b/` (`c3_sched_*.c`, `c3_iso_arbiter_shadow.c`): isolated legacy Mode B 38-route GPTimer replacement (`~12.8K` lines, `~302.8 KB` DRAM — unproven under live BIS audio).
- **Live ESP32-C3 v0.4 + iPhone `nRF Connect` (`-DC3_AURACAST_SCHED_V3=ON`)**: Passing live 2-BIS stereo 48 kHz/10 ms playback alongside iPhone BLE ACL + SC encryption + Apple-compatible interval negotiation (`itvl=24 -> 228`, `lat=3`, `to=500`) using bounded 1-event ACL deferral, fractional I2S clock sync (`prebuffer_frames=4`, `i2s_u=0`), and GPIO4 `GAIN_SLOT` LOW (`+12 dB` MAX98357A output): `1` PLC / 5 s across both the 40-event connect/pairing burst (`20.8s -> 25.9s`, `con=4 -> 44`) and steady-state connected streaming (`con=44 -> 59`), `dec_err=0`, `fault=0`. [Validation details](validation.md#v3-flat-scheduler--auracast_speaker-2026-12-08)

## V3 scheduler and BIS player bench (2026-12-03)

The opt-in flat V3 backend passed a bounded live two-BIS playback test with a Mac ACL connection on ESP32-C3 v0.4. The player received 1,924/1,927 good packets, rendered and drained 1,999 stereo frames, and confirmed receiver and scheduler retirement. Intermittent USB disappearance and device restarts occurred in earlier runs. Their cause remains open. Speaker-mode concurrent extended scanning also needs a fresh silicon test after the gap-shifting change. [Run conditions and results](validation.md#v3-flat-scheduler--bis-player-2026-12-03)

## Current Snapshot (2026-12-02)

| Area | Current State | Open Gates |
| --- | --- | --- |
| **Official ISO APIs (`esp_ble_iso_common_api.h`)** | **21/21 functions** implemented at host/API boundary; `check_iso_api.py` passes | Silicon RF qualification beyond admitted 10 ms / 2M unencrypted BIS profiles |
| **LE Audio & BAP APIs** | **52 `esp_ble_audio_*` APIs** + reusable `C3_CIS_RE_LE_AUDIO_GATT` (`DIS`, `CAS`, `TMAS`, `PACS`, 2-slot `BASS`, `VCS`) + standalone host-tested `c3_le_audio_ascs` | Live Android phone interop & mounting `ASCS` in NimBLE if needed |
| **`examples/auracast_speaker`** | Builds in mono LC3+I2S, dual-BIS stereo (with runtime 1-BIS fallback), payload-only, and opt-in Mode B (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`, multi-session + 1/2-BIS + encrypted AES-CCM/`BCODE_REQ`/`Bad_Code`) modes; ExtAdv -> SC bonding -> DIS/CAS/TMAS/PACS -> VCS -> 2-slot BASS -> ACL handoff **verified in `esp-emu --ble-hci` + Bumble** (`tools/test_auracast_emu.py`); Mode B **live on ESP32-C3 v0.4 silicon with iPhone nRF Connect** (BLE 5.0 ExtAdv discovery/connect, SC bonding, 200–300 ms interval update, encrypted VCS write `vol=192 -> 128` + NVS persistence across reboot, concurrent `ACL + ExtScan`, plus 30 s `-O2` soak `adv=244/0`, `scan=344`, `fault=0`, zero `BLE_ERR`) | Live phone BASS `Add Source` + live RF PA Sync & BIS audio playback (awaiting nRF5340 Auracast transmitter) |
| **Scheduler (`c3_sched_*`)** | Fixed-storage replacement scheduler passed live ESP32-C3 v0.4 ACL+GATT takeover in `examples/scheduler_baseline` (default-OFF); reusable [`c3_sched_owner`](../components/c3_cis_re/include/c3_sched_owner.h) (`ACL_PERIPHERAL`, `LE_AUDIO_CONTROL`, `LE_AUDIO_BIS`) powers `examples/bis_player` (`mixed_sched_activator.c`) and opt-in Mode B in `examples/auracast_speaker` (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`, default `OFF`) with host, 6/6 C3 build matrix, C3 ELF RT closure audits, **live iPhone Mode B ACL + SC pairing + VCS GATT + concurrent `ACL + ExtScan`**, and **30 s `-O2` ExtAdv+ExtScan soak** (`fault=0`, zero `BLE_ERR`) PASS | Physical C3 v0.4 RF soak of `bis_player` mixed replacement and `auracast_speaker` Mode B BIS audio playback against nRF5340 (plus post-`-O2` re-verify of zero `BLE_ERR` under live iPhone ACL+ExtScan) |
| **Optional RMT Hardware Suite (`c3_rmt_*`)** | Documented in [`docs/rmt_hardware.md`](rmt_hardware.md); pure-C sequencer, copy-recovery, watchdog, and RF/PPM drift units PASS host ASan/UBSan suites (`rmt_features`, `rmt_watchdog`, `rmt_copy_recovery`), default-OFF | Silicon qualification of mixed controller-stream hardware runs |

---


## Historical Milestone Log (Reverse-Chronological)

> [!NOTE]
> Entries below are preserved point-in-time engineering records in reverse chronological order. Statements like "currently runs", "remains 8/21", or "unflashed" inside older entries reflect the date of that milestone; see the [Current Snapshot](#current-snapshot-2026-12-02) above and [`README.md`](../README.md) for current status.

## Live ESP32-C3 v0.4 Mode B Bring-up & Concurrent ExtAdv+ExtScan Soak — 2026-12-02

- **Hardware target**: ESP32-C3 rev `v0.4` (`BT MAC: 3c:84:27:ad:29:9a`, controller `[51d9dfd]`, without an nRF5340 Auracast transmitter present).
- **Root Cause #1 — Reentrant retry inside cancel callbacks**: Fixed [`c3_sched_engine.c`](../components/c3_cis_re/c3_sched_engine.c) and [`c3_sched_retry.c`](../components/c3_cis_re/c3_sched_retry.c) so `c3_sched_engine_retry()` / `c3_sched_retry_apply()` permit `dispatch_open == callback_pending` when an `ADV` cancel callback re-inserts itself while displacing `SCAN`, preserving open cancel-dispatch entries `canceled[0 .. dispatch_remaining-1]` and retrying `canceled[keep ..]`. Added regression tests in [`test_sched_retry.c`](../components/c3_cis_re/tests/test_sched_retry.c) and [`test_sched_engine.c`](../components/c3_cis_re/tests/test_sched_engine.c).
- **Root Cause #2 — ISR validation latency & hot-path `-O2`**: Eliminated `O(N^3)` redundant `consistent()` calls inside loops via `find_bridge_event()` in [`c3_sched_engine.c`](../components/c3_cis_re/c3_sched_engine.c) and [`c3_sched_publication.c`](../components/c3_cis_re/c3_sched_publication.c), upgraded `equal()` / `copy()` to 32-bit aligned word operations in [`c3_sched_publication.c`](../components/c3_cis_re/c3_sched_publication.c) and [`c3_sched_program_guard.c`](../components/c3_cis_re/c3_sched_program_guard.c), and applied `-O2` across all `39` hot RT/ISR scheduler files (keeping cold bootstrap/catalog/owner-prepare at `-Os`) under `C3_CIS_RE_SCHED_ROUTE_HANDOFF` in [`components/c3_cis_re/CMakeLists.txt`](../components/c3_cis_re/CMakeLists.txt).
- **Live iPhone `nRF Connect` Mode B interop (on C3 v0.4)**:
  - Verified BLE 5.0 Extended Advertising discovery & ACL connection (`ACL connected handle=1`, both from `ExtAdv` and while `ExtScan` was active), LE Secure Connections pairing & NVS bond (`Encryption change status=0`), BIS-friendly connection interval update (`160..240` slots), encrypted VCS read/write (`2B7D` / `2B7E` -> `vol=192 -> 128` persisted in NVS across flash & reboot), and ~5-minute concurrent `ACL + ExtScan` (`con=567`, `scan=5554`, `fault=0`).
  - *(macOS `CoreBluetooth` A/B control on `BCM_4378`, where `CBCentralManager.Feature.extendedScanAndConnect` is `@available(macOS, unavailable)`, did not discover `legacy_pdu=0` / `2M` Extended Advertising under either Mode A or Mode B, isolating the limitation to macOS central scanning.)*
- **Final `-O2` Mode B build & RT IRAM closure (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`)**: `auracast_speaker.bin` `0xbeb80` B (`26%` app partition free), `DRAM` `302,835 / 321,296` B (`18,461` B remaining), ELF SHA-256 `30ef39472a398bed2a29ff4bcfdce4821e2d2afb3e79427803bf225e9033c2aa`; `tools/check_scheduler_rt_closure.py` PASS across 27 linked RT roots (`direct_code_placement_pass: true`, `174` ELF functions / `42,870` B, `0` flash leaks, `0` `__udivdi3`/`__umoddi3` calls).
- **Live 30 s `-O2` concurrent ExtAdv + ExtScan silicon soak**: Clean boot (`install prepared=1 installed=1 live_ok=1 step=9/9`, `LE Audio extended advertising started (ESP32-C3 Auracast)`, persisted `vol=128`), concurrent `ExtAdv` + `ExtScan` sustained through `29,508 ms` (`adv=2/0 -> 244/0`, `scan=0 -> 344`, `bis_state=1`, `fault=0`), **zero `BLE_ERR`**, zero panics/traps/IWDT. Live RF PA Sync + BIS audio playback under Mode B awaits an nRF5340 Auracast transmitter.
- **Software & build gates PASS**: `tools/check_receiver_host.py` PASS, `tools/check_iso_api.py` PASS (`21/21`), `tools/check_examples_build.py` (6/6 ESP32-C3 builds) PASS, and `examples/bis_player` mixed replacement (`mixed_acl_bis_replacement.cmake` + `sdkconfig.defaults.mixed_replacement`) PASS (`c3_bis_player.bin` `0xb5530` B / `29%` free, `DRAM` `304,047 / 321,296` B / `17,249` B remaining).

## Milestone 4: Multi-session, 1/2-BIS, and encrypted Auracast in Mode B — 2026-12-02

- **Encrypted BIGInfo acquisition**: Added `c3_sync_probe_get_bis_candidate_security()` and `c3_bis_acquisition_selected_security()` in [`c3_sync_probe.c`](../components/c3_cis_re/c3_sync_probe.c) and [`c3_bis_acquisition.c`](../components/c3_cis_re/c3_bis_acquisition.c), and switched BASE report parsing in [`c3_bis_acquisition_drain.c`](../components/c3_cis_re/c3_bis_acquisition_drain.c) to inspect encrypted 57-byte BIGInfo (GIV + GSKD) while leaving existing unencrypted Mode A selectors unchanged.
- **ACL-concurrent standalone lease & multi-session teardown**: Updated [`c3_activity_guard.c`](../components/c3_cis_re/c3_activity_guard.c) and [`c3_coex_probe.c`](../components/c3_cis_re/c3_coex_probe.c) so standalone BIS leases tolerate active controller LLM slots (`0..1`) holding ExtAdv/phone ACL. Added fail-closed `c3_acl_controller_rx_reset_session()` and `c3_acl_controller_stream_reset_for_next()` in [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c) / [`c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), requiring confirmed `lease_state == 2`, `!fault`, `!batch_claimed`, inactive guard, `clean`, empty `sch_arb_env` nodes, and cleared timer before returning to `lease_state = 0` for subsequent BIS sessions.
- **Dynamic 1/2-BIS + task-context AES-CCM**: Added `c3_acl_controller_rx_source_set_count()`, widened `c3_acl_controller_rx_set_frame_bytes()` up to `200` bytes (160-byte packed stereo or 196-byte plaintext + 4-byte MIC), updated single/partner/rearm handling for 1-BIS vs 2-BIS sources, and added `c3_acl_controller_rx_set_crypto()` / `clear_crypto()` / `crypto_failures()` to run `c3_bis_crypto_decrypt()` strictly in task context.
- **Speaker Mode B upgrade & pure-C pairing**: Added [`speaker_stream_pair.h`](../examples/auracast_speaker/main/speaker_stream_pair.h) / [`speaker_stream_pair.c`](../examples/auracast_speaker/main/speaker_stream_pair.c) (1-BIS mono/BIS2/packed stereo + 2-BIS 8-slot stereo with 39-bit wrap & 16 ms deadline PLC) and updated [`speaker_sched.c`](../examples/auracast_speaker/main/speaker_sched.c) for multi-session BASS switching, dynamic 1/2-BIS profile selection, `BCODE_REQ` handling, and consecutive-MIC-failure `Bad_Code` reporting (`c3_le_audio_gatt_set_bass_bad_code`).
- Verification PASS (host + 6/6 C3 example builds + `bis_player` mixed replacement + ELF RT closure audit; physical ESP32-C3 hardware flash & RF soak intentionally deferred):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: full PASS including new `auracast_speaker_mode_b` ([`test_speaker_mode_b.c`](../examples/auracast_speaker/tests/test_speaker_mode_b.c)) and expanded multi-session `auracast_speaker_control` ([`test_speaker_control.c`](../examples/auracast_speaker/tests/test_speaker_control.c)).
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_iso_api.py`: PASS (`21/21`).
  - Clean `auracast_speaker` Mode B C3 build (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`): `auracast_speaker.bin` `0xbad00` B (`27%` app partition free), `DRAM` `295,789 / 321,296` B (`25,507` B free), ELF SHA-256 `0f34632d7559972f8e78a5a4d88b9552b6e8a3495d6b3871c605c13c61c38f63`; `tools/check_scheduler_rt_closure.py` across 27 RT/IRAM roots PASS (`direct_code_placement_pass: true`, `300` ELF functions / `56,926` B, `0` flash leaks, `0` `__udivdi3`/`__umoddi3`).
  - Clean `examples/bis_player` mixed-replacement C3 build (`mixed_acl_bis_replacement.cmake`, `C3_CIS_RE_RT_SCHED=OFF`): PASS (`c3_bis_player.bin` `0xb17c0` B, `31%` app partition free, `DRAM` `289,033 / 321,296` B / `32,263` B free).
  - `tools/check_examples_build.py`: all 6 ESP32-C3 builds (`auracast_speaker_mono`, `auracast_speaker_dual`, `auracast_speaker_sched`, `auracast_speaker_payload`, `iso_receiver_default`, `iso_receiver_bap`) PASS.

## Milestone 3: Opt-in Mode B replacement scheduler (`c3_sched_owner`) in `examples/auracast_speaker` — 2026-12-02

- Enabled `C3_CIS_RE_STANDALONE_STREAM` with `C3_CIS_RE_SCHED_ROUTE_HANDOFF` in [`components/c3_cis_re/CMakeLists.txt`](../components/c3_cis_re/CMakeLists.txt) and added `c3_acl_controller_stream_request_stop()` in [`c3_acl_controller_rx.h`](../components/c3_cis_re/include/c3_acl_controller_rx.h) / [`c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c) so controller-stream sessions can be cleanly stopped on BASS requests while keeping concurrent ACL alive.
- Extended [`speaker_control.h`](../examples/auracast_speaker/main/speaker_control.h) / [`speaker_control.c`](../examples/auracast_speaker/main/speaker_control.c) with `concurrent_acl_bis` (`speaker_control_set_concurrent_acl_bis()`) so BASS `SYNC_REQUESTED` / `BCODE_UPDATED` start BIS directly without disconnecting the phone ACL, verified by `test_concurrent_acl_bis_mode()` in [`test_speaker_control.c`](../examples/auracast_speaker/tests/test_speaker_control.c).
- Added [`sdkconfig.sched.defaults`](../examples/auracast_speaker/sdkconfig.sched.defaults), [`speaker_sched.h`](../examples/auracast_speaker/main/speaker_sched.h), and [`speaker_sched.c`](../examples/auracast_speaker/main/speaker_sched.c), and wired `-DC3_AURACAST_REPLACEMENT_SCHED=ON` (default `OFF`) into [`examples/auracast_speaker/CMakeLists.txt`](../examples/auracast_speaker/CMakeLists.txt) and [`examples/auracast_speaker/main/main.c`](../examples/auracast_speaker/main/main.c). Mode B installs `c3_sched_owner` (`C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS`) before NimBLE host startup, keeps ExtAdv + ACL + GATT (DIS/CAS/TMAS/PACS/VCS/BASS) active across BIS playback, requests BIS-friendly ACL intervals (`160..240` slots), and pairs 2-BIS stereo SDUs into `audio_output_deliver()`. Mode A (`OFF`) remains unchanged.
- Verification PASS (host + 6/6 C3 builds + static ELF IRAM closure audit; physical ESP32-C3 v0.4 live RF soak pending hardware flash):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: full PASS including `auracast_speaker_control` (`test_concurrent_acl_bis_mode()`).
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_iso_api.py`: PASS (`21/21`).
  - `auracast_speaker` Mode B C3 build (`-DC3_AURACAST_REPLACEMENT_SCHED=ON`): `auracast_speaker.bin` `0xb9690` B (`28%` app partition free), `DRAM` `293,813 / 321,296` B (`27,483` B remaining); [`tools/check_scheduler_rt_closure.py`](../tools/check_scheduler_rt_closure.py) across 27 RT/IRAM roots (`c3_sched_*`, `owner_*`, `speaker_sched_finish_begin`, `speaker_sched_finish_end`) PASS (`direct_code_placement_pass: true`, `300` ELF functions / `56,926` B, `0` flash leaks, `0` `__udivdi3`/`__umoddi3` calls).
  - `tools/check_examples_build.py`: all 6 ESP32-C3 example builds (5 Mode A + `auracast_speaker_sched` Mode B) PASS.

## Milestone 2: BIS RX (`LE_AUDIO_BIS`), finish hooks, and unified `mixed_sched_activator` — 2026-12-02

- Extended [`c3_sched_owner.h`](../components/c3_cis_re/include/c3_sched_owner.h) / [`c3_sched_owner.c`](../components/c3_cis_re/c3_sched_owner.c) with `C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS`, `c3_sched_owner_finish_hooks_t` (`finish.begin` / `finish.end` forwarded to `runtime.finish_observer_*`), `c3_sched_owner_bis_hooks_t` (`is_node`, optional `is_control_node`, `verify_callback`, `verify_frame` prioritizing BIS software tokens before controller activity indices), `bis_inserts` counters, and wrapped `r_lld_con_frm_cbk` symbol resolution in `wire_owner_components()`.
- Refactored [`examples/bis_player/main/mixed_sched_activator.c`](../examples/bis_player/main/mixed_sched_activator.c) (`#elif C3_CIS_RE_ACL_BIS_REPLACEMENT_ROUTES`, `997 -> 238` lines) onto `c3_sched_owner` while keeping the `C3_CIS_RE_RT_SCHED` fast path untouched; removed duplicate `c3_sched_route_capture_t` scratch storage and gated `lc3_dec_iram.lf` in [`examples/bis_player/main/CMakeLists.txt`](../examples/bis_player/main/CMakeLists.txt) when running the 32 KB `c3_sched_owner` mixed-replacement configuration so `dram0_0_seg` fits cleanly.
- Verification PASS (host + C3 builds + static ELF audits; physical ESP32-C3 v0.4 live run pending hardware flash):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: full PASS including `test_le_audio_bis_profile_validation_and_lifecycle()` in [`test_sched_owner.c`](../components/c3_cis_re/tests/test_sched_owner.c) and `insert_service_bis_coex_tests()` in [`test_sched_engine.c`](../components/c3_cis_re/tests/test_sched_engine.c).
  - `examples/bis_player` mixed-replacement C3 build (`mixed_acl_bis_replacement.cmake`, `C3_CIS_RE_RT_SCHED=OFF`, `sdkconfig.defaults.mixed_replacement`): linked cleanly (`c3_bis_player.bin` `0xb1070` B, `31%` app partition free); `tools/check_scheduler_rt_closure.py` across 26 IRAM/RT roots (`c3_sched_*`, `owner_le_audio_bis_*`, `owner_le_audio_*`, `owner_acl_*`, `owner_verify_*`, `mixed_finish_begin`, `mixed_finish_end`) PASS (`212` ELF functions / `42,198` B, `0` flash leaks, `0` `__udivdi3`/`__umoddi3` calls in `c3_sched_*`/`owner_*`/`mixed_finish_*`).
  - `examples/scheduler_baseline` (`acl` + clean `-DSDKCONFIG` `le_audio_ctrl`) builds + `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher` PASS (`0` unapproved app transfers, `1` approved `r_sch_prog_push`, `rom_ip_0x860_loads: []`).
  - `tools/check_examples_build.py` (all 5 `auracast_speaker` / `iso_receiver` C3 builds) & `tools/check_iso_api.py` (`21/21`): PASS.

## Milestone 1b: LE Audio control producers (`LE_AUDIO_CONTROL`) & scan arbitration — 2026-12-01

- Extended [`c3_sched_owner.h`](../components/c3_cis_re/include/c3_sched_owner.h) / [`c3_sched_owner.c`](../components/c3_cis_re/c3_sched_owner.c) with `C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL`, verifying primary Advertising (`lld_adv_env[i]`), Extended Advertising aux (`lld_adv_env[i] + 52`), Extended Scan (`lld_scan_env->params[0..1]`, frame token `<= 1`), Periodic Advertising Sync (`lld_sync_env[i]`), and Peripheral ACL (`lld_con_env[i]`) against pinned ESP32-C3 rev3 ROM / IDF v6.1 `[51d9dfd]` `r_ip_funcs_p` slots (`0x18c`, `0x188`, `0x3ec`, `0x3e8`, `0x3f0`, `0x144`, `0x140`, `0x148`), plus `lld_scan_env`/`lld_sync_env` checks in `c3_sched_owner_capture_idle(..., true)`.
- Fixed two Milestone 1a regressions in [`c3_sched_owner.c`](../components/c3_cis_re/c3_sched_owner.c) (`owner_acl_plan_elt_index` stride offset `+ 12u` instead of `+ 14u`, and preserving `C3_SCHED_ADV` + `0x40001ce0u` hook metadata in `owner_acl_insert_source`).
- Fixed `C3_SCHED_SCAN` / deadline-event arbitration mismatch in [`c3_sched_insert_service.c`](../components/c3_cis_re/c3_sched_insert_service.c) so pending scans conflicting with incoming `ACL`/`BIS`/`BIG_CONTROL`/`CIS` requests are reclaimed and remapped cleanly into `displaced_mask`, while scan requests overlapping active/pending/retained nodes fail cleanly with `raw_status = 1` instead of faulting.
- Added [`sdkconfig.defaults.le_audio_ctrl`](../examples/scheduler_baseline/sdkconfig.defaults.le_audio_ctrl) (`CONFIG_BT_NIMBLE_EXT_ADV=y`, `CONFIG_BT_NIMBLE_EXT_SCAN=y`, `CONFIG_BT_NIMBLE_ENABLE_PERIODIC_SYNC=y`) and `C3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL=ON` live verification mode in [`examples/scheduler_baseline`](../examples/scheduler_baseline/README.md).
- Verification PASS (host + C3 build + static ELF audits; physical ESP32-C3 v0.4 flash pending hardware):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: full PASS including new `insert_service_scan_policy_tests()` in [`test_sched_engine.c`](../components/c3_cis_re/tests/test_sched_engine.c) and `test_le_audio_control_profile_lifecycle()` in [`test_sched_owner.c`](../components/c3_cis_re/tests/test_sched_owner.c).
  - Four `examples/scheduler_baseline` C3 builds (`preflight`, `noradio`, `acl`, and clean `-DSDKCONFIG` `le_audio_ctrl`, ELF SHA-256 `2600f29f...`, `.bin` `0x9b5b0` bytes): PASS with zero warnings.
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher` on `le_audio_ctrl` ELF: PASS (`0` unapproved app transfers, `1` approved `r_sch_prog_push`, `39` ROM transfers, `rom_ip_0x860_loads: []`).
  - `tools/check_scheduler_rt_closure.py` across 21 IRAM/RT roots (`c3_sched_*`, `owner_le_audio_*`, `owner_acl_*`, `owner_verify_*`): PASS (`direct_code_placement_pass: true`, `156` ELF functions / `48,860` bytes, `0` flash leaks, `0` `__udivdi3`/`__umoddi3` calls in `c3_sched_*`/`owner_*`).
  - `tools/check_examples_build.py` (all 5 `auracast_speaker` / `iso_receiver` C3 builds) & `tools/check_iso_api.py` (`21/21`): PASS.

## Reusable `c3_sched_owner` lifecycle extraction & RMT docs — 2026-12-01

- Extracted the replacement-scheduler installation, service bootstrap wiring, MIE/IRQ-8 frozen exclusion, ACL/ADV source verification (`C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL` / `CUSTOM` / `PREFLIGHT_REFUSE`), and clean teardown into reusable [`c3_sched_owner.h`](../components/c3_cis_re/include/c3_sched_owner.h) / [`c3_sched_owner.c`](../components/c3_cis_re/c3_sched_owner.c), plus [`scheduler_global_defaults.cmake`](../components/c3_cis_re/cmake/scheduler_global_defaults.cmake), and refactored `examples/scheduler_baseline/main/main.c` (`2870 -> 1369` lines) onto it.
- Fixed the pre-existing missing `${scheduler}/priv_include` include directory in `examples/scheduler_baseline/main/CMakeLists.txt`.
- Verification PASS (host + C3 build + static ELF audits; physical silicon re-flash pending):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: all suites PASS including new `sched_owner` (`test_sched_owner.c`).
  - `examples/scheduler_baseline` ESP32-C3 builds PASS across all three modes (`C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON`, `C3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`, `C3_SAMPLE_SCHED_LIVE_ACL=ON`).
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher` on `c3_scheduler_baseline.elf`: PASS (`0` unapproved app transfers, `1` approved `r_sch_prog_push`, `39` ROM transfers, `rom_ip_0x860_loads: []`).
  - `tools/check_scheduler_rt_closure.py` across 31 ISR/RT roots (`owner_acl_*`, `owner_verify_*`, `c3_sched_owner_rt_ready`, `c3_sched_*` RT entries): PASS (`182` ELF functions / `58,024` bytes, `0` flash leaks, `0` `__udivdi3`/`__umoddi3` calls).
  - `tools/check_examples_build.py`: all 5 `auracast_speaker` / `iso_receiver` C3 builds PASS; `tools/check_iso_api.py`: PASS (`21/21`).
- Documented the optional 4-channel ESP32-C3 RMT peripheral suite (`c3_rmt_*`) in [`docs/rmt_hardware.md`](rmt_hardware.md).

## Live ACL + GATT scheduler takeover — 2026-11-24

`examples/scheduler_baseline` (`-DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_ACL=ON`, `-O2`, `CONFIG_FREERTOS_ISR_STACKSIZE=3072`; ELF SHA-256 `b3c1c527deb1ce8485a00a2e0f443b57e142720e6c8d854dca6fd9959beb7c93`, `.bin` `7775a6979becd7eb148899a3c13b597d8e747d48c63fa9aa2fab10c206b85173`, `0x95560` bytes) executed full replacement-owned BLE advertising and peripheral ACL + GATT traffic on ESP32-C3 v0.4 (`/dev/cu.usbmodem1101`, controller `[51d9dfd]`) against a macOS CoreBluetooth `bleak` central and retired cleanly back to stock ownership.

Hardware fixes validated in this milestone:
- `c3_sched_timer_service.c`: Clamped `DUE`/`LATE` head timer targets to `now + 400 hus` with `target_ahead()` post-check matching ROM `r_sch_arb_prog_timer`, resolving the `insert_native_entry` trap on `ble_gap_adv_start()`.
- `c3_sched_native_event.c`, `c3_sched_engine.c`, `sdkconfig.defaults.exclusion`: Reduced frame pressure (`select_callback` noinline), enabled `-O2`, and raised `CONFIG_FREERTOS_ISR_STACKSIZE=3072` to eliminate `MCAUSE=0x1b` ISR stack overflow.
- RT hot-path latency optimization across the scheduler component (`c3_iso_arbiter_shadow.c`, `c3_iso_scheduler.c`, `c3_sched_arb_native.c`, `c3_sched_retry.c`, `c3_sched_publication.c`, `c3_sched_publication_native.c`, `c3_sched_aux_native.c`, `c3_sched_bridge.c`, `c3_sched_slice.c`, `c3_sched_engine.c`, `c3_sched_engine_native.c`, `c3_sched_program_capture.c`, `c3_sched_insert_native.c`, `c3_sched_remove_native.c`, `c3_sched_runtime_native.c`): Eliminated software 64-bit division (`__udivdi3`/`__umoddi3`) from all `c3_sched_*`/`c3_iso_*` RT paths, removed 1.5 KB bridge double-copies, deduplicated repeated full-engine checks/double EM captures, and used aligned 32-bit word accesses, resolving the advertising IWDT timeout (`MCAUSE=0x18`).
- `c3_sched_engine.c` + `c3_sched_publication.c`: Added `c3_sched_engine_sync_acl_duration()` and `absorb_acl_duration()` so valid controller in-place `duration_min` (`+16..+19`) updates written by `r_lld_con_evt_time_update` / `r_lld_con_evt_time_update_eco` on arbiter-owned `C3_SCHED_ACL` nodes before `IP+0x72c` (`slice_native_per_add`) synchronize cleanly while non-ACL nodes, invalid durations, overlapping neighbors, or any other prefix changes fail closed.
- `examples/scheduler_baseline/main/main.c`: Advertises with a per-boot NimBLE static random address (`BLE_OWN_ADDR_RANDOM`) to prevent stale macOS CoreBluetooth GATT handle caching for the public address, exercises initial read + 30 write/readback pairs across two connections and peripheral connection parameter update, retires idle after disconnect, and restores stock routes and `C3_TIMER_NATIVE` ownership.

Hardware receipt: `live ACL takeover pass=1 synced=1 sync_idle=1 live_wired=1 prepared=1 installed=1 live_ok=1 adv_rc=0 connects=2 disconnects=2 gatt_reads=31 gatt_writes=30 param_upd_req=1 param_updates=1 upd_status=0 conn_itvl=9 adv_inserts=32 con_inserts=261 removes=295 pushes=293 starts=293 cancels=0 alarms=0 finish_completed=293 frame_returns=293 slice_completed=18 plan_completed=7 runtime_passes=586 cb_returns=293 fault=0 pre_retire_idle=1 hs_disabled=1 hus_disabled=1 queue=5/5/0 retired=1 can_disable=1 restored_exact=1 owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1384`, followed by `after_live_acl_retire awake=1 mie_clear=1 captured=1 irq=00000000/00000000 queue=5/5/0 timers_disabled=1/1 roots_empty=1 controls_idle=0 hook_read=1 hook_bytes=00000000` and clean `app_main()` return with zero panics, traps, or resets (`LIVE_ACL_CENTRAL PASS sessions=2 reads=31 writes=30`). Sibling exclusion configurations rebuilt cleanly from the same component tree (`build-live-no-radio` ELF `e02a8c5102106a081105ce164ecedee1e4f6b52ed73d0c4c1ec9e96ec1f8f5cb`, `build-installer-next` ELF `f83268591a89655f7d4f5faeef8e4ac0c80c37735cfac36e1bb11735c0e20b97`). Remaining boundary: BIG/BIS/ISO coexistence (`ACL + two-BIS` under the replacement scheduler) has not been executed yet.


## Live no-radio scheduler takeover — 2026-11-21

`examples/scheduler_baseline` built (`C3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`) and
executed live replacement scheduler takeover and retirement on ESP32-C3 v0.4
(ESP-IDF `fff9895c82d` `v6.1-dirty`, controller `[51d9dfd]`; ELF SHA-256
`d5f1bdfd4b5078fb37e67b352e474a4fb458b0e75463631f590556a8f4b43d2b`, `.bin`
`a4ac9350d89497d244d4a612b3fa2eefe27f91990f1f2c437d07a529a4ece3c4`). Under the
frozen pre-host window (`vTaskSuspendAll()`, `MSTATUS_MIE` cleared, BLE IRQ 8
masked), `c3_sched_route_handoff_native_install` installed the replacement
table, transferred both HS and HUS timers to `C3_TIMER_COMPONENT` (epoch 2),
armed one no-radio HS alarm (`IP+0x70c` at `coarse + 160` half-slots), and let
`IP+0x710` fire into the IRAM callback `live_no_radio_alarm_cb`.
`c3_sched_route_handoff_native_retire` then restored stock timer ownership
(epoch 3), disabled timers, and exact stock route table before returning
cleanly from `app_main()`.

Hardware receipt: `pass=1 live_wired=1 prepared=1 installed=1 live_ok=1
clock_ok=1 armed=1 cb_calls=1 cb_in_isr=1 cb_arg_ok=1 cb_clock_ok=1
target_hs=0000090c fired_hs=0000090e/568 delta_hs=2 engine_alarms=1
runtime_passes=1 cb_returns=1 starts=0 cancels=0 fault=0 hs_disabled=1
hus_disabled=1 queue=0/0/0 retired=1 can_disable=1 restored_exact=1
owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1440`, with
`after_live_retire awake=1 mie_clear=1 captured=1 irq=00000000/00000000
queue=0/0/0 timers_disabled=1/1 roots_empty=1 controls_idle=1 hook_read=1
hook_bytes=00000000` and zero panics, traps, or resets. Refusal variant
(`C3_SAMPLE_SCHED_LIVE_NO_RADIO=OFF`) rebuilt cleanly (ELF
`3ffb72c41be6cb66e678d7622931fccf651f05fb53b217d07991259761213cb7`, `.bin`
`3affe0c395b125443217b9cef57f76654d72bc641d0ee4bf875f9ff58b6fa981`). No radio
events (`starts=0`, `cancels=0`, empty programmer queue) were issued; live
replacement-owned ACL with GATT traffic and ACL + two-BIS streams remain pending.


## Standalone scheduler baseline

The standalone `examples/scheduler_baseline` app built and ran on C3 v0.4.
Both pre-host samples met the idle checks and all route words matched across
the 500 ms delay. The active insert route was the unwrapped ROM stub
0x40001500. The insert hook still pointed to 0x40001ce0. The same-image direct
transfer audit found zero app-level static transfers into native scheduler
entries. The ROM inventory remained unchanged. Lifecycle exclusion and
indirect hook reachability remain open. The board currently runs this silent
baseline.

## No-radio handoff baseline

The default-off `C3_SAMPLE_SCHED_NO_RADIO` mode stops before host and player
startup. C3 v0.4 reported an idle snapshot both immediately after controller
startup and after a FreeRTOS delay requested at 500 ms. The installed route
pointer and all 633 table words matched across the two captures. The public
VHCI submission counter remained zero and app_main returned. The stock
controller remains enabled. The linked image still contains the legacy
wrappers and 10 direct scheduler transfers, so this observation cannot serve
as proof that internal producers are frozen. The flashed board is in the
no-radio baseline mode and does not start playback.

## Startup host submissions

The startup diagnostic now counts and forwards calls to the public C3
VHCI submission API. The C3 v0.4 build reported zero submissions before
the NimBLE host task started and 17 at its first sync. The pinned C3 IDF
source forwards this API through the VHCI wakeup path. This qualifies the
observed host-side startup ordering for the linked player. Internal
controller producers, ISR work and direct controller API users remain
outside this measurement.

## Startup clock route witness

C3 v0.4 reported stable clock routes at pre-host startup. Module slot
0x2c4 held 0x400014b4, matching the linked ROM clock getter. The OSI
critical-section targets were 0x403897e4 and 0x403897ca, matching the
same ELF's `global_interrupt_disable` and `global_interrupt_restore`.
The publication image comparison also passed on the same boot, followed
by NimBLE synchronization. The addresses are specific to this image.
The observation does not establish clock-call timing or freeze lifetime
across activation.

## Startup publication image

The read-only diagnostic now captures both publication images in the same
startup exclusion window as the timer and programmer checks. Two reads agreed
on C3 v0.4. The slice foreground was disabled (0xffffffff), both masks were
zero and the slice limit was 22500 HUS. Planner MSB and conflict pointer were
zero. The diagnostic firmware built, flashed and reached NimBLE synchronization.
Service preparation can use the new image verifier to compare those same fields
under a caller-held lifecycle freeze. The hardware run exercised capture only.

## Combined startup idle observation

The pre-host diagnostic now emits one result for the native list roots,
programmer initialization controls, both disabled timers and their mirrors,
BLE peripheral and Bluetooth matrix interrupt status, and empty software
programmer queue. The flashed C3 v0.4 reported
`snapshot=1 roots=1 controls=1 HS=1 HUS=1 IRQ=1 queue=1` and NimBLE synchronized.
The result is advisory. Producer and callback exclusion across publication
still require separate evidence.

## Startup interrupt matrix observation

An experimental `mip` CSR read trapped with illegal instruction
(`MTVAL=0x34402473`) on the C3 v0.4. The probe was corrected to use the
ESP-IDF read-only interrupt-matrix status0 register and the board was
reflashed successfully. Both startup samples returned `0x00200000`;
NimBLE synchronized. The follow-up build used the pinned IDF source enumeration to identify bit
21 as UART0. The hardware test printed UART0=1/1 and all Bluetooth source bits
clear in both samples, including the Bluetooth NMI source bits. The source
status samples leave CPU-latched pending state and producer exclusion across
publication open.

## Startup scheduler roots

The C3 v0.4 startup diagnostic read the five arbiter root words, two alarm
root words and two planner root words twice under local IRQ exclusion.
All nine words were stable and zero, including the arbiter active pointer.
The diagnostic built and flashed, and NimBLE synchronized. This establishes
empty observed lists at startup. It does not prove that producers or
callbacks remain excluded across route publication.

## Startup hardware programmer controls

The diagnostic validated the installed PLF mapper entry and read the
control halfword of each of the 16 hardware programmer slots twice within
the startup exclusion. On C3 v0.4 all 16 returned stable `0x0018`. ROM
programmer init at `0x40030800..0x4003080a` clears bits `0x38` and sets
`0x18` in each control halfword, consistent with this observation.
The software count and both BLE IRQ samples were zero. NimBLE synchronized
afterward. This establishes the startup control pattern for this image.
It leaves hardware backing lifetime and producer exclusion across handoff
unqualified.

## Startup BLE interrupt observation

On C3 v0.4 the read-only startup probe sampled BLE IRQ status at
`0x60031010` immediately before and after the timer/software queue reads
under local IRQ exclusion. Both status samples were zero. The diagnostic
built, flashed and reached NimBLE synchronization. This measures only the
BLE peripheral status, with controller modem sleep disabled. CPU pending IRQs,
hardware backing references and direct producer paths across publication
still need independent qualification.

## Startup programmer observation

The C3 v0.4 diagnostic sampled the pinned software programmer environment
bytes 256–258 twice under the same local IRQ exclusion as the timer capture.
Both samples reported indices 0/0 and outstanding count 0. NimBLE synchronized
and the BIS receive loop started. The observation covers the software queue
metadata. Live hardware descriptor references, pending IRQs, callback
retirement, and a producer freeze spanning publication remain unverified.

## Startup timer observation

The default-off `C3_SAMPLE_SCHED_STARTUP_TIMERS` diagnostic built, flashed and
ran on C3 v0.4 with modem sleep disabled. Before the host task started, paired
HS and HUS readbacks agreed on control `0x00640166`. Both enable masks
(`0x400` and `0x800`) were clear and both sleep mirrors were `0xffffffff`.
The compare operands were zero. NimBLE synchronized afterward. This confirms
the disabled operand pattern at the sample point. Pending IRQs, producer
exclusion and callback retirement still require independent evidence.

## Startup route observation

The optional `C3_SAMPLE_SCHED_STARTUP_CAPTURE` player diagnostic built and ran
on ESP32-C3 v0.4 with controller build 51d9dfd. After NimBLE initialization and
before host-task startup, full route capture and catalog decode both succeeded.
The observed table was `0x3fcbaed8` and slot `0x860` pointed to `0x40001ce0`.
This confirms the installed pointer on this build. Hook behavior, timer mirror
state and callback quiescence remain open. The diagnostic uses the existing
read-only capture with `C3_CIS_RE_SCHED_ROUTE_SNAPSHOT=ON`.

A follow-up flash sampled four bytes at the pinned hook address twice before
host startup. Both reads returned `00 00 00 00` on C3 v0.4. This disproves the
canonical zero-return instruction body for this installed route. NimBLE
synchronized afterward, and subsequent disassembly verification against
`esp32c3_rev3_rom.elf` confirmed zero ROM callers load `IP+0x860` (an earlier
note misread GNU objdump's decimal `lw t1,860(a5)` = `IP+0x35c`
`r_lld_con_frm_isr` in `r_lld_con_frm_cbk` as hex `0x860`). Preserving `IP+0x860`
at `0x40001ce0` passed the bounded no-radio takeover below; ACL/BIS radio
takeover remains the next milestone.


## Frozen route-publication mechanism — 2026-11-16

Implemented a full-image handoff transaction and default-OFF native task pointer
publisher. New-table readback precedes explicit frozen activation (timer-owner
completion and entry binding), resolving the bootstrap ordering dependency.
Every post-store failure retains ownership/storage and stops; no rollback or
producer resume. Logical idle staging does not relax existing INIT/runtime owner
checks. Actual lifecycle/activation providers, reset/wake and hardware qualification
remain open; no player caller or flash. See [implementation and limits](reverse_engineering/scheduler_route_handoff.md).


## Full-table route staging and fail-stop integration — 2026-11-15

Added complete read-only table capture (default OFF), original-address catalog
decode, and full38-route candidate staging/verification preserving595 other
words. Core-only whitelist stays unchanged. Fixed silent ownership-failure
returns in native slice/runtime thunks; they now stop instead of letting
controller callers continue. Focused sanitizers and host gate pass; no flash
or native execution. Pointer takeover, proof providers and hardware qualification
remain open. See [contracts and remaining work](reverse_engineering/scheduler_route_bundle.md).


## All-entry adapter batch — 2026-11-15

Implemented targets for all34 pinned core slots plus four programmer
prerequisites, with explicit bounded profiles and default-OFF native switches.
Full host gate and normal/diagnostic/enabled builds pass; forced retained relink
and selected direct placement audit pass. Native binding/proof providers,
atomic takeover, reset/wake and hardware qualification remain open. Hook860 is
separately gated pending baseline proof; catalog completeness is address coverage
only. No flash or native execution. See [batch evidence and limits](reverse_engineering/scheduler_all_entries.md).


## Insertion/conflict/retry native composition — 2026-11-15

Implemented disabled ROM-profile IP+6b0 insertion and IP+6a0 conflict entries,
refusal-time coarse writeback, publication/head-timer/retry/SW-request service.
Corrected duplicate-cookie preflight and start-callback timer-rearm restriction;
known start/alarm/frame retries now retain existing physical leases. Focused
sanitizers, full host gate and normal/diagnostic/enabled builds pass. Direct code
placement passes;22 indirect sites and full runtime qualification remain open.
No routes installed, native calls/traps executed or firmware flashed.
See [scope, evidence and remaining gates](reverse_engineering/scheduler_insert_entry.md).


## Arbiter removal native composition — 2026-11-15

Implemented disabled IP+6b8 removal thunk, model/publication/confirmed timer
service and separate opt-in task-excluded clock/timer support. Focused sanitizer
fixtures pass, including removal inside the start callback with programmer lease
retained. Full host gate and normal/diagnostic/ISR-enabled/task-enabled builds
pass. Direct placement passes (17 indirect sites remain unqualified).
Native failures trap instead of returning a fabricated0/2. No trap,
native route installation, hardware execution or flash performed.
See [scope, evidence and remaining work](reverse_engineering/scheduler_remove_entry.md).


## Slice native entry/service composition — 2026-11-15

Implemented seven default-OFF native slice wrappers, staged model/publication/
restart service, and separately opt-in saved-MIE task publication support.
Full host gate, focused sanitizers and normal/diagnostic/enabled builds pass.
Selected direct code placement passes;16 indirect sites and aggregate ISR/task
execution remain unqualified. No routes installed, native execution or flash.
See [implementation and exact limits](reverse_engineering/scheduler_slice_entry.md).


## Slice raw-entry adapters — 2026-11-15

Implemented captured-register adapters for seven slice operations, preserving
full-width input checks, native duration truncation and scan-restart intent.
Focused ASan/UBSan tests, full host gate, normal and retained-symbol builds
pass. Adapter direct IRAM closure passes (12 functions, no indirect sites).
No native thunks/routes installed or firmware
flashed. See [scope and ABI evidence](reverse_engineering/scheduler_slice_entry.md).


## Backend/runtime integration — 2026-11-15

Added owned end/skip retirement, kick service, arbiter and alarm/planner/slice
publication, ISR callback composition, runtime orchestration and a pre-packer
backing guard. All new native paths remain default OFF and uninstalled; no flash
or native execution. Focused ASan/UBSan tests, full host gate and all three firmware builds pass.
Direct runtime placement passes;27 indirect sites remain unqualified.
Raw API adapters, atomic full
route takeover and native reset/wake integration remain programming work.
See [implementation, evidence and exact remaining scope](reverse_engineering/scheduler_backend_runtime.md).


## Native programmer capture / command-bound retirement — 2026-11-15

Implemented default-OFF read-only software/hardware queue capture and frame
capture adapter, plus retirement tied to the completed callback command. The
command stays pending and its old physical lease stays held until an exact
one-entry pop/skip receipt. Wrong tickets/epochs/backing/state and aggregate
multi-entry final images cannot release it. Fixed command reuse after a genuine
retirement is tested across all16 ring positions and wraparound.

Focused ASan/UBSan, full host gate and three firmware builds pass. Direct IRAM
placement passes; two verifier sites and aggregate ISR/data/timing qualification
remain unresolved. Native hooks/per-entry interception and verifier wiring are
NOT installed. No flash, native queue writes, callback/skip execution or device
access. See [capture/retirement evidence](reverse_engineering/scheduler_program_capture.md).

## Completion driver / duplicate-callback guard — 2026-11-15

Implemented capture/scope/invoke/capture/close orchestration and a default-OFF
ISR three-register native frame adapter. Added a per-slot completion claim:
callback return never permits another invocation of the same held lease; only
an exact independent retirement clears the bit. This fixes a software gap found
during review, not a newly observed hardware failure.

Focused sanitizers, full receiver host gate and normal/diagnostic/enabled builds
pass. All16 positions, wraparound, statuses0/1/4, failure/retention paths and
interleaved-slot repeat prevention tested. Direct IRAM placement passes; five
indirect sites and aggregate ISR behavior remain unqualified. No native callback
executed, hook installed or firmware flashed. Native capture/per-retirement skip
interception and global handover remain. See
[implementation and evidence](reverse_engineering/scheduler_frame_driver.md).

## Programmer-completion successor scope — 2026-11-15

Implemented engine-owned completion scope for native raw statuses 0/1/4.
An exact queue slot/lease and exclusive observation are required. After the old
arbiter owner is removed, one same-cookie/same-family successor may acquire a
new immutable identity while the old programmer/backing lease remains held.
Nested dispatch, early retirement, a second successor and packet statuses 2/3
are rejected. Exact callback return closes only the scope; independent native
retirement evidence is still required. Changed queue/epoch or failed return
retains ownership and faults the engine.

Validation: focused ASan/UBSan engine tests, full receiver host gate, normal and
diagnostic firmware builds, and enabled retained-symbol build pass. The direct
IRAM closure for frame begin/end reaches 33 ELF functions and one pinned ROM
memset target, with no unresolved indirect sites. This does not qualify aggregate
ISR stack, data residency, timing or hardware behavior. Nothing flashed or
installed; native callback execution and per-retirement skip interception remain.
See [scope evidence and contract](reverse_engineering/scheduler_frame_successor.md).

## Native kick polling / skip normalization — 2026-11-15

Implemented default-OFF ISR getter polling for post-start completion: stable
zero can complete the barrier; nonzero retains it without clearing/calling skip.
Corrected skip receipts to accept the native two-to-one producer normalization,
with exact remaining-lease preservation and later pop tests.

Host/sanitizer gates, both default builds and enabled link pass. Direct poll
placement:41 ELF functions, no unresolved indirect targets in that selected
graph. No native poll/skip executed and nothing flashed or installed.

Identified the next concrete software gap: native skip callbacks can reschedule
the same LLD node before its old programmer slot retires. Explicit frame-callback
successor scope and per-retirement capture are needed before nonzero handling.
See [kick evidence](reverse_engineering/scheduler_kick_service.md) and
[successor contract](reverse_engineering/scheduler_frame_successor.md).

## ISR mailbox delivery / post-start barrier — 2026-11-14

Added default-OFF ISR delivery from the native mailbox into dispatcher pending
work, with exact owner/ticket checks and retained failed transfers. Fixed an
ordering gap: STARTED now holds a persistent post-start completion serial and
stops further callbacks/timer writes until the caller completes native kick/skip
work. New arrivals remain queued; acknowledgement does not retire radio leases.

Focused sanitizers, full host gate, both default builds and enabled retained link
pass. Direct ISR-delivery placement:24 ELF functions, no unresolved indirect
call sites in that selected graph. No flash, route install or live ISR execution.
Entry thunks still only post bits; native execution driver and actual kick/skip
handling remain. See [delivery and barrier contract](reverse_engineering/scheduler_entry_delivery.md).

## Native ACL ISR capture candidate — 2026-11-14

Implemented default-OFF native capture of ACL environment/radio/software/hardware
queue images, with double sampling, pinned route/mapping checks and current
engine callback verification. Added a separate allocation/cleanup ticket so
ordinary frame activity does not invalidate the long-lived binding.

Host gate, focused sanitizers, both default C3 builds and enabled retained build
pass. Direct placement audit:74 ELF functions/six pinned ROM targets, no unresolved
indirect sites in that selected graph. Fixed context1832B/output904B; aggregate
ISR stack and live native capture remain unqualified. No native reader was
executed, no route installed and no firmware flashed.

Next: native ISR callback driver, bounded entry execution and exact post-start
kick/skip/publication receipts. Other native producer bindings and controller
reset/sleep/coexistence handover also remain. See
[capture implementation and limits](reverse_engineering/scheduler_acl_capture.md).

## Callback composition / lifecycle observation — 2026-11-14

Joined engine ownership and ACL-source checks, and added exact software-to-hardware
publication attribution using the observed queue slot. Added allocation/cleanup
wrappers under the existing default-OFF epoch observer; this closes its missing
constructor/cleanup instrumentation for linker-visible qualified routes.

Sanitizers, full host gate and normal/diagnostic builds pass. Diagnostic ELF
initial table and reset-time constructor binding checks pass; no device execution
or flashing. These remain observations, not a native lifetime lock. Protected
entry/capture, backing, ISR closure and scheduler publication/handover remain.
See [composition and route evidence](reverse_engineering/scheduler_callback_composition.md).

## ACL callback/programmer source checks — 2026-11-14

Added ACL-specific read-only source and publication checks using recovered node,
link-ID and EM-selector data flow.6250 reconstructed-producer cases pass under
sanitizers. Also fixed callback-owner verification to reject copied geometry
that differs from the engine after a retry. No callback or native route uses
these checks yet; protected capture, lifetime/backing and ISR binding remain.
Original cleanup frees before clearing its table entry, so nonnull-table equality
is insufficient lifetime evidence. This is static ordering, not an observed race.
See [ACL source evidence](reverse_engineering/scheduler_acl_source.md).

## Engine callback ownership check — 2026-11-14

Added a read-only verifier linking copied native callback operands to the exact
current engine callback key, retained event/current timing, separate alarm
lifetime and both timer-owner epochs. Sanitized engine tests pass for start,
cancel and alarm dispatch plus stale/mismatched requests. Full host gate and
normal/diagnostic C3 builds pass. This closes a component
consistency gap; producer-specific native backing, awake/lifetime and ISR
execution remain open. No flash, route installation or player change.
Details: [callback verification](reverse_engineering/native_callback_dispatch.md).

## Callback operand snapshot check — 2026-11-14

Added a read-only matcher for native callback target/argument evidence, with
separate node and planner-tag conventions recovered from original ROM. Focused
sanitizer tests pass for all four domains and truncated/mismatched snapshots.
Full receiver host gate and normal/diagnostic C3 builds pass.
It is a building block for the context verifier, not live lifetime/ownership
proof or an installed callback service. No flash or callback invocation.
See [callback evidence](reverse_engineering/native_callback_dispatch.md).


## ISR HS/HUS timer service candidates — 2026-11-14

Added a default-OFF shared-context ISR candidate for both timer setters and
paired operand readbacks, using evidence-backed native SDK calls. Together with
the clock candidate this covers seven supplied service sites in source; none is
installed into a native scheduler owner. Callback dispatch/context remains open.

Full host gate, normal/diagnostic builds and enabled retained link pass. Direct
placement audit passes for 46 ELF functions and five pinned ROM targets. Fixed
context is148 bytes; aggregate ISR stack and hardware timer semantics remain
unqualified. No flash or player change. See
[timer service evidence and limits](reverse_engineering/scheduler_rt_timers.md).


## ISR clock binding candidate — 2026-11-14

Recovered the ROM clock getter's hidden OSI critical-hook calls and cross-checked
them against pinned IDF source and compiled table bytes. Added a separate default-
OFF ISR-only clock binding: validates module/OSI identity and slots, independent
owner epochs, ISR/MIE context and DRAM outputs before/after the original getter.
Existing task-only setters, readbacks and callback helper remain task-only.

A same-image manifest tool verifies expected critical-wrapper addresses from ELF
symbols and OSI table bytes. Direct linked placement checks pass for the reader
and, separately, the SDK critical wrappers and their callees. Runtime wake/lifetime,
composite context wiring, combined stack, hardware timing and remaining timer/
callback bindings are still unqualified. No native route or application uses the
reader; no firmware flashed. See
[clock evidence and remaining bindings](reverse_engineering/scheduler_rt_clock.md).

Validation: full host gate, normal/diagnostic builds and enabled retained clock
link build PASS. Explicit reader/SDK-wrapper audit PASS (25IRAM functions, three
ROM targets). Hardware context, data/lifetime and stack behavior remain untested.

## Scheduler IRAM path / stack reduction — 2026-11-14

Added opt-in core IRAM placement and an actual linked-code audit. The retained
RT-core diagnostic links:136reachable ELF functions are in IRAM, with three helper
targets verified in the pinned ROM. Eight supplied callback/service sites remain
indirect and unqualified; this is not complete ISR closure.

Found oversized automatic frames relative to the configured1536byte ISR stack.
Moved live retry workspace/results to fixed state and removed the calendar copy
and request-array copies. Commit fell928->128bytes; live retry1184->144bytes.
Failure-atomic public behavior and transaction ordering are preserved. Combined
stack use still needs callback/service qualification; ISR stack size is unchanged.

No flash, route switch or player-path change. Placement defaults OFF. Remaining
native context/dispatch/publication/handover gates and detailed results:
[IRAM and stack evidence](reverse_engineering/scheduler_rt_placement.md).

Validation: full receiver host gate, both normal/diagnostic builds and separate
retained-root IRAM link build PASS. Direct placement audit PASS; indirect code,
data/context and combined ISR stack qualification remain incomplete.

## Native entry shim — 2026-11-14

Added default-OFF C3 HS/HUS/SW entry thunks and a fixed28-byte mailbox. Enabled
entries only retain source bits; they never call the engine/RTOS, allocate or log.
Task-side transfer preserves newly arriving bits and restores captured bits on
failed delivery. Unexpected/stale/faulted use cannot silently reset ownership.

The enabled actual-C3 object audit confirms the entry/helper code is in IRAM,
mailbox in DRAM, no engine/RTOS/heap/logging calls in that path, and32bytes combined
source/helper stack excluding the native outer ISR. This is compiled structure,
not live interrupt/latency/cache-safety qualification.

No route was installed and no firmware flashed. The mailbox does not yet wake or
run a real-time owner. Remaining: bounded native dispatch, entry/context binding,
controller-state publication, callback/engine IRAM closure, kick handling,
sleep/coexistence handover and reset/reinstallation. See
[entry evidence and limits](reverse_engineering/scheduler_native_entry.md).

Validation: complete receiver host gate and both normal/diagnostic C3 builds
PASS, plus isolated enabled target compilation and entry-path object audit.
Native-entry execution remains OFF; hardware behavior is untested.

## Bounded pending-work dispatcher — 2026-11-14

Added fixed-storage generation/epoch-bound HS/HUS/SW work latching and bounded
ordered dispatch. Callback reposts and busy commands retain work. Timer rearm
intent persists until its bound service confirms write/readback; a notification
during that setter survives. Unknown callbacks, epoch changes or partial timer
commands stop dispatch and retain uncertainty. Unrelated raw IRQ bits remain
available to native handlers.

This is serialized component code, not a concurrent ISR implementation. No native
handler, route/list/global pointer or player path was replaced and no firmware
flashed. Native entry/ack attachment, interrupt serialization/IRAM closure,
kick-delay execution, real context/backing proofs, sleep/coexistence handover and
reset handling remain. See [dispatcher evidence and contract](reverse_engineering/scheduler_dispatch.md).

Validation: full receiver host gate and normal/diagnostic C3 builds PASS.
Actual-target object audit found no allocation/logging helper references; each
dispatch/apply own stack frame is112bytes, excluding callees. No ISR qualification.

## Deferred cancellation / start-loop integration — 2026-11-14

Component dispatch now permits deferred cancellation callbacks alongside active
programmed events, and permits preparation/timer arming while deferred
notifications remain queued. Native ROM instructions independently confirm those
paths do not require the active event to finish first. Start callbacks, open
cancellation passes and uncertain ownership remain serialized/guarded.

Focused sanitizer tests pass for same-cookie successors, preserved active leases,
callback-created next-pass work and independent final cleanup. No native ISR,
route/list/global pointer or player path was switched, and no firmware flashed.
Remaining native integration and exact evidence:
[deferred dispatch](reverse_engineering/deferred_dispatch.md).

Validation: full receiver host gate and normal/diagnostic pinned C3 builds PASS.
These results cover offline/component behavior only.

## Successive preparations and skip integration — 2026-11-14

Implemented component-side active-pointer supersession: the engine can prepare
successive pending events while earlier programmer leases remain held. It now
also handles a separately observed state6 non-head skip retirement and can arm
the next pending timer after the current callback returns. No native route,
list/global pointer, hardware state or player path was changed; no flash.

CONFIRMED static evidence: the pinned native start ISR loops after callbacks and
calls IP+6d0 (skip ISR), not the end wrapper. The skip routine can retire a later
slot without retiring an earlier one. Component sanitizer tests cover three
outstanding preparations, exact middle retirement, stale/state/scope refusal and
subsequent cleanup across the hole. This removes previous component restrictions;
it does not establish live native multi-preparation or global takeover.

Remaining: native entry/list/active-pointer publication, actual kick-delay/skip
callback integration, deferred-cancel/IRQ routing, context/backing proof,
IRAM/sleep/coexistence ownership, reset handling and hardware qualification.
See [evidence and implementation](reverse_engineering/start_isr_skip.md).

Validation: full receiver host gate and both normal/diagnostic pinned C3 builds
PASS, including focused ASan/UBSan suites. No hardware behavior was tested.

## Scheduler implementation batch — 2026-11-14

No flashing or live route activation. The reusable scheduler now has a unified
fixed-storage engine joining arbiter/event lifetimes, separate programmer leases,
callback dispatch, deferred retry, planner, slice state and independent HS/HUS
services. Added raw native arbiter/planner staging, complete IP-table clone
staging, whole-queue publication/pop observers, optional task-only callback and
HS timer bindings. All native execution options remain OFF by default.

CONFIRMED by host checks: retry aging is retained even on failed reinsertion;
original submission snapshots stay immutable while committed current timing is
used for dispatch. Sparse queue retirement is accepted only from exact full-image
observations. Foreign descriptors, stale coarse values and missing exclusive-scope
proof refuse. No raw queue word is treated as an inferred physical backing pointer.
Planner interval/offset/conflict search and slice arithmetic are implemented in
bounded component cores; their native publication remains separate work.

Validation: complete receiver host gate PASS (including sanitizer scheduler
suites); normal and diagnostic pinned ESP-IDF C3 builds PASS. Native callback,
HUS timer and HS timer sources also compile with actual target build flags and
their execution/MMIO options enabled in isolated objects. Build defaults were not
changed. No hardware execution, ISR/IRAM timing or global takeover is established.
The target build caught two misleading-indentation warnings in new engine timer
wrappers; these were fixed before both builds passed. A new retry dispatch test
initially used native remove mode1 (a deliberate non-active no-op); changing the
fixture to mode0 corrected the test rather than changing recovered semantics.

The full scheduler replacement is **not complete or active**. Native raw-entry
frontends, global/list/active-pointer publication, real callback/backing context
binding, multi-preparation/kick-delay ISR behavior, IRQ/IRAM/sleep/coexistence
handover and reset/reinstallation still need implementation/qualification.
Native planner hooks/conflict lifetime and slice restart/configuration effects
also remain. These are software integration gates, not demonstrated silicon
limitations. The existing player path has not been switched to the engine.

Details: [engine](reverse_engineering/scheduler_engine.md),
[retry](reverse_engineering/scheduler_retry_bridge.md),
[planner](reverse_engineering/planner_scheduler.md),
[raw planner adapter](reverse_engineering/planner_native_adapter.md),
[slice](reverse_engineering/slice_scheduler.md),
[route image](reverse_engineering/scheduler_route_image.md),
[programmer observations](reverse_engineering/programmer_observation.md),
[callback binding](reverse_engineering/native_callback_dispatch.md),
[HS binding](reverse_engineering/alarm_native_timer.md).

Next experiment/work: implement and verify the native start-ISR integration,
including the archive's kick-delay path, before publishing any replacement table.
Do not interpret complete host coverage of event-family labels as native LLD
callback qualification. No new device crash/assert was possible in this offline
batch; absence of a crash is not a live stability result.

As of 2026-10-14: single selected BIS playback works, including selection of BIS2 from a two-BIS BIG. Three copies and common BIG control are handled in the qualified single-BIS profile.

Two-BIS diagnostic: first copies of BIS1/BIS2 and common control use independent activity records. Both LC3 channels decode, but only BIS1 reaches playback/public channel callbacks. A static eight-frame worker ring moves the second decoder out of the radio owner task. Thirty-second runs retired cleanly. An earlier intermittent radio stall remains unresolved.

An 8.6 ms scheduler reservation passed bounded two-BIS queue retirement, compared with the normal 9 ms reservation. It showed more lost SDUs (74 vs34 in the preceding run), so it is not a production default. PCM drops/underruns also remain in the dual-channel diagnostic. Logs and firmware are intentionally not included.

Remaining priorities:

1. Separate remaining backend startup orchestration from the player.
2. Resolve delivery/PCM pressure and intermittent radio retirement stall.
3. Qualify both-BIS retransmission recovery, public two-channel delivery and stereo playback.
4. Implement ISO timestamps, timing metadata and bounded SDU delivery delay.
5. Narrow independent reservations and qualify ACL/control coexistence.
6. Qualify encrypted/framed broadcasts and broader transmitter profiles; current public admission remains restricted.
7. CIS establishment/receive and full official API compatibility remain later work.

## Delivery observations, 2026-10-14

Added an advisory task-only SDU queue observer: input/output depths and drops, plus maximum output-ring residence in controller half-microseconds. A producer timestamp is published with each delivery; the consumer updates an atomic maximum after copying it. This measures task delivery wait, not DAC latency or an official ISO timestamp.

The relocated normal single-BIS1 player built and ran for a 25-second capture: final progress 2,194 decoded frames, seven missing frames, zero decoder errors, zero PCM queue drops, two I2S underruns (including startup). Maximum observed output-ring wait was 21,696 microseconds; input/output ring drop counters remained zero. No observed assert/reset. Serial was closed; this new-repository image remains installed.

CONFIRMED: delivery wait can exceed one audio frame without ring overflow. UNKNOWN: whether synchronous progress logging, decoding load or another task causes the maximum. Next isolate logging/load and record delivery residence alongside stale-SDU/PCM events. Do not attribute the delay to RF or change radio windows based on this counter alone.

The [CIS assessment](cis_feasibility.md) separates reusable BIS infrastructure from the unproven ACL coexistence and timed response paths.

## Output-ring consumer fix, 2026-10-14

The receive owner previously formatted and wrote all periodic progress messages synchronously inside `rx_loop_stop`, after its SDU drain. These writes could hold the output-ring consumer up while the higher-priority SDU worker continued publishing deliveries.

Replaced these live progress writes with a four-record static SPSC snapshot ring. A static 3,072-byte, priority-1 logger task formats/writes the copied counters. The owner only copies a bounded record and notifies the logger; a full diagnostics ring drops a summary rather than blocking audio. Codec, radio timing, SDU delay, PCM buffers and I2S settings are unchanged. Advisory snapshots never authorize ownership changes or restart.

CONFIRMED: target build and fourteen host suites passed. The 55-second live capture had no missing frames or decode errors in its final progress, no PCM or SDU ring drops, and one startup I2S underrun that stayed flat. Output wait maximum was8,741us at the first progress report and stayed flat, compared with21,696us in the prior synchronous-logging run. No observed assert/reset. The new image remains installed; capture is outside Git.

LIKELY: synchronous progress logging caused the previously observed steady-state delivery stall. This test supports that diagnosis but is not a controlled RF loss comparison. Residual startup wait below one frame is separate from the removed periodic blocking. Simultaneous two-BIS and long-run qualification remain outstanding.

## Dual-BIS logging retest and identity metadata

The bounded 45-second dual-BIS test delivered 4,488 valid SDUs and 14 losses, with zero stale deliveries. Maximum output-ring wait was 1,490 µs. PCM and ring drops were zero; all 13,659 native events retired cleanly. This extends the logging fix to both BISes for the tested workload. The source carried silence for much of the run, so sustained complex stereo audio remains unqualified.

Added component-owned BIS identity metadata, with host tests for validation and preservation. The public API still admits one BIS. See [details](dual_bis_progress.md). Unlimited playback is restored; the metadata-only change has not been flashed.

## Public two-BIS stereo and recovery, 2026-10-14

CONFIRMED in a bounded live nRF test: optional `C3_CIS_RE_DUAL_BIS_BACKEND` exposes two official receive channels, independent sequence/deduplication/loss queues, and stereo playback with independent PLC. With `C3_CIS_RE_DUAL_BIS_RECOVERY`, seven native jobs cover three copies per BIS plus BIG control. The tested profile is unencrypted, unframed, two BISes, 48 kHz, 100 bytes/channel/10 ms, 2M, BN=1, PTO=0, NSE=IRC=3. ACL must remain idle; reservation remains 9 ms.

The seven-job test delivered 3,993 valid SDUs and nine missing SDUs through public callbacks, with zero callback/decode errors, two connections and two disconnections. Both channels recovered missed first copies (at least seven each); duplicate copies were discarded. All 14,343 jobs retired, all seven completion bits were present, and cleanup was confirmed. PCM drops were zero; one startup underrun remained flat. The nine losses appeared at startup and remained flat thereafter. The raw packet ring dropped 23 copies; this is not full long-run qualification.

DISPROVEN: the initial zero-job result established a silicon limitation. A mistaken use of the expanded token mask required eight-byte descriptor alignment, although the recovered descriptor ABI requires four-byte alignment. Restoring the four-byte check enabled reception. An earlier bootstrap refusal remains an intermittent startup observation, not a hardware conclusion. Never reuse retained ownership after a failed receipt.

Sixteen host suites and the target build passed. Feature flags remain opt-in; recovery requires eight native activities and completion tracing disabled (the older trace joins support fewer slots). ISO timestamps, encrypted/framed profiles, tighter reservations, ACL coexistence, robust cold-start qualification and CIS remain outstanding. Captures and binaries are outside Git.

## ISO receive timestamps, 2026-10-14

Implemented official `ts` plus `ESP_BLE_ISO_FLAGS_TS` for admitted unframed BIS SDUs, including scheduled losses. Timestamp uses the common BIG synchronization reference, excluding copy arrival and presentation delay. Single selected BIS2 is normalized back to the BIG anchor; dual channels share one wrap extension. Host timing tests and the player target build pass. No flash or live timestamp test was performed. Accuracy inherits estimated radio anchors; live drift/wrap and multi-speaker alignment remain unqualified. See [timestamp contract](iso_timestamps.md). Sample flag checks now accept TS alongside VALID/LOST.

## Discovery/startup extraction, 2026-10-14

Moved normal PA event draining, selection waiting, application-stop admission, guarded lost-sync recovery and native BIG handoff into `c3_native_receiver_discovery`. Startup now commits the matching reusable scan configuration after attachment/scan succeeds. The player calls begin/wait/handoff; its custom service callback is required only for cancellation diagnostics. Existing PA release/reset/freshness, ACL-idle and cleanup gates are retained. No new radio settings, callbacks, tasks or allocation paths. Target build and sixteen existing host suites pass; no flash/live discovery qualification. Full profile/SDU/run/cleanup orchestration extraction remains next. See [startup integration](receiver_startup.md).

## Profile, paired delivery and native run extraction, 2026-10-14

The player now calls component candidate preparation, paired SDU delivery and native run/shutdown. Official BIS selection and matched48k100 FL/FR admission occur before radio backing writes; paired encoded views share BIG timing and remain borrowed. Native command service surrounds the existing receive loop/ordered cleanup; a service error requests retirement and retains a failed receipt rather than forcing detach. LC3 and I2S remain application work. The final native detach still follows application output/lifecycle receipts.

CONFIRMED: warning-free target build and sixteen host suites, including new malformed paired-view and two-BIS profile rejection cases. No flashing/live qualification. UNKNOWN: hardware callback/stack behavior of the extracted service and error path. Remaining: move packet/BIG-control and single-SDU routing out of the player and consolidate the top-level owner configuration. See receiver_startup.md.

## Packet router and compact acquisition, 2026-10-14

Moved normal packet/BIG-control admission into fixed component-owned routing state. Native scheduled metadata supplies BIS/copy identity; compiled configuration supplies the logical control slot. Component applies map/termination and CSSN watch state; example keeps task-side diagnostics and encoded queue submission. Failed map publication or diagnostic filtering does not acknowledge CSSN; termination preserves its first reason and blocks audio. Wrong identity/size now cannot advance the audio CSSN watch. The normal player also combines discovery selection and native handoff through `c3_native_receiver_acquire`.

CONFIRMED: warning-free player target build and seventeen host suites, including a new packet-router safety suite. No flashing/live qualification. Acquisition failure/cancellation and radio ownership receipts remain explicit; no forced teardown, radio-window changes, new tasks or allocation paths. Remaining: single-channel encoded delivery and a smaller top-level receiver owner/run configuration. Official common_init/big_sync still require backend integration setup.

## Encoded queue/delivery service, 2026-10-14

Normal player now uses the reusable encoded service for worker/pair submission, single SDU shape/sequence admission and single/paired official dispatch. The optional single receiver observer runs after ISO dispatch and no longer forwards the same frame again. Fixed dual storage is reused by pointer; no extra dual queue, task or heap allocation. Startup requires acquiring state and stopped/drained worker receipt before resetting encoded state. Existing SDU delay, per-service decode budgets and radio settings remain unchanged.

CONFIRMED: target build and eighteen host suites including a new encoded-service suite. No flashing/live qualification. Native callback bridging and lifecycle guards remain target-build validated only. Remaining: consolidate top-level owner configuration/lifecycle hooks and runtime-qualify the accumulated extraction/timestamp changes.

## Native owner configuration/lifecycle, 2026-10-14

Normal player uses one fixed native-owner configuration. Component defaults now own native startup, discovery configuration, rearm, acquisition disable, clean native retirement and controlled idle waiting. Application retains official callback initialization, per-session playback/diagnostic reset, stream run, completion diagnostics and optional reason/path policy. Failed native receipts cannot be overridden by an application completion result. No new tasks, dynamic allocation or radio settings.

Fixed a generic controlled-wait context bug: the wait hook now receives the application's original context rather than the owner adapter pointer. CONFIRMED: exact-context host regression and all eighteen suites pass; player builds without warnings. Native lifecycle defaults remain target-build checked only. No flash/live test. Next integration step: ready-made stream-run adapter, then qualify the accumulated timestamp/extraction changes on hardware when flashing is requested.

## Reusable stream adapter, 2026-10-15

Implemented a fixed-state stream-run adapter for acquisition/profile/router/encoded delivery and supervised radio/worker retirement. Added `examples/iso_receiver`, an encoded-only official ISO callback application without LC3/I2S/ADF dependencies. Optional task-side output/frame hooks preserve application playback policy. Dual tail draining is bounded and counts queued valid copies instead of generating future PLC indefinitely. Failure retains stream ownership/state.

Fresh example builds exposed prerequisites absent from saved defaults and an archive-link dependency on the player's diagnostic hook calls. Defaults now explicitly enable periodic/DTM backing and cache-safe GPTimer controls; the enabled LLCP wrapper is explicitly retained by the linker. No controller ABI or RF programming changed.

The existing player still uses its current run assembly; the new adapter is exercised by the encoded-only example before hardware migration. New lifecycle, callback cadence, static stack headroom, cancellation/error retirement and continuous reception need live qualification. No flashing performed.

Validation: encoded-only and player target builds PASS without compiler warnings; eighteen host suites PASS. The new adapter is linked in the encoded-only executable. These checks establish packaging/build correctness, not live receiver reliability.

## Codec-independent paired receiver, 2026-10-15

Removed the historical codec-mode gate from the two-BIS component build. Inspection confirms radio job metadata, profile admission, packet routing, encoded pair queues and official ISO dispatch do not call the LC3 decoder. Existing eight-activity, seven-job, timing, BASE and ownership requirements remain enforced.

`examples/iso_receiver` now supports an optional BIS1/BIS2 request through the official BIG API, with static dual queues and independent callback counters/data paths. Default one-BIS mode remains available. The paired build provides its SDK overlay and requires a separate sdkconfig; no source radio/register/timing changes and no new heap allocations.

This advances reusable two-channel encoded reception; the speaker remains on its current application assembly and installed firmware. Live adapter/reacquisition/stack qualification is still outstanding. No flashing performed.

CONFIRMED (build only): fresh paired encoded example links without codec sources, effective activity count8, binary0x8db00 (45% partition free). Single example/player regressions and eighteen host suites pass. UNKNOWN: live callback/reception/stack behavior of the new paired application.

## Player stream integration, 2026-10-15

Added an opt-in adapter-backed player run (`C3_SAMPLE_STREAM_ADAPTER`, defaultOFF). Receiver orchestration now runs inside the reusable component on this path; player callbacks retain codec/PCM policy. Single SDU and paired decoder code is shared with the original path, with ISO dispatch kept upstream. A new optional owner-task poll hook publishes existing asynchronous progress snapshots. No new decoder, dual queue, logger task, radio timing or DAC/buffering policy.

CMake admission excludes legacy diagnostic/injection paths and requires normal native BASE/LC3/control reception with 1 kHz ticks. Clean output drain/decoder close follows confirmed radio/worker retirement. Failures retain state; advertising restarts only on a clean stream receipt. The original path remains available and default. UNKNOWN: live audio equivalence, startup/stop/reacquisition and stack headroom for this opt-in integration. No flashing performed.

CONFIRMED (build only): adapterON two-BIS player, adapterOFF original player and both encoded examples build without compiler warnings; eighteen host suites pass. Local player build/cache is back on the original path (OFF). New adapter image0xb43d0 versus original0xb8480. No runtime migration or flashing.

## Built-in native stream ownership, 2026-10-15

Native owner now runs a configured fixed stream directly, binds discovery internally and supplies the stream disconnect reason. Encoded example and adapter-backed player no longer need custom run/reason glue. Configuration is preflighted before initialization/scan; conflicting run modes/discovery bindings, active stream reuse and invalid stream shapes are rejected. Existing runtime ownership and retained-failure guards remain.

Fixed opt-in player advertising order: resumption now follows successful native detach/path-status/application checks, rather than preceding them after radio cleanup. A later failed native/path receipt can no longer leave this opt-in path advertising. UNKNOWN: runtime ordering/error injection/reacquisition/stack behavior until live qualification. Original player stays default; no flashing performed.

CONFIRMED (build only): all four target variants above pass without compiler warnings; eighteen existing host suites pass. New native-owner branch and advertising order are not host/runtime validated. Local player cache returned to the original path (OFF). Encoded example preserves a specific terminal error on service failure. No flash or change to installed firmware.

## Native-owner host validation, 2026-10-15

CONFIRMED in the host model: production native-owner admission/lifecycle code passes sixteen isolated failure/restart scenarios using real IDF ISO types, mocked OS/discovery/stream/detach boundaries and the actual generic service state machine. Invalid preflight leaves the owner and startup counters unchanged; failed native receipts cannot be masked by a permissive application callback; custom/built-in runs, lifecycle/stream context, clean completion order and controlled restart pass. Total host suites19. No new production failure reproduced.

Initialization ordering is covered: application callbacks may populate initially empty ISO init information before discovery; preflight must not assume initialize has already run. The stream shape validator is now in a small standalone component source and is exercised directly by the owner test. UNKNOWN: real RTOS interleaving, controller/advertising completion, RF, stack and playback equivalence. No flashing performed.

Target builds for encoded receiver and original player PASS without compiler warnings after extracting the production shape validator. Compile manifests confirm the validator is linked and host-only RTOS headers are absent. No new native-owner defect reproduced; no RF behavior changed or tested.

## Stream adapter failure validation and source liveness, 2026-10-15

CONFIRMED (host regression): encoded-queue REJECTED results previously incremented `audio_packets` and refreshed `last_audio_us` despite failing encoded admission. An out-of-clock-range anchor reproduced the erroneous source-liveness update. The adapter now increments rejected records and excludes them from source liveness, allowing the existing silence policy to expire. Valid duplicates/late copies and local backpressure still count as source activity. No radio programming or delivery-delay change.

New twentieth host suite executes production stream/config, encoded queue/sequence/view and stop-policy code with mocked native/worker/radio boundaries. Twenty-five isolated scenarios cover clean reuse, bounded delivery, duplicate suppression, dual tail draining, frozen-clock timeout, cancellation, retained failure, each startup/run/output error and rejected-versus-backpressure liveness. Total host suites20 pass. This establishes task-side model behavior, not actual RF, callback cadence, controller retirement or playback equivalence. No flashing performed.

Speaker advertising remains the test name `C3-CIS-baseline` and test GATT service. Current BIS radio ownership suspends stock advertising/ACL; adapter-path resumption follows successful native completion. Phone-assisted source selection needs future BASS/control-plane work and qualified control ACL coexistence. No BLE Audio speaker advertising or BASS capability is claimed by this change.

## ISO receive observations, 2026-10-15

Added optional per-channel `c3_native_receiver_get_rx_stats` diagnostics inside
the reusable ISO relay, without changing official API signatures or coverage.
Fixed owner-task counters expose admitted valid/lost SDUs, later-copy recovery,
sequence rejection, delivered bytes/callbacks, and latest official ISO metadata.
The snapshot remains available through disconnect until detach; successful
attachment resets it. No callback allocation, logging or controller reads added.

CONFIRMED: twenty-one host suites pass, including the actual native relay with
real pinned SDK ISO types and simulated task services. The new check covers
sequence wrap, duplicate/stale rejection, lost delivery, later-copy counters,
path-disabled admission, callback-visible metadata, task/ISR restrictions and
reset/detach lifetime. Single/dual encoded examples and the original player build.
No flashing or new RF/RTOS concurrency qualification. Next: exercise these relay
observations with paired public channels and qualify the extracted startup path
on hardware when flashing resumes. Advertising/BASS remains above ISO.

## Paired ISO relay regression checks, 2026-10-15

CONFIRMED: twenty-two host suites pass. The new real-relay two-BIS suite covers
official BIG sync, BIS identity, callback order, equal stereo timestamps across
controller wrap, independent sequence/recovery counters, each output path's
removal/reinstallation, and deferred exactly-once termination notifications.
No production behavior, official API coverage or firmware configuration changed.
No flashing; RF timing, extracted startup and long-run stability still need
hardware qualification. Next hardware experiment remains minimal encoded receiver
startup/sync/delivery/termination/restart, followed by paired-channel comparison.


## Coverage automation and example diagnostics, 2026-10-15

Added an automated pinned-header/definition/README coverage guard with six
positive/negative tests. Official API coverage remains 8/21 functional; the
remaining 13 functions retain explicit unsupported behavior. The encoded receiver
example now uses owner-published component-statistics snapshots instead of
maintaining duplicate counters in its receive callback. A static overwrite queue
keeps formatting/logging on the normal logger task; snapshots include session,
valid/lost/recovered SDUs, rejected sequences, callbacks/bytes and ISO metadata.

CONFIRMED: all 22 host suites plus coverage checks pass; single/dual encoded
firmware builds pass without warnings. No flash. UNKNOWN: live logging/stack
impact of the updated example. Next hardware test remains startup through clean
termination/restart of the reusable encoded receiver, then paired-channel checks.

## Reusable player path flashed, 2026-10-15

The installed image is now source7e4bc52 player with the opt-in component stream
adapter enabled, dual-BIS recovery and the existing9ms reservation. A30-second
boot capture showed initial timeout/clean retry, successful two-channel connection
and stereo decoding. Final valid2596/2597, lost5/4, recovered13/50; decode errors0,
SDU ring drops0, PCM drops1, I2S underruns1. No observed assert/reset. Serial closed.
This supersedes earlier build-only status for the adapter's bounded playback path;
it does not qualify long-run playback, timestamp accuracy or final-stream cleanup.
The encoded-only statistics example was not flashed. Default source option remains
OFF; local player build cache is ON to match the installed test image.


## Stock BAP sink integration audit, 2026-10-15

Read-only trace completed against the pinned SDK and H4 audio archive. CONFIRMED:
BAP calls internal bt_iso_* functions directly and expects stock PA object/listener
state, so our public header coverage is insufficient for unchanged BAP reuse.
Also CONFIRMED: H4 audio objects use single-float ABI versus C3 soft-float; a
relocatable link probe fails explicitly on that mismatch. This is a packaging/host
integration blocker, not proof of a C3 radio limitation. No ABI flags patched.

Documented exact call relocations and integration gaps (task ownership, intentional
PA teardown, codec path requests, BIS mask conventions, termination and resources),
plus implementation order. Added a read-only archive inventory tool. No BAP bridge
or new RF functionality implemented; installed player remains unchanged. Next:
recover BAP PA/data-path callbacks and select a compatible source-port or qualified
archive-adaptation route. Details in reverse_engineering/bap_sink_integration.md.

## BAP callback and raw-I/Q follow-up, 2026-10-16

CONFIRMED by archive call sites plus a compile-only C3 header probe: BAP's default
HCI/non-transcoding data path matches our transparent path; no relaxed path
validation is needed for that default. PA callbacks depend on saved stock object
identity and listener registration. A read-only probe/tool records public codec
and path layout evidence, without guessing opaque BAP structures. Stock BAP
reuse still needs compatible code packaging, PA lifetime and owner dispatch.

Separately inspected ESPARGOS C3 SDR capture code. Our pinned RF-test archive
corroborates its capture control/SRAM-owner addresses, but our player link map
shows the capture bank overlaps live data. Raw I/Q is a possible isolated RF
diagnostic, not an ISO implementation or safe drop-in player feature. See
reverse_engineering/c3_raw_iq_capture.md. No firmware changed/flashed; no MMIO
writes. Next implementation route remains a compatible source-level BAP subset.

## Source-level BAP mask/path implementation, 2026-10-16

Added opt-in allocation-free BAP admission helpers using actual public SDK types:
BIS mask/ascending stream selection for BIS1/2, plus default HCI/transparent path
mapping. NO_PREF is deterministic; explicit unsupported/overcapacity requests
are rejected without changing outputs. These are component extensions, not a
complete BAP sink or new official API functions. No stock Audio/ISO configuration
or H4 archive is enabled. The existing paired relay host test now uses these
helpers to request/configure its real ISO channels. Installed firmware unchanged.

Validation: 23 host suites and six coverage-checker tests pass. Single/dual encoded
builds with helpers ON and player regression with helpers OFF pass without compiler
warnings. No flashing or runtime qualification; default option remains OFF.

## Source-level BAP sink state, 2026-10-16

Added optional fixed sink state for public source identity, parsed BASE/BIGInfo,
admitted profiles and stable application BAP stream pointers. A generation tags
receipts to reject stale events after PA-handle reuse. Explicit local handoff
preserves selection; actual source loss requests stop. Failed retirement retains
state and blocks reuse. No opaque BAP object layouts, controller writes, heap or
callbacks are introduced. The state model is not yet wired to the live backend
or official BAP sink entry points; installed speaker remains unchanged.

Validation: 24 host suites and six coverage-checker tests pass; single/dual encoded
builds with the experimental state model enabled pass without compiler warnings.
Full public BAP header compilation uses the pinned subgroup bound without enabling
stock BASS/Audio. Next: stable codec/QoS/ISO bindings and tagged acquisition events
into this state model, followed by callback ordering and complete cleanup tests.

## Source-level BAP stream binding, 2026-10-16

Added fixed codec/LTV, BAP QoS and native ISO channel storage for selected streams.
Official BIG sync and native relay callbacks now drive public BAP stream
connected/started/receive/disconnected/stopped notifications through this opt-in
bridge. Default path setup precedes started; SDU metadata is forwarded unchanged.
The bridge rejects foreign/ISR access, retains failed retirement and requires
native detach before pointer restoration/reuse, including pending cancellation.
It does not fabricate opaque endpoints/groups or preserve BASE codec metadata.
Live discovery/acquisition wiring and official BAP sink entry points remain next;
installed player unchanged.

Validation: 25 host suites (nine isolated bridge scenarios), six API-checker tests
and single/dual encoded plus player target builds pass without compiler warnings.
The bridge's owner gate is independent of optional timeout policy, explicitly
tested with fallback silence disabled. No flashing or live acquisition wiring.

## BAP source-tagged event admission, 2026-10-16

Added an owner-side dispatcher for parsed metadata, real PA loss and confirmed
local PA release. Generation, PA handle, Broadcast_ID and advertiser address,
address type and SID must all match before a state transition. Rejected and
repeated release events leave state unchanged. This remains opt-in and is not
wired into the live discovery/player path; official BAP sink entry points are
still pending. Metadata pointers are borrowed during dispatch only.

Validation: all 25 host suites and six API-checker tests pass; the single-BIS
encoded target with BAP contract enabled builds successfully. No radio changes
or flashing. Next: integrate the acquisition receipt and reconcile its final
post-release metadata refresh before enabling live BAP stream startup.

## BAP acquisition bridge and final snapshot gate, 2026-10-16

The experimental stream binding can now call the existing owned acquisition
handoff. It arms local PA termination, consumes the successful release receipt,
then validates the final drained snapshot before controller preparation. Selected
BASE fields (including presentation delay/location/subgroup) must match; transport
must be unchanged/non-older. Dynamic offset/map/count updates are admitted.
Failure retains accepted BIG, stream pointers and sink state for normal teardown.
No RF or controller ABI changes. The discovery/player frontend does not yet call
this bridge, and official BAP sink functions remain unimplemented.

Validation: 25 host suites, now eleven isolated binding scenarios, plus six
API-checker tests; encoded single-BIS experimental and normal player target builds
pass. Release and refresh failures use simulated acquisition receipts, not live
hardware. No flashing. Next: frontend source selection/open and accepted BIG
publication followed by this handoff, with explicit retirement on every failure.

## Encoded BAP frontend integration, 2026-10-16

The opt-in `C3_ISO_RECEIVER_BAP_STREAMS` encoded example now calls the binding
from actual discovery/startup code. It matches announcement identity to PA sync,
checks the established acquisition handle, opens/selects public BAP streams,
publishes BIGInfo, submits official sync and performs owned handoff. The existing
stream profile/RX/encoded delivery loop is reused via an optional acquisition
callback; NULL preserves normal ISO-only startup. Clean completion releases the
binding after native disconnect/detach; failed receipts retain state. Real PA loss
before local release blocks handoff; the confirmed local release's queued loss
notification does not stop the logical sink again.

Validation: all 25 host suites and six API-checker tests pass, including six
frontend scenarios in both one- and two-channel variants, plus generic custom
acquisition dispatch. Single/two-BIS opt-in target builds and normal speaker
regression build pass without compiler warnings. Host discovery/release receipts
are simulated; RF and callback stack/load qualification remain UNKNOWN. No flash.
The speaker audio path and official BAP sink entry points are unchanged. Next:
bounded hardware qualification of the encoded frontend, then adopt the same
frontend in the player and implement the official source-compatible sink facade.

## Bounded BAP hardware test in progress, 2026-10-17

C3rev0.4 identified and original full flash backed up outside the repo. Two
encoded frontend tests acquired two-BIS BASE/BIGInfo and completed PA handoff.
One retained startup ESP_FAIL; a diagnostic run reached RX and completed clean
teardown early (about2.1s), without positive SDU statistics in the capture. No
assert/panic observed; sustained reception remains unproven. Explicit stage,
stop-reason and packet counters now support the next experiment. A longer BIG
supervision budget is a hypothesis, not a confirmed fix.

The C3 USB port disappeared before that candidate could be flashed; physical
BOOT/RESET recovery requested. It currently has the silent encoded test image;
restoring the saved speaker image is pending USB recovery. No controller guard
was bypassed. See validation for original image hash and exact receipts.

### Positive bounded result and reusable frontend

Recovered USB via BOOT/RESET; the10second BIG supervision candidate completed
30seconds of two-BIS RX and clean radio/worker/native/BAP teardown:6000 combined
SDU deliveries,17987 packet/copy observations, zero API/sequence errors in the
last snapshot, minimum owner stack1696bytes. Last periodic counts were2798valid/
1lost per BIS with matching timestamps; loss remained1 after startup. This is
bounded evidence, not a long-run loss-rate claim. First startup ESP_FAIL remains
UNKNOWN; a short accepted sync budget is the LIKELY cause of the second early
clean stop. Original firmware restoration had already written flash when the
user said to skip it; verification completed and no further restore is planned.

Frontend implementation has now moved from the example to `c3_bap_receiver.h`
inside the component: fixed state, runtime BIS1/BIS2/both selection, explicit sync
budget, normal-owner checks and refusal to reuse retained native attachment.
The example delegates to it. Official BAP sink entry points and speaker adoption
remain next; extracted-component hardware qualification is in progress.

### Current blocker after extraction

Host/build checks pass, but the first extracted frontend hardware run delivered
zero packets and timed out with clean retirement. Thus the earlier6000-delivery
result proves one pre-extraction bounded run, not repeatable acquisition of the
current component. AA/CRC/profile/map match across traces; a later refreshed
anchor/startup timing is a hypothesis, not a proven cause. An unchanged-image
fresh-boot comparison is in progress. No assert/reset observed during the run.
Current firmware is the silent bounded encoded test; no further restore planned.

Fresh boot of the same extracted image also delivered zero packets and timed out
cleanly. Repeatable acquisition is therefore still blocked; the extraction is
not live-qualified for reception despite passing host/build/lifecycle checks.
The next focused comparison is original versus extracted frontend with matched
startup/anchor/program traces, before player migration or API facade work.

## Startup margin correction and player integration, 2026-10-17

Matched comparisons reproduced poor acquisition in the original frontend too,
so the extraction itself is not established as the cause. The failed receiver
was scheduling and retiring jobs correctly; it had only error RX descriptors.
A poor original run measured packets slightly before the planned anchor.

An explicit 50 us early-RX experiment produced two successful 30 second runs of the
extracted component: 6002/6000 SDU deliveries, zero losses in periodic snapshots,
clean teardown and no asserts. It preserves native ownership, existing9ms group
reservation,780/750us occupancy/deadline and logical ISO timestamps. The optional
profile is opt-in; it does not change RF/PHY registers. More extensive acquisition
and interoperability coverage remains pending.

An opt-in player `C3_SAMPLE_BAP_FRONTEND` now uses this same component acquisition,
fixed BAP streams and teardown, while retaining the existing LC3/I2S output path.
The bounded player delivered 3001 valid frames per BIS, zero lost frames and
clean teardown. That source interval decoded silence (PCM peak zero).

The continuous player was then flashed with run duration/session limits both zero.
It received 1399 valid frames per BIS with zero missing frames or decode errors
and nonzero PCM peak 30376. I2S consumed PCM without drops; two startup underruns
remained unchanged during the captured interval. Serial was closed afterward.
Official BAP sink entry points remain separate work; official ISO coverage is
still 8/21 functional.


## Public BAP stream registration, 2026-10-17

Implemented the pinned official `esp_ble_audio_bap_stream_cb_register()` in the
optional BAP component subset and routed reusable frontend registration through
it. Only normal-task registration of unattached streams is admitted; borrowed
ops lifetime and no concurrent mutation are required. No opaque sink layouts,
H4 archive linkage, RF changes or new ISO coverage. Added the speaker-discovery
boundary/remaining BASS and ACL coexistence work in `speaker_discovery.md`.
Official sink creation/sync/stop/delete remain next. Hardware firmware is unchanged.


## ACL/BIS coexistence check, 2026-10-17

Read-only audit found confirmed exclusive startup/reset and shared-control
completion assumptions, beyond the existing ACL-idle guard. Current hardware
BIS baseline remained valid (1199 frames per BIS, zero lost, recovery 11/5);
Debian available but C3 not advertising during playback. No simultaneous ACL
run was attempted, no guards bypassed and no firmware flashed. Serial closed.
Added a tested ideal phase-budget tool and concrete staged coexistence plan in
`reverse_engineering/acl_bis_coexistence.md`. Coexistence remains UNKNOWN, not a
hardware impossibility. Next: normal ACL versus RX shared-state start/end audit,
then a separately gated no-reset, gap-scheduled activity path.


## No-reset handoff preparation, 2026-10-17

Continued static ACL/test/common-programmer comparison against the pinned C3
archive and revision-3 ROM ELF. Stock test-frame ISR also clears shared control;
ACL start uses per-link records and the shared programmer queues mapped hardware
records. These findings do not yet establish safe shared-state interleaving.

Added default-OFF `C3_CIS_RE_HANDOFF_NO_RESET`: non-idle handoff prepare refuses
instead of invoking its controller-reset fallback. It retains ACL-idle admission
and all activity/queue guards; it is not concurrent ACL support. Prepare now also
checks ACL idle on entry, even with a raw idle manager snapshot. The separate
diagnostic reset helper remains. Focused host tests run actual prepare code in
both policies and verify busy refusal, idle success, reset/refusal behavior and
unchanged outputs on rejection. No firmware was flashed; playback undisturbed.
Next unresolved boundary: event-scoped shared mode/control and independent
activity ownership before a bounded receive-in-ACL-gap hardware experiment.


## Activity mapping preparation, 2026-10-17

Found an additional coexistence boundary: current two-BIS recovery uses template0
and records1..7; baseline ACL link1 would conflict with record1. Eight configured
records leave no separate spare with this layout. SDK configuration permits up
to10, but higher records and RAM/ownership are not yet qualified. Native free-slot
selection mutates logical/MMIO state and does not itself mark state64 occupied;
a PA callsite publishes that separately. No native allocator call or guessed
state/prototype was introduced.

Added an unused-by-live-code explicit mapped job preparation API. Legacy mapping
restrictions remain. Host tests exercise seven jobs on2..8 with exact identity,
queue/claim retirement and group release; sanitizer check passes. This prepares
the component metadata boundary only, not controller allocation or coexistence.
Next: serialized native activity publication/release, then event-scoped shared
control before bounded live scheduling. No flash; current playback unchanged.


## Legacy controller-task signal conflict fixed, 2026-10-17

Recovered controller startup registering coex_schm_process on offload signal1.
The older optional task-handoff probe incorrectly treated that signal as unused.
Current player has the probe disabled; no live interference observed. Added
Kconfig exclusion and compile-time rejection for coex-enabled diagnostic builds,
plus occupied-slot/repeated/ISR refusal before registration in admitted builds.
No existing callback is overwritten by probe startup. No new allocator ABI/state
or controller message extension introduced. Existing allocator notes were reused
and corroborated, not new live allocation evidence. Next: a serialized command
boundary preserving native coexistence callbacks. Firmware remains unchanged.


## Controller execution observation verified, 2026-10-17

Implemented a default-OFF, eight-snapshot observer at the relocation-backed native
r_rwip_schedule entry, preserving its full dispatch once. No offload slot reuse,
allocator or activity-state writes. Corrected a same-archive-object linker-wrap
installation failure by checking final module-table bytes, not symbol presence.
Read-only startup hardware snapshots all came from btController task3fcbc6f0;
quota stopped at8. Raw manager vector0..7 observed, no new state semantics inferred.

Installed probe image subsequently played1800valid frames per BIS with zero lost
or decode errors, recovery15/12, I2S drops0 and one stable startup underrun in a
short capture. This is NOT simultaneous ACL/BIS or allocator qualification.
Serial closed; continuous probe image left running. Next: capture ownership
transitions over PA/BIS and recover bounded command/interrupt serialization
before publishing custom activity state.

## Lifecycle trace and retained-scan handoff candidate, 2026-10-17

CONFIRMED: lifecycle-tagged controller snapshots now cover discovery, PA,
handoff, reset, RX preparation and RX running rather than exhausting the quota
at startup. All eight snapshots came from btController in the bounded capture.
Requests are observed on a later normal controller poll; they are not atomic
receipts of state at the request instant. Playback reached 2000 valid frames per
BIS, zero lost/decode errors, recovery3/3, I2S drops/errors0 and one unchanged
startup underrun. No panic/assert observed.

CONFIRMED: after scan/PA release, logical slot0 remained state6 while scan_env,
both scheduler list heads and active pointer were NULL, queue indices6/6 and
all16 valid flags zero, including a second observation after about200ms. Native
scan-end call sites explicitly publish state6 and clear the low-level scan
environment. A nonzero logical state alone does not establish active radio use.

Added default-OFF HANDOFF_RETAIN_SCAN_CONFIG, requiring HANDOFF_NO_RESET. It
admits only that exact stopped-scan configuration, checks ACL/PA/test/link and
scheduler ownership, and repeats the predicate after10ms. No guessed state write
or native allocator call. Host gate and target build PASS. UNKNOWN: actual BIS
startup and retirement without reset. Flash was refused because the selected
USB port identified an ESP32-C5; no image was written. C3 hardware test pending.
This does not enable ACL/BIS coexistence.

### Source-present retry and playback restored, 2026-10-17

No-reset retained-scan handoff passed its initial predicate but downstream stream
startup refused before radio RX (stage6, rc=-1, zero SDUs). Exact guard remains
to be isolated; no panic/assert and no hardware impossibility conclusion.
Restored established reset handoff with unlimited playback.1400valid/BIS,
lost0/0, recovery2/1, decoder errors0, I2S drops/errors0; user confirms sound.
Serial closed. Next: locate downstream no-reset refusal without weakening
ownership guards. Concurrent ACL/BIS remains unproven.

### No-reset refusal narrowed to native admission, 2026-10-17

CONFIRMED static evidence: enhanced HCI RX-test handler calls IP+1292
(`r_llm_no_activity`); any nonzero logical state, including retained scan6,
selects Command Disallowed12 before the replacement constructor. LIKELY live
cause; added failure-only task logs distinguishing listener, owner installation
and HCI submit/receipt, plus constructor counters. No guard bypass or native
state write. Full receiver host gate and player build PASS; not flashed. Working
unlimited stereo playback firmware remains running. Next: bounded diagnostic
confirmation, then a scoped startup design retaining normal ACL admission.

### Native HCI rejection confirmed live, 2026-10-17

Bounded no-reset diagnostic received a two-BIS source and passed retained-scan
quiescence. RX open then reported submit0, confirmed1, result0x810c0000
(HCI status0x0c). Static owner installed; constructor step0/acquired0/
constructed0/globalNULL: replacement constructor never entered. No assert or
reset observed. Together with disassembly this confirms the stock admission
check blocks the stopped scan state before radio construction. This is a
software admission blocker, not a demonstrated hardware limitation.

Next implementation: a narrowly scoped admission mechanism for this owned
startup, preserving native behavior for every unrelated HCI/ACL call; no global
no_activity override and no logical state6 overwrite. Keep default reset path.

### No-reset startup blocker fixed experimentally, 2026-10-17

Implemented default-OFF scoped admission exception; stock check always runs,
only verified enhanced-RX caller/controller-task/single-use100ms owner token
and fresh quiescence may admit retained scan6. No state overwrite/global true
stub. Host/full receiver gate and target experimental build PASS; linked table
slot and handler fingerprint verified. Bounded live10s receive and clean session
retirement PASS without controller reset.998valid/BIS with lost0/0 before stop;
final drain1002/1001valid and1/2missing at stop, decode_errors0.

Continuous experimental image subsequently flashed to keep audio playing. This
removes one software startup blocker; it does not yet implement simultaneous
ACL/BIS. Next: serialize native activity ownership and map records away from ACL
slots before attempting concurrent scheduling.

### Receive backing follows explicit IDs, 2026-10-17

Removed positional IDs from the dual backing mapper and tail metadata/program
writers; actual spec.activity now selects the record. The dual producer uses
the existing mapped job validator. Default spec factory still emits1..7; first
job/profile gates and ACL-idle restrictions remain. No alternate live mapping
or concurrent native allocation enabled.

Added a fixed component-owned target snapshot validator: range/alignment,
configured count/ID, native identity, idle logical state, unique IDs, disjoint
destinations and template separation all pass before any native record store.
Host mapping/adversarial tests and sanitizer PASS; full receiver gate PASS and
target build PASS. Helper placement verified in IRAM. Playback not interrupted
or flashed. Next: qualify candidate native records and serialized reservation/
publication; empty-state snapshots alone do not prevent native allocator reuse.

### Allocation freeze and repeated no-reset sessions, 2026-10-17

Added opt-in native allocation freeze around BIS ownership: rejects new IP+1196
allocations without touching native records, checks in-flight calls, releases
only after clean radio/HCI cleanup. Full host/sanitizer checks and C3 builds
pass. Actual allocator table relocation checked in final ELF. Denial is host-
tested; live test made no competing allocation request.

Found/fixed another reset between sessions: remove the player's stopped
advertising configuration through NimBLE, then rearm on verified stopped-scan
state. Strict no-reset now refuses any other non-idle state instead of resetting.
Two consecutive5s sessions passed with no controller reset;501valid/BIS per
session, lost0/0, no decoder errors, clean retirement/reacquisition.

Next coexistence work: qualify/remap records2..8 with enough native backing and
keep the ACL record/template untouched; recover event-scoped baseband ownership
before allowing an existing ACL through admission. No simultaneous ACL/BIS
claim. All research flags remain default OFF.

Continuous final image additionally verifies the runtime allocator table before
arming:1198valid/BIS, lost0/0, decoder errors0, recovery0/4 in15s. Audio left
running, serial closed. New guard/rearm code and previous mapped backing now
share live coverage for the existing1..7 record map. Additional record8 and
competing allocation rejection on hardware remain untested.

### Shifted backing and ninth record qualified, 2026-10-17

Configured nine activities through SDK. Native record8 initialized correctly
and is now confirmed receiving copied audio payloads. Added optional
DUAL_RECORD_BASE=2 (IDs2,3,8,4,5,6,7), leaving record1 unused. Allocation freeze
and ACL-idle guards remain; defaults still use base1.

Two5s shifted sessions passed,501valid/BIS each, lost0/0, no decode errors,
clean no-reset rearm. All90bytes of record1 unchanged after each. Follow-up
received499 copied payloads via record8 and kept record1 unchanged. Full host
gate and sanitizer checks cover permuted map/program/RX identity/retirement.
Next: move/qualify constructor and RF/global control operations inside owned
event boundaries before testing an existing ACL. We have separated receive
backing; concurrent ACL operation has not been enabled or demonstrated.

Final continuous shifted image reached1398valid/BIS, lost0/0, recovery5/4,
decode errors0, I2S drops/errors0 in18s. Serial closed, receiver left running.
No active ACL was admitted. Current next blocker is shared global/RF lifecycle
ownership, not capacity to initialize or receive through native record8.

## Normal-mode constructor qualification (2026-10-17)

CONFIRMED: resolved rwip_rf+4 via archive initialization/module relocation,
linked module+488=40001408, and ROM target4002e074=ret. This specific retained
call is not an RF lifecycle mutation in the pinned image; other RF/coexistence
paths remain separate. See receive_constructor_reconstruction.md.

Default-OFF RX_CONSTRUCTOR_NORMAL_MODE removes constructor setters for mode
bit14/control bit27, refuses inherited test/stop bits, and adapts the first-start
format guard to require normal mode. ACL-idle, allocation, retirement and record
witness guards remain. No active ACL test is authorized by this result alone.

Host gate and all three link checks passed. Two consecutive5s live sessions
without controller reset each delivered501valid/BIS, decode_errors0, clean1.
Record1 changed_bytes0 both; actual record8 payloads499/500. Running snapshots
at198and398frames/BIS had lost0/0; final shutdown statistics had lost2/2 each
session, so this is not a claim of zero total missing frames. PCM peak1675
confirms nonzero decoded content. No observed panic/assert/watchdog. Native
stop/EOF still modify global mode/control; shared-radio ownership of those
operations remains the next blocker before live ACL/BIS coexistence.

I2S counters: running snapshots had one startup underrun per session; each
final stopped counter was two, with drops0/errors0. These are not zero-underrun
tests. Raw captures and firmware remain outside Git under /tmp.

## Shared test-mode lifecycle narrowed (2026-10-18)

Implemented default-OFF RX_PRESERVE_GLOBAL_CONTROL and RX_REPLACE_RETIRED_STOP.
Completion now verifies the dispatched arbiter BEFORE any control access; the
opt-in branch observes without clearing. Retired-only stop preserves native
HCI transport and OSI exclusion, omits mode/control writes and refuses active/
unretired component ownership. Other native tests delegate their saved handler.
Normal-mode first start leaves mode/control unchanged; packet end requires
exact queue-head token, event, callback and active arbiter. Bit26 hardware stop
remains scoped to owned radio events. No callback allocation/logging added.

Three sequential bounded experiments passed repeated receive/retire/reacquire.
The final two sessions each delivered501valid/BIS, decode_errors0, clean1,
completed stop2/bad0, record1 unchanged.1002 completion clears omitted; observed
control values0. Final lost0/0 then3/3; running snapshots lost0/0. See validation
for all images, shutdown diagnostics effects and I2S startup/stop underruns.
Full host gate and four linked checks passed. No observed panic/assert/watchdog.

Next: read-only coexistence admission snapshot must verify actual live ACL ID,
its backing exclusion, allowed manager states and native queue/arbiter ownership.
Idle record1 preservation is not a live ACL witness. Keep existing ACL-idle
checks and native-allocation freeze until those conditions are recovered and
qualified. Nine-ms reservation and real collision handling are later gates;
simultaneous ACL/BIS has not yet been enabled or demonstrated.

Final continuous image reached2200valid/BIS, lost0/0, recovery11/0,
decode_errors0, nonzero PCM peak3657. I2S drops/errors0 and startup underrun1
unchanged across26s capture. Receiver remains running; serial closed. Debian
SSH/Bluetooth inventory available for the next read-only ACL identity test.

## Live ACL identity and allocation freeze (2026-10-18)

CONFIRMED: post-BIS C3 ACL uses2, not the formerly presumed spare1. Native
con_start stores self-ID at environment142 and backing ID0800|ID, recovered
from archive/ROM. Initial states6/1/9 left advertising configuration occupying1.
Public removal of the stopped advertising set returned0; states became6/0/9.
ACL2 remained stable. The validated pure backing proposal is1,3,4,5,6,7,8
(mask1fa), excluding ACL2 and template0. It composes with the actual seven-job
model in sanitizer/host tests; no radio mapping was changed.

Implemented optional read-only identity/scheduler snapshots and a separate
allocator-only3s freeze, with two fresh snapshots, in-flight checks and
owner-specific release. Two live freeze runs kept the ACL connected/counter
advancing and released active_count9->0. No competing native allocation was
injected (blocked0); host tests verify denial/refusal and safe release. Corrected
release metadata ordering for distinct fixed tasks. Default radio admission
still requires ACL idle; no concurrent BIS event was inserted.

Explicit GATT read under freeze remains unqualified (serial reset/early BlueZ
discovery attempts). No observed native assert/panic/watchdog. Final playback
build disables both diagnostics. Next: wire the explicit validated backing map,
then ACL-aware radio admission and retirement, before real scheduler overlap.
See reverse_engineering/coexistence_identity.md for evidence and limits.

Final playback regression with diagnostics OFF:2000valid/BIS in the last
complete stereo snapshot, lost0/0, recovery7/0, decode_errors0, nonzero PCM2360,
I2S drops/errors0 and startup underrun1 unchanged. Unlimited playback image
installed; serial closed. Full host/sanitizer/target/link gates passed.


## 2026-10-18 — Explicit map preserving observed ACL record2

CONFIRMED (ACL idle): optional `C3_CIS_RE_DUAL_RECORD_BASE=3` maps the seven
jobs to 1,3,4,5,6,7,8, with RX first activity1 and nine native activities.
Default map is unchanged. Producer images, callback identity and backing specs
use the same selector. The read-only 90-byte witness follows unused record2;
allocation freeze and all existing ACL-idle guards remain enabled.

Two consecutive 8-second sessions on C3rev0.4, IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd passed.
Both witnesses changed_bytes=0 and session receipts clean=1. Last steady
snapshots:798/798 valid, lost0/0, decode_errors0 in each session. Shutdown
summaries include2/3 and1/2 missing SDUs respectively; do not count this as a
zero-loss full lifecycle. Record8 is now the control job: zero record8 audio
payloads does not establish control-PDU reception. Source PCM was silent in
this test; no audible-playback claim. No observed assert/panic/watchdog.
Bounded image SHA256:2a38a08891bee1572bff10da74fff0f06adaf72db6c5cb7ff8cc19e1dce1679f.

Host gate passed, including all three maps and invalid selectors. Target build
passed. This proves mapping and retirement with ACL idle, not simultaneous
ACL/BIS. Remaining blocker: replace global idle assumptions with exact ACL
identity/ownership checks at admission, packet termination and retirement;
prove shared RF/RMA/PTI handling before inserting overlapping radio work.

Unlimited map3 regression installed: SHA256
6f80052e6b984cf81082956fd64d14781040750df465372992ae609a44fcdeac.
Last complete snapshot1199valid/BIS, lost0/0, decode_errors0, PCMpeak2927,
I2Sdrops/errors0, startupunderrun1 unchanged. Serial closed. All four
linked-controller checks passed; final target rebuild and host gate passed.


## 2026-10-18 — Scope RX end requests to the owned queue head

Implemented opt-in `C3_CIS_RE_RX_OWNED_END`: exact active-arbiter/queue/token/
event ownership replaces only the hardware end-request ACL-idle scan. Final
validation and write are serialized locally. Startup and other idle gates stay.
Two8s final tests passed:5614 end requests/session, rejected0, clean1,
record2 unchanged;798valid/BIS and lost0/0 in last steady snapshots.
Shutdown still has a few missing SDUs. Full host, sanitizer, target and four
link checks passed. See validation.md and reverse_engineering/coexistence_identity.md.
Concurrent ACL/BIS remains unproven; next work is identity-bound admission,
backing/start/program checks and own-object retirement with shared native work.

Unlimited owned-end/map3 image installed, SHA256:
e61cc176ecef032b2e3ef9745e270a8620562920995cf20321e246d952f461f7.
Short regression:998valid/BIS, lost0/0, decode_errors0, recovery0/2,
I2Sdrops/errors0, startupunderrun1 unchanged. PCM was silent at that snapshot;
this is receive/decode/I2S continuity evidence, not an audible-content check.


## 2026-10-18 — Live ACL admission dry-run and scoped retirement

Implemented reject-only admission shadow through the actual HCI handler:
fresh ACL2/map3 qualified, expected status0x0C, no RX started. Counter6→363
advanced normally, allocator scope released, no observed native instability.
Implemented own-group stop retirement with exact token/EOF/native/RX receipts,
observed dispatch clear and explicit no-requeue receipt. Two6s sessions passed,
4214 end requests/session, clean1, record2 unchanged, steady lost0/0.
Host/sanitizer/target checks pass. See validation.md for hashes and limits.

Still not simultaneous ACL/BIS: the shadow deliberately rejects construction,
and the retirement branch with another active ACL is not hardware-qualified.
Next: convert the checked ACL/map scope into identity-bound startup admission,
then qualify constructor/start/program shared state before actual overlap.

Unlimited owned-retirement/map3 playback installed (diagnostics OFF), SHA256
13e91a3cda2c96454344f37389a864d543067d12b82585123196f6085fa388c3.
Short regression1198valid/BIS, lost0/0, recovery7/1, decode_errors0,
I2Sdrops/errors0 and startupunderrun1 unchanged. PCM silent at snapshot.
Final build, four link checks and IRAM placement checks passed; serial closed.


## 2026-10-18 — Runtime helper side effects resolved and pinned

Captured installed RF/RMA/RTP targets rather than assuming the ROM defaults.
The RTP power-index helper is patched to IRAM and uses a different config getter.
Disassembly of the observed helper paths shows rule/config reads and supplied
output bytes; the TX-power caller writes only the selected EMI record.
No global RF/MMIO stores were found in those inspected helper paths.
Added optional pinned-target checks at constructor/start:13 targets,302 checks,
rejected0, clean3s session and unchanged record2. This narrows the shared-state
unknowns; actual ACL/BIS admission/programming overlap is still unproven.

Unlimited pinned-helper/owned-retirement playback installed, SHA256
6817185dd30b2cdb96bf7e623bfa8ace7f369bd4cf3a281da40c01bf3cb7d7c9.
Final short regression1199valid/BIS, lost0/0, decode_errors0, PCMpeak6485,
I2Sdrops/errors0, startupunderrun1 unchanged. Host gate, target build, four
controller link checks passed. Serial closed; shadow/identity/freeze diagnostics
OFF. Next: promote the checked identity/map allocator scope into scoped radio
admission and qualify start/program sharing before a bounded actual overlap.

## 2026-10-18 — ACL-bound radio lease qualified without RX overlap

Implemented a fixed identity-bound allocator scope with HCI publication barrier,
AA/CRC binding, one-use admission and owner-generation-bound retirement. Host
models cover stale identity/generation, wrong owner, barrier publication races,
timeout and contradictory admission. Full host gate passed.

Live C3/MT7925 test passed: competing configuration rejected by the native
allocator (519, blocked1), ACL counter5..386, reject-only RX shadow status12,
no RX construction, unstarted scope released. No observed native instability.
The first trial hit NimBLE's host connection-capacity check; corrected using
non-connectable configuration without starting advertising. See validation.md.

Actual simultaneous ACL/BIS remains disabled. Next: audit shared RX descriptor
ownership and supply an immutable ISR scope validator before selectively
qualifying constructor/start/program paths. Do not remove the idle guards as a
batch; the new normal-task readiness check is not valid after RX acquisition.

Unlimited playback rebuilt/flashed, SHA256
961309b014e51504db965506b568d6e839e9a479759b57bbddd9e8c64e094540.
Diagnostics OFF, normal idle guards retained. Final regression2000valid/BIS,
lost0/0, decode_errors0, I2Sdrops/errors0; underruns1->2 early then stable.
Four link checks passed, serial closed. Shared RX check/free qualification is
now explicitly listed in the coexistence notes; no overlapping RX was attempted.

## 2026-10-18 — Shared RX audit and stronger retirement receipt

Confirmed native descriptor activity comparison in ROM and archive; also
confirmed the checker may replenish buffers before comparing the activity.
Added an optional passive fixed-ring observer and validated sequential BIS/ACL
check/free samples. Final sample:910positive checks,910single cursor advances,
bad0; trace overflow means these are samples. No live mixed-radio proof yet.

Fixed a potential false retirement receipt: a native free can credit a BIS
claim only inside its exact owning callback and token, in QUEUED/FINISHING with
matching cursor/native_pending. Native foreign frees remain delegated. Host
cases and a bounded clean-retirement hardware session passed.

One diagnostic boot refused arbiter insertion at constructor step8 and retained
ownership. Same image passed after reset, but exact cause remains UNKNOWN; not
called fixed. A proposed wrong-ID extra-check test executed0trials because the
native no-refill gate was never observed; removed it. Do not force that flag.
Next: qualify native buffer-refill/foreign-head behavior and mixed callback
ordering, then selectively relax start/program idle guards. Overlap remains OFF.

Unlimited playback installed with ring diagnostics OFF, SHA256
bace7c8c08032e27ecd351f5ecb93f132d25f230414f811ad18b863e43d6b14a.
Final short check1799valid/BIS, lost0/0, decode_errors0, recovery7/2,
I2Sdrops/errors0 and startupunderrun1 unchanged. Host gate, target build and
four controller link checks passed. Serial closed. The callback guard validates
component software context; interrupt/callback interleaving under actual mixed
ACL/BIS still needs qualification, alongside buffer refill and scheduling.

## 2026-10-18 — Startup timing mismatch corrected; foreign-ID behavior tested

CONFIRMED native programming reference is1437.5us with live delay3; old startup
floor1250us was too short. Initial two-BIS startup now requires2500us and skips
whole events coherently. Host wrap/threshold/error tests and bounded hardware
passed. Prior step8 refusal's exact cause remains UNKNOWN. Recurring floor is
unchanged, with measured actual insertion lead around1500us: still tight.

CONFIRMED eight live foreign-ID native checker trials (scan, six audio jobs,
ACL) returnfalse without changing sampled consumer/producer/head/status/tag.
Native refill closure uses the existing fixed pool, not heap. Diagnostics are
bounded/defaultOFF; control activity8 is not covered. Sequential roles only.

Moved BIS claim retirement out of the global native-free hook into its owned
drain call site with a serialized snapshot/free/receipt. Foreign native frees
cannot consume BIS receipts. Bounded cleanup clean1; host and target checks
passed. Next: publish an ISR-safe ACL identity scope and qualify start/program
and mixed callback scheduling. Actual ACL/BIS overlap remains disabled.

Unlimited image installed, SHA256
2f22f282c8a655d94abe380dbceae87f597241682f9c6db0eb22aeff5873335b;
all new diagnostics OFF. Short check1799valid/BIS, lost0/0, decode_errors0,
recovery23/17, I2Sdrops/errors0, startupunderrun1 unchanged; source PCM silent
in capture. Four link checks passed; serial closed.

## 2026-10-18 — Experimental per-opportunity reservations

CONFIRMED bounded RX: seven independent native reservations can retain the
existing seven-job radio queue (three copies/BIS plus control). First BIG uses
the baseline parent. A no-radio preflight first accepted/dispatched/retired all
seven objects. Corrected4-second RX then passed401 groups/2807 releases.
The initial attempt retained ownership after bootstrap; explicit `a0` lifetime
across a C helper was corrected and the linked argument reload verified.
No forced cleanup or observed crash/assert/watchdog.

30-second image SHA256
`c4aa88e6ef0fd684126191930ded5394ce37386f3b81a448069aa87f83ebb6a8`:
2999 split groups,20993 starts/releases, rejected0/fault0, final masks7f/7f/7f,
session clean1,6004 SDUs,3000 valid/BIS and2 missing/BIS in final accounting,
recovered28/28, decoder errors0. This is functional evidence, not a controlled
loss comparison. Host gate and four pinned link checks passed.

Experimental guards reserve8.25ms total versus the baseline9ms, with six48us
interior gaps for1198us spacing. Native start lead is about931us; useful ACL
capacity is NOT demonstrated. `C3_CIS_RE_SPLIT_RESERVATIONS` defaults OFF.
ACL-idle guards remain. No later-copy cancellation implemented. Next: prove
safe pending-child cancellation together with native radio-queue retirement;
then qualify scheduling around a real ACL. See
[details](reverse_engineering/split_reservations.md).

Installed unlimited experimental split image SHA256
`37aaf6380bd15256acc4608c0317b8a0ac7e872781db72a217611e4145c2232a`.
All copies remain enabled; baseline fallback is selected by turning the split
option OFF.

## Pending removal checkpoint (2026-10-18)

CONFIRMED from ROM `r_sch_arb_remove`0x4002ff2e: mode0, when the object is not
active, searches the pending list at `sch_arb_env+0`, then the cancellation list
at+12; absent from both returns2. Head removal calls module+64 (relocation:
`r_co_list_pop_front`) and rearms through IP+1716. Interior removal uses module
+28 (`r_co_list_extract`). The extract helper at0x40003b94 follows node+0.
This extends the existing mode1 evidence; it does not remove radio queue entries.

Extended the no-radio preflight with a second seven-node round. Under controller
critical exclusion it verifies an empty/idle native list, inserts all seven,
removes slots0/2/4/6 with mode0 and checks exact membership after each removal:
7f->7e->7a->6a->2a. Traversal only dereferences the seven known static nodes;
foreign nodes/cycles fail. Each return0 is paired with list/active-pointer proof.
After80ms, the removed four produced no callbacks and surviving slots1/3/5
started/retired normally (ready2a). Allocation scope released cleanly. No radio
jobs exist in this cancellation round. Image SHA256
`c2c6e62807c8e757c8e7f1a7c3a60b0af5ebc13a41cffd0f1f574cd674e4cb9b`.
Full bounded playback/preflight session clean1,806 SDUs; no observed panic,
assert or watchdog. Pinned IDF/controller and chip identities unchanged.

Added component-owned `c3_radio_group_cancel_unpublished`: an exact generation
may become terminal only while PREPARED, with no native_pending/RX claim and a
confirmed reservation-removal receipt. PUBLISHING, QUEUED, stale, duplicate,
blocked and unconfirmed attempts are rejected. Host tests exercise mixed real
queue retirement and omitted copies. This helper is not connected to playback.

Remaining implementation: defer radio publication until each child start, so
successful reception can omit a later unprogrammed copy. Current playback still
programs all seven entries upfront. Removing just an arbiter node would not stop
its programmed radio activity; no live cancellation or ACL overlap is claimed.

## Deferred radio publication checkpoint (2026-10-18)

Added opt-in `C3_CIS_RE_SPLIT_DEFERRED_PUBLISH` (requires split reservations).
The first BIG remains unchanged. For later BIGs, the first child prepares all
seven component jobs but publishes only its own native radio entry. Each later
child start publishes its own entry through the qualified native programmer,
with independent producer/outstanding receipts. All copies and control are
retained. An earlier PDU may still be active at the next child start; its
metadata/deadline stays active until exact queue retirement advances it. No
RF/PHY or native descriptor layout changes.

CONFIRMED4-second receive test:401 groups,2807 starts/releases, rejected0,
fault0, clean1,804 SDUs,402 valid/BIS, lost0/0, recovered24/11, decoder errors0.
Image SHA256 `5e7ef34f39b6698a3d4f245ae5f61df579d43de71220726e1a7fc37a6f83f7a1`.
Host gate passed, including tests rejecting cancellation after publication and
mixed seven-job omission/retirement accounting. Those omission tests are pure
component tests, not live radio cancellation.

This replaces the upfront-publication restriction for the opt-in path only.
Live copies are not canceled yet. Next: wire exact accepted unencrypted SDU
identity to pending later-copy removal before its start callback; never cancel
BIG control or a copy that began publication. ACL-idle guards remain.

30-second deferred follow-up:3000 split groups,21000 starts/releases,
rejected0/fault0, final masks7f/7f/7f, clean1,6004 SDUs,3001 valid/BIS,
1 missing/BIS, recovered18/18, decoder errors0. Image SHA256
`f303e96222f8a5c7521ad63f32cfef3935e1cae6e361d861e02b119f3ef57ec7`.
Host gate and all four pinned link checks passed. New publication functions
linked into IRAM. Source PCM peak0; audible quality not certified by this run.

Cancellation admission must use exact current BIS/payload identity and accepted
header/length/CRC; encrypted streams additionally require successful MIC, never
just a copied ciphertext descriptor. Keep encrypted cancellation disabled until
that proof is available. All live copies remain enabled in this checkpoint.

Unlimited experimental deferred-publication playback built for installation,
SHA256 `4d03f822b97ff14f21c3e3065d669016641cec9ab1fdea3aaa361fb2894c28ad`.
Both split/deferred options remain opt-in; no-radio probe OFF. All receive
copies are retained.

## 2026-10-18 — Live redundant-copy cancellation

Added opt-in `C3_CIS_RE_SPLIT_CANCEL_COPIES` (requires deferred split publication).
The normal stream task authorizes cancellation only after CRC-qualified capture,
router identity/header/length checks, and ACCEPTED/DUPLICATE encoded offer.
Backpressure, stale/late/rejected offers do not authorize cancellation. This
stream admits unencrypted BIGInfo only; encrypted/MIC admission remains outside
this path. No extra receive ISR work, heap, public API or RF/PHY change.

Inside one C3 critical section, source event/counter/BIS/copy/anchor must match
current metadata. The pure candidate policy additionally matches exact job
generation, full payload count, BIS/counter and later-copy identity. It excludes
control, started publication, native_pending and RX claims. Native mode0 removal
requires exact before/after membership and preserved active pointer; only then
is the never-published group entry terminal. Ambiguous mutation latches a fault
and retains ownership. Started+canceled must cover all seven reservations;
normal RX/queue release proofs still apply to every published job.

Host tests cover source/target identity, stale generations, different payloads,
control, blocked groups and publication races. Stream tests enable the hook even
when the target build option is OFF and verify that rejection/backpressure do
not call it. The first test fixture mismatched payload-count low bits/counter;
the existing preparation guard rejected it; fixture corrected, host gate PASS.
Target build and four pinned link checks PASS. IDF commit/controller/chip remain
`fff9895c82d744c7237be8847347bdd1b07c6643` / `51d9dfd` / C3rev0.4.

CONFIRMED4-second image
`2202d220bfca2afbb7a1665d1d8ab4a75afc399172147d08b43d17be5639f5ac`:
401 groups,260 cancellations +2547 starts/releases =2807 opportunities,
rejected0/fault0, clean1. Playback summaries lost0/0; final valid401/400,
missing4/5. Shutdown tail accounting was kept visible, not classified as RF loss.

CONFIRMED30-second image
`bbfd089d7e3d2e86df8f24b188e0b20d9682e6a2edfe28c8513a586a754e1454`:
3000 groups,1879 cancellations +19121 starts/releases =21000 opportunities,
rejected0/fault0, final terminal mask7f, clean1,6004 SDUs. Final valid3001/3001,
missing1/1, recovered24/29, decoder errors0. Playback summaries through2800/BIS
reported loss0/0. I2S drops/errors0, startup underrun1 unchanged during playback;
stopped summary underruns10. PCM peak8032, so source was not silent. No observed
panic/assert/watchdog. Captures/firmware stay outside Git.

Cancellations by BIS:1/1878. Task phase/deadline limits cancellation; no guarantee
that every redundant copy will be removed. Mean nominal reserved time in this
run was8.25ms - (1879/3000)*1.15ms = approximately7.53ms per10ms interval.
This counts removed guarded reservations, not measured RF airtime. Worst case
remains8.25ms. No ACL was admitted. Next: improve balanced cancellation timing
without weakening accepted-packet proof, then qualify ACL scheduling around the
remaining reservations. Public ISO API coverage is unchanged.

Unlimited cancellation-enabled player built for installation, SHA256
`168da6f3931355e0f4da3a99b50d17d640d1652425f7ee79cb6eb80a0ce4ed5f`.
Split/deferred/cancellation options remain opt-in; scheduler-only probe OFF.

## 2026-10-18 — Player decode callback isolation (hardware check pending)

CONFIRMED code path: `receiver_stream_frames` synchronously called LC3 decode
from the receiver owner task, delaying the same task's next packet-ring drain.
The borrowed-frame callback contract requires bounded/nonblocking work. LIKELY
this contributes to the previously observed BIS1/BIS2 cancellation imbalance;
its relative contribution versus the1ms poll phase is not measured yet.

Added opt-in example option `C3_SAMPLE_DECODE_WORKER` (defaultOFF, requires LC3
stream adapter). Frame callbacks now copy to four fixed SPSC slots and return.
A static priority4 worker decodes/pushes PCM; receiver owner stays5, I2S6, SDU7,
controller unchanged. Owned payload copies preserve metadata, mono/stereo and
missing-channel PLC; no borrowed payload pointer survives the callback. No
startup prebuffer is added. Occupied/full slots cannot be overwritten. Overflow
requests receiver retirement and fails output cleanup;100ms drain timeout keeps
codec/output state retained. Successful finish drains all copied jobs before
I2S/codec close. No new controller callback, ISR signal, heap or ISO API change.

Target symbols: slots1952 bytes, stack4096, static task storage96, plus small
state/counters. Additional static storage is approximately6.0KiB. Worker callback
stats are advisory; only queue drain/retirement authorizes codec shutdown.

CONFIRMED host tests compile the real worker with a host thread/notification
substitute: mono200-byte and stereo100-byte copying survive overwrite of the
borrowed source; metadata/PLC, active-start refusal, clean drain/restart and
full-queue rejection/fault receipts pass. Full receiver host gate and target
build passed. These do not validate FreeRTOS scheduling, decoder stack, audible
output, cancellation balance or RF performance on hardware.

Hardware blocker: `/dev/cu.usbmodem1101` disappeared; only Bluetooth/debug
serial ports are visible. No new image was flashed. Device last known firmware
remains cancellation-enabled `168da6f3931355e0f4da3a99b50d17d640d1652425f7ee79cb6eb80a0ce4ed5f`.
Next experiment when reconnected: bounded4-second reception with worker enabled,
compare BIS cancellation counts, SDU loss/recovery, decode queue receipts and
I2S underruns; investigate any instability before a longer/unlimited run.
IDF/controller/chip pins unchanged. This is application callback isolation;
ACL/BIS coexistence remains unproven and ACL-idle guards remain.

With the decoder worker enabled, the player delivers at most one frame/pair per
owner service pass, avoiding a four-pair callback burst into the fixed queue.
The owner still polls at1ms; backlog/overflow qualification remains a hardware
gate rather than an assumed scheduling guarantee.

Final bounded worker test image SHA256
`d0b2fb80d94a7394abdf01320c5cc6bed975077595e16a26363bf674cbea66f0`
(run4seconds, one session), built but NOT flashed. The queue uses a power-of-two
slot count so unsigned producer/consumer counter wrap preserves slot indexing.

## 2026-10-18 — Offline ACL/BIS calendar

Implemented a pure one-BIG gap model and a normal-task read-only split snapshot
accessor. Exact generation/full payload count, confirmed cancellations, capture
age, publication lead and coarse/fine wrap are checked. Setup/end guards merge
occupied intervals; the next BIG's first setup is protected. Cancellations never
propagate to the next event. No scheduler/RF mutation, live ACL admission or new
official API. Accessor has no automatic runtime caller and is not hardware-tested.

CONFIRMED in model: with both third copies canceled,1246us raw interior gaps
become315us when adding the observed931us callback lead; largest remaining gap
is531us. This challenges a simple exclusive-setup1ms ACL policy, not hardware
feasibility. Guards are explicit assumptions, not measured worst-case bounds.
See [calendar evidence](reverse_engineering/coexistence_calendar.md).

Host boundary/identity/guard/lead/wrap tests and target build passed. No flash or
RF comparison: C3 USB is absent and user has no nRF/Debian access currently.
Decoder-worker reception qualification also remains pending. Next: read-only
ACL timing capture and mixed start/global-state audit, followed by bounded
hardware qualification when available; existing ACL-idle guards remain.

## 2026-10-18 — ACL start ownership audit and timing capture

CONFIRMED static: ACL program records carry callback(IP+856), schedule(env+4/+8),
duration(+16), priority(+22), context/activity ID(+142). Added a task-only timing
snapshot alongside the existing identity format and a pure attribution helper.
It independently labels arbiter-pointer and native radio-head matches; mixed
start-pointer/packet-owner tests pass. No hooks/guard relaxation/live admission.
Capture has no automatic caller and is not hardware-qualified.

Corrected earlier narrow MMIO inference: ECO start computes indexed address
6003132c+4*ID via(1800c4cb+ID)<<2 and conditionally modifies fields there. This is
not evidence of a global mode reset; field semantics/mixed behavior remain
UNKNOWN. Fresh pinned archive disassembly confirms it. See
[full audit](reverse_engineering/acl_start_ownership.md).

IDF/controller/archive pins unchanged; target build and full host gate pass.
No flash or crashes: hardware/source access unavailable. Next: native timing
capture and fresh ISR ACL-binding qualification before mixed radio admission.

Existing native ACL insertion evidence also shows5372..5374HUS occupancy
(about2.69ms), exceeding current BIS gaps. This is not a universal minimum or
RF airtime. Future admission must use measured native parameters rather than
assuming a1ms ACL event or silently reducing its reservation.

## 2026-10-18 — Native ACL duration calculation audit

CONFIRMED static: recovered base and ECO reservation writers, getter and
preference setter data flow. On getter byte+21==0 the ECO wrapper recomputes
duration and enforces2500HUS(1250us), so a smaller base preference need not
reduce final occupancy. This is software policy, not a hardware impossibility.
Active runtime branch/raw inputs remain UNKNOWN. No native writes, new ABI,
guard changes, flash or RF test. Hardware/source access remains unavailable.
See [evidence and next observation](reverse_engineering/acl_reservation_duration.md).

## 2026-10-18 — C3/Mac ACL reservation observation

C3v0.4 reconnected. Diagnostic image629a1e53e35122230ac0cf7902a80252e764ff28a42db2646cf2cd11cc502297
built/flashed/hash-verified after full-flash backup outside Git. Read-only raw
reservation snapshot enabled by existing opt-in ACL identity probe; player
advertises and does not launch BIS ownership in that mode. Full host gatePASS;
target buildPASS. Mac connection30seconds and service discoveryPASS, then
intentional disconnect. No observed assert/reset/watchdog, probe drops0.
31/31 raw-input calculations match stored minimum. Active ECO wrapper and
config21=0 confirmed. Negotiated stored minimum1458us, actual reservation1544
or1612us; therefore1250us clamp is not binding and changing it alone would
not help this profile. No BIS coexistence test or RF occupancy claim.
Sampler/logger minimum free stacks1180/984bytes. Redundant pre-connect
advertising restart was rejected(rc6); connection remained stable. Detailed
inputs, limits and next experiment:
[ACL calculation](reverse_engineering/acl_reservation_duration.md).
Current installed image is ACL-only diagnostic, not audio playback. Local
build cache has ACL identity probeON; turn itOFF before a speaker build.

## 2026-10-18 — No-radio pairs alongside ACL

Initial arbitrary-phase pair was canceled by native arbitration; test stopped
and retained objects, ACL stable. Corrected placement uses fresh ACL timing,
a250us scheduler-only gap, public interval bound and minimum5ms insertion lead.
Quiet and loaded45second Mac connections each completed24pairs/48starts with
all own-object releases0, no deferrals/drops or observed assert/reset/watchdog.
Loaded test completed372GATT reads(last255bytes), with two callbacks observing
an independently identified ACL programmer head still pending. CONFIRMED
scheduler-callback/queued-ACL overlap; actual RF overlap and shared baseband
preparation remain UNKNOWN. No BIS radio operation or admission relaxation.
Full host gate/diff checkPASS; target buildsPASS(two diagnostic unused-function
warnings). [Evidence, hashes and limits](reverse_engineering/acl_no_radio_preparation.md).
Current flash is the loaded no-radio diagnostic8867930c720d0eecffe5380b53511c615c63041ab6acfe954b1b9cfd88ad50f3,
not a speaker image. Serial closed. Local diagnostic Kconfig flags remainON;
disable NOOP/PAIR/ACL_QUEUE/LARGE_GATT_READ and CMake ACL_IDENTITY before playback.

## 2026-10-18 — Pinned start queries alongside ACL

Audited power/antenna query closure and indexed setter separately. Implemented
internal scratch-only query for template0/format29; production BIS start and
ACL-idle guards unchanged. Current profile already preserves global completion
control and omits legacy constructor mode writes; those inactive branches are
not an established blocker. Loaded45second Mac testPASS:24pairs/48starts,
48valid query outputs(power11,antenna0/0), all releases0, no deferrals/drops or
observed crashes. Two queries followed an observed pending ACL head.373large
GATT reads completed. Actual RF overlap, native record writes and publication
alongside ACL remain unqualified. Current ID1 ACL conflicts with map3; existing
map2 is a candidate, not authorization. Full host gate/target/diffPASS(two
existing diagnostic unused-function warnings). Details:
[start write-set audit](reverse_engineering/bis_start_write_set.md).
Installed diagnostic imageab3d9813d9a5349418d16308e93df6b619f55b4adf445f8fcdc37a50f0eaf982,
not playback. Disable START_VALUES/ACL_QUEUE/PAIR/NOOP/LARGE_GATT_READ and CMake
ACL_IDENTITY before speaker builds. Raw logs/binaries excluded from Git.

## 2026-10-19 — Ordered backing-map validation

CONFIRMED source bug: the lease candidate compared ascending free IDs with job
order, incorrectly rejecting map2's permutation for an observed ACL ID1. Added
transactional ordered-map validation, used by the existing candidate and optional
read-only layout diagnostics. All native ownership/retirement checks and map3
firmware admission gates remain. Host scope tests now cover map2/ACL1 and
map3/ACL2; pure map tests exercise all layouts/ACL exclusions. Full host gate,
target build and diff checkPASS. No new incremental build warnings/errors.
No C3 serial port today: no flash or hardware result. Last installed firmware
remains the scratch-query diagnostic, not playback. New build54e8ecbf35bb6bcd733ab3d4fbd1977fff59cd15362703c45625aa9393179e7a
is unflashed. Next: live read-only layout verdict and bounded unstarted backing
scope when hardware is available. [Evidence/limits](reverse_engineering/acl_backing_order.md).

## 2026-10-19 — Bounded backing observer prepared

Added default-off read-only map2 backing observer under the existing allocator-only
ACL freeze. Two snapshots across the3second scope validate mapped source/target
IDs, address nonaliasing and immutable ACL binding. No record/MMIO/programmer
writes or radio-admission gate changes. Host tests reject ACL/source/target
aliases, invalid/busy/stale identities and changed backing while accepting
moving ACL counters. Full host gate and observer-enabled target buildPASS;
diffPASS, no new incremental build warnings/errors. Hardware remains UNKNOWN:
C3 USB absent, no flash. New diagnostic image11eb6a1a3f86a1e19f241f5b78747dc3b50db0a1cf0e2d8b0452e891035f2e46
is ready for a Mac ACL read-only check. Local CMake ACL_BACKING_OBSERVER and
ACL_ALLOC_FREEZE_PROBE are nowON; disable both along with prior diagnostics
before playback builds. [Capture boundaries](reverse_engineering/acl_backing_observation.md).

## 2026-10-19 — Sparse backing preparation implemented behind gate

Added pure seven-job sparse planner for the14previously qualified halfword
stores. It prepares the full RAM group before native stores, preserves
identity/opaque fields and distinct BIS1/BIS2/control CRCs, and leaves output
unchanged on failure. Experimental integration retains every existing backing
and ACL-idle guard; defaultOFF preserves the prior writer. Full host gate,
experimentalON/defaultOFF target builds and diffPASS, no new compiler warnings.
IRAM builder/DRAM offset-table placement confirmed in target object. No C3 USB:
no flash or runtime/timing/stack qualification. Sparse option restoredOFF;
prior backing/ACL diagnostics stillON. [Evidence, hashes and next step](reverse_engineering/sparse_bis_backing_plan.md).

## 2026-10-19 — Hardware returned: backing observer and sparse writer

C3rev0.4/nRF present; Debian SSH/Bluetooth adapter reachable. First Mac diagnostic
safely refused the old template0=6 assumption: public advertising removal left
free state0. Added separate read-only probe predicates accepting0/6 without
changing strict radio scope, and an HCI RSSI barrier before final freeze capture.
Host gate/buildPASS. Corrected live checkPASS: two valid mapped-backing snapshots
across3seconds, clean freeze release,45second Mac ACL and390largeGATT reads;
no observed asserts/resets/watchdogs. [Observer evidence](reverse_engineering/acl_backing_observation.md).

Existing and sparse writers each completed30seconds of two-BIS48k100 reception:
3001valid/BIS,0steady losses/decoder errors, scheduler fault0 and clean stop1.
Final tail missing1/1 baseline vs2/2 sparse; do not count as steady loss rate.
Second sparse acquisition reached2399valid/BIS with0missing at24seconds.
Source USB-feeding interference limits audio-quality conclusions; nRF firmware
unchanged. [Counts, hashes and source caveat](reverse_engineering/sparse_bis_backing_plan.md).
Current C3 image652f9e8de8eec32aa6f23ea26e73a44be900ea4ec8ab793a4ed1b931e775a25b
is unlimited sparse playback, decoder workerOFF; serial capture closed.
ACL/backing/no-radio diagnosticsOFF. Sparse integration is experimentalON only
in local cache, defaultOFF remains. No simultaneous ACL/BIS RF qualification
or admission relaxation. Next: bounded native backing staging alongside ACL
under independently qualified record/packet ownership; retain existing guards.

## 2026-10-19 — Native backing staging alongside live ACL qualified

Default-off ACL_BACKING_STAGE_PROBE saves seven complete free records, prepares
only recovered constructor/start fields in RAM, stages14qualified halfword
offsets under the allocator freeze, holds3seconds, verifies/restores all fields
before release. No radio publication, MMIO stores or admission relaxation.
First preflight correctly refused freed advertising source0(format0000/raw28=1400).
Fixed the preparation assumption by reconstructing a component-owned projection,
not changing native source0 or weakening the sparse planner. Added full manager
and ACL-pointer revalidation immediately before stores; failed receipts retain
allocation exclusion and stop the diagnostic.

Two successful boot cycles:45second Mac ACL tests with330/398255byteGATT reads,
complete staged/restored receipts1/1 and stable observations. Final diagnostic
SHA256c3be7cd26db9733a8cda190aae78e372d28f2364bad16674638400e44eddd928.
Sampler/logger free1588/960bytes; intentionaldisconnect531, no observed assert,
watchdog, panic or unexpected reset. Full host gate and diagnostic buildsPASS.
Two existing unused-player-function warnings in diagnostic configuration.

ROM RX filter confirmed: descriptor+12>>11 is compared to requested activity,
mismatchreturns0. Shared hardware-descriptor ingestion still has effects; this
is not a pure query or proof of mixed IRQ/EOF retirement. ACL+BIS RF remains
UNKNOWN/disabled: map2/free-source constructor lease and mixed packet/deadline
ownership must be integrated before one bounded receive event. No demonstrated
hardware blocker. [Detailed evidence and limits](reverse_engineering/acl_backing_staging.md).

Playback restored after the diagnostic: image
`466b4900d431771d38e23fa1fa642a44d863ce7caf80d45c8c2ea5b65e6829ff`,
unlimited two-BIS player, all ACL identity/freeze/observer/staging diagnosticsOFF,
large-GATT diagnosticOFF; sparse backing remains experimentalON, decoder workerOFF.
Target default-off buildPASS without compiler warnings. At18seconds of reception:
1798valid/BIS, lost0/0, decode_errors0, I2S drops/errors0, one startup underrun,
scheduler fault0. PCM peak0: broadcaster supplied silence; this is packet-path
regression evidence, not an audible-quality test. Serial closed; no source firmware
or Debian configuration changes. Logs/artifacts remain outside Git.

## 2026-10-19 — Free template0 and live ACL descriptor filtering

Added default-off ACL_TEMPLATE_STAGE_PROBE: under the existing allocation
freeze, stage/restore constructor fields in FREE source0 as well as seven
nonoverlapping backing records. Whole-record readback preserves identities,
raw28 and opaque fields. Reused the tested instruction-derived constructor
builder instead of duplicated constants. No RF or admission changes.

Two45second Mac ACL runs passed, with400/395reads of255bytes and successful
3second staging/restoration. Second image
`507f20d91fbf316706e2353b4baff3272b6ce388291828048ed47978978d252a`.
Sampler/logger free1500/968bytes; intentionaldisconnect531; no observed asserts,
watchdogs, panics or unexpected resets. Full host gate and diagnostic buildsPASS.

Fixed ring-log consumer selection for ACL diagnostics. Native wrong-ID recheck
on ACL activity1 with requested2 returned0, preserving cursor/head/status/tag
and producer. Captured1472checks/frees had bad0, but7762trace records overflowed
the64-entry diagnostic ring: incomplete trace, not a packet-loss measurement.
Rechecks preceded staging; ACL traffic continued during staging. Native RX
constructor preserves raw28; zero-check is an extra component guard. Actual
mixed-radio constructor lease/publication/EOF integration remains unfinished;
no hardware blocker demonstrated. [Evidence and next integration boundary](reverse_engineering/acl_template_and_ring.md).

Normal player restored afterward, all ACL/template/ring/recheck diagnosticsOFF,
large-GATT diagnosticOFF; sparse backing remains experimentalON and decoder
workerOFF. Image `f7d941ebd9741134c3ea243a6cb9d297ae037ab075170391b829243e5935af95`.
Default-off target buildPASS without compiler warnings; full host gatePASS.
Short live regression:1600valid/BIS, lost0/0, decode_errors0, scheduler fault0,
I2S drops/errors0, one startup underrun; PCM peak24810(nonzero). This is bounded
packet/decode/output evidence, not an audio-quality or mixed-ACL qualification.
Serial closed, continuous receiver left running; no nRF/Debian changes.

## 2026-10-19 — Constructor-only lease qualified under live ACL

Added a distinct constructor-only subtype of the identity-bound allocation
lease. It accepts FREE source0 and the configured nonoverlapping map, explicitly
refuses RF claims, retains ownership on stale binding, and aborts only with the
same task/generation and a fresh binding. Ordinary source0=6 radio acquisition
is unchanged. Default-off constructor diagnostic allows map2 only for this
unstarted experiment; normal firmware retains map3/admission/ACL-idle gates.

Added a transactional44-byte environment builder from the recovered constructor
stores and an unpublished component-RAM candidate with exact comparison/discard.
No native owner pointer, real RX generation, arbiter or programmer is published.
Wired the record/environment test suite into the main host gate (it was not
previously listed there). New lease tests cover both maps, stale binding, wrong
task, publication/barrier failures, RF-claim refusal and clean abort.

Full integrated host gatePASS; diagnostic buildPASS(two existing unused player
functions). Live image `9d21bcf9560edb0415153c9d6f1571efc041e405a94e5629194d8a8a0a3e7b2b`:
45second Mac ACL,400GATT reads of255bytes. Prepared/staged/restored/discarded1,
RF claim blocked1; competing advertising allocation519(expected519), readiness1.
Final scope released2, active_count0, blocked allocation1, claimed0, native RX
owner generation0/0. Sampler/logger free1352/928bytes. Intentionaldisconnect531;
no observed assert/panic/watchdog/unexpected reset. First compile caught misuse
of a void time-reader return; fixed before flash. [Evidence and remaining publication boundary](reverse_engineering/acl_constructor_lease.md).

Normal player restored: `b8e5aa2b3024b792966661113d26612729cf16dfc91bc75c3c6e4514efa730f1`.
Map3/activity1, all ACL constructor/backing/template diagnosticsOFF, large-GATT
OFF; sparse backing experimentalON, decoder workerOFF. Default-off buildPASS,
no compiler warnings. Short receive regression1799valid/BIS, lost0/0, decode
errors0, scheduler fault0, I2S drops/errors0, one startup underrun, PCM peak20543.
Serial closed; continuous playback remains active. No nRF/Debian changes.
Actual mixed ACL/BIS RF remains unproven. Next: one fresh anchored publisher
and independently matched deadline/EOF/native-queue retirement receipts.

## 2026-10-19 — Actual single-event BIS/ACL experiment prepared

Implemented the default-off anchored publisher, owned deadline, native RX drain
and EOF/queue retirement checks for one BIS opportunity during a live ACL.
Acquisition/reset precedes ACL; no reset occurs while connected. Host gatePASS
and new single-claim ownership testsPASS. Review fixed an alarm-after-EOF race
that could falsely fail a normally completed event. Hardware remains **UNKNOWN**:
the C3 USB port is absent; no experimental image has been flashed. Normal
playback firmware remains installed. No crash/assert observations exist for this
new path because it has not run on hardware. [Experiment and next action](reverse_engineering/acl_bis_single.md).

## 2026-10-19 — One real BIS packet received alongside ACL

**CONFIRMED, bounded:** diagnostic image
`1db5b3fae87d7d14a037be16a13846caf403fa9a4dd23b0a3d128921844f0f1f`
received one100-byte BIS payload with native error bits clear while Mac ACL1
remained connected. Insert/publication/deadline/EOF/native queue retirement all
passed. Backing constructor fields restored, lease released, fault0. Mac then
completed416GATT reads of255bytes over45seconds, still connected at end.
Two preceding runs also received100-byte packets but retained the lease because
full-record comparison found opaque+86 changed0000->0100. The clean run narrowly
accepts that observed transition after good RX/retirement and preserves it
without writing; field meaning remainsUNKNOWN. This matches the sparse player's
opaque-tail discipline. First attempt missed RX but retired/restored and kept
ACL stable (424reads); stale-anchor drift is only a hypothesis for that miss.

IDF/controller pins unchanged; chiprev0.4. No observed assert, watchdog or
unexpected reset. Full receiver host gate and normal default-off build checked
separately; this does **not** establish continuous mixed-radio audio playback.
Next: bounded repeated opportunities, clock tracking and SDU integration.
[Parameters, evidence and limitations](reverse_engineering/acl_bis_single.md).

Normal playback restored afterward with diagnosticOFF, map3/activity1, image
`6428f23cc52854c6efcfd552a2de9b2869115a8c6946fccf5416981983c4ad87`.
Default-off buildPASS without compiler warnings; full receiver host gatePASS.
Bounded22second playback capture:2000valid packets/BIS, loss0/0,
decode_errors0, scheduler fault0, I2S drops/errors0. I2S reported2startup
underruns, unchanged across later progress reports. Serial closed; normal
continuous playback left running. Logs/images remain outside Git.

## 2026-10-19 — Sixteen BIS receive opportunities during live ACL

**CONFIRMED (bounded):** extended the one-event diagnostic to16 spaced attempts.
Rearm is allowed only after native queue retirement, checked timer teardown,
backing restoration and lease release. Each attempt takes a fresh ACL timing
snapshot and selects a guarded gap; any failed receipt or missed packet stops
the sequence. Added modeled ownership rearm test; both map variantsPASS. Full
receiver host gatePASS; experimental and default-off normal buildsPASS (normal
has no compiler warnings; diagnostic retains the unused player-entry warning).

Diagnostic SHA256 `698a3ec1d22faed5f901bbf30a3413dc39faeaacb86d4822f2a2a4e94b7fa19a`:
16/16 valid100-byte BIS packets; all inserts, deadlines, EOF/queue retirement,
restoration and lease releases passed, fault0. Opaque86 remained0100 after the
first observed0000->0100 transition; never written by the experiment. Mac
completed423GATT reads of255bytes over45seconds, still connected at end.
Periodic logger minimum free stack592bytes. No observed assert/watchdog or
unexpected reset. Same pinned IDF/controller and ESP32-C3rev0.4.

This is **not continuous audio coexistence**: the task intentionally skips ISO
events and creates/deletes its diagnostic timer between opportunities. No heap
allocation or logging occurs in callbacks/ISRs. Next: persistent preallocated
receiver resources, clock tracking and SDU delivery across selected ACL gaps.
[Full experiment](reverse_engineering/acl_bis_single.md).

Normal player restored with all ACL diagnosticsOFF; image
`38c45ea39eba0f075351874006a705b1ddb7f85bf70ef1d7eff214f8086a82b7`.
16second capture:1398valid/BIS, loss0/0, decode_errors0, scheduler fault0,
I2S drops/errors0, one startup underrun. Serial closed; playback left running.

## 2026-10-19 — Twenty seconds of mono audio alongside ACL

**CONFIRMED (bounded profile):** new default-off ACL_BIS_AUDIO_PROBE retains a
single allocation lease and timer, tracks controller descriptor timestamps, and
feeds a fixed32-entry encoded ring to a separate LC3/PLC task and I2S. No packet
or callback allocation/logging. Radio task8, decoder5, I2S6; controller unchanged.
Known nRF BIS1 mono48k/100-byte/10ms profile; normal GAP update negotiated30ms ACL.

Image `af1c052c0278d472c1706ae467da7d267eb31fd59c13a7dcc03355e8242d4c2b`:
20second session,1999selected opportunities,1999valid100-byte packets,zero missed
selected opportunities. One skipped ISO event concealed;1999clock observations
accepted,zero rejected,correction-1077HUS. Decoder errors/PCM drops/stale0;
I2S errors0 and2empty-queue silence writes (timing unclassified). All native
retirement/backing restoration/timer teardown/lease release receipts passed.
Mac completed148GATT reads of255bytes over28seconds, still connected at end.
Worker free stack2636bytes. Same pinned IDF/controller/chiprev0.4. No observed
assert/watchdog/unexpected reset or unrequested disconnect.

Fixed a pure geometry bug: pending ACL anchor may name the next event, so safe
BIS opportunities before it must be checked against the preceding interval.
Without that correction, a clean20second run selected only667opportunities and
needed1333PLC frames. New boundary tests cover both anchor representations,
guards and integer extremes. Guard times were not reduced. Also distinguished
BIGInfo max_sdu251 from actual LC3 frame100, added task-side PCM backpressure,
and preserved observed opaque86 values0000/0100 in both directions without any
write or guessed meaning. The first persistent run stopped conservatively on
0100->0000 after4.8seconds; no unsafe reuse occurred.

Full receiver host gatePASS; diagnostic/default-off normal buildsPASS. Normal
player restored with audio diagnosticOFF, image
`6c5e507226f88f49d4adf5598c1a7c145920ff652b9b04230ef044ae74b09e73`.
16second regression:1399valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,one startup underrun. Serial closed; normal playback running.

Production simultaneous stereo ISO/BAP support remains unfinished. Next:
integrate this persistent path and its clock/SDU handling into the reusable
backend, then qualify longer runs, other ACL intervals and copy recovery.
[Full implementation, intermediate failures and limits](reverse_engineering/acl_bis_audio.md).

## 2026-10-19 — Longer ACL/audio qualification found a timing blocker

Added bounded diagnostic duration1..120seconds (default20), periodic worker/PCM
progress, and final copy/channel/scheduling-gap summaries. Fixed resources and
callback discipline unchanged. Same pinned IDF/controller, C3rev0.4, mono BIS1,
30ms ACL. Host gatePASS; normal/diagnostic buildsPASS.

120second image`f234d8d6eb4302314dc9b99523519db38d1a264e32a937b35abd7509f3037b39`:
9538selected/9508valid/30missed,9508decoded+2493PLC,errors/drops/stale0.
2463PLC frames are attributable to unscheduled counter gaps by the worker's
counts. Clock9508accepted/0rejected,correction-6942HUS. Logged pending encoded
records reached21/32 and stabilized in later samples. Clean retirement/release;
635GATT reads over130seconds,connected at end. No assert/watchdog in this run.
This reveals phase-dependent skips: the earlier20second result is not a general
stable-playback qualification.

The separate250us guard image`ed4b17a59098090aea3b0af5b6a0ee0386d401f0fd42b38fa4b17595f1ff7155`
failed about17.4seconds into audio: FSMERR2, rwble.c513,params00400020/0,
then interrupt watchdog/reset and ACL disconnect. Stopped timing experiments,
removed that setting, rejected stale reduced-guard configurations. The guard
remains1.25ms. No assertion suppression or unknown-error acknowledgement added.
Objdump/addr2line match the exact unhandled-error ISR fallback atlinked4038f4b0
through4038f4ca. Triggering timing/state sequence and minimum safe clearance
remainUNKNOWN; no mandatory ISO hardware blocker established.

Normal stereo restored, image`9d9d72e3bf393385188e3ed0d0dde43dc2943a59010ea10c53caef20d8410fb3`.
Short regression1399valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,one startup silence write. Serial closed; playback running.
Next: read-only trace of actual ACL completion vs BIS programming/deadline/EOF
before any further guard reduction. [Full evidence and confidence](reverse_engineering/acl_bis_guard_failure.md).

## 2026-10-19 — REA-guided ownership investigation

REA CLI6.7.0 rejected the C3 soft-float RISC-V native profile; no ABI flags or
configuration were changed to force it. Used existing Ghidra12.1.4 directly on
exact archive members and verified observations against objdump/relocations.
No successful REA native Evidence ID is claimed.

New runtime evidence recovered from the old log: error snapshot active3fcb728c
matches ACL1, queue020503 means consumer3/producer5/count2, mode bit26clear.
Generic old DTM fields beingffffffff mean unavailable here, not RX corruption.

LIKELY failure direction: native start callbacks run~0.93ms before nominal time;
with1.5ms reservation+250us guard, nextACL preparation can occur atBIS+~0.82ms,
before its1msdeadline. The experimental head predicate conflates queue and
arbiter ownership; it can refuse own deadline/EOF work after arbiter advance.
Exact failed ordering/hardware-current identity remainUNKNOWN. Direct push still
uses native BLE dispatch, and native remove(mode1) does not clear a foreign
active object. H4 independently tracks staged timing and referenced records;
its coexistence threshold units/mapping remainUNKNOWN.

Added read-only replacement-path last-state fault telemetry and24 RTC words
(versioned/checksummed,96bytes). Existing abort/retirement gates unchanged.
Diagnostic/default-off builds and host gatePASS; new error-path runtime capture
is unqualified. No flash/RF experiment this step; working playback left untouched.
Next: ordered actual ACL/BIS transition trace before reducing guards or changing
abort ownership. [Evidence, arithmetic, tooling limits and recorder](reverse_engineering/acl_bis_ownership_investigation.md).


## 2026-10-19 — ordered ACL/BIS trace preparation

Added a 64-record first-window diagnostic trace combining ACL preparation/frame,
BIS push/frame/deadline and programmer-end boundaries in controller-clock order.
It samples arbiter and programmer ownership separately. The diagnostic installs
only the established ACL wrappers when full ACL tracing is disabled. No ownership
gate, guard, abort or receive timing changed. No flash/radio experiment performed.
The ring is DRAM-only, freezes at capacity and logs from the task after return;
it cannot reconstruct a later crash. See the ownership investigation for record
kinds, limitations and the conservative next experiment.
Diagnostic build and host gate PASS; linked ACL start/frame wrappers and the
recorder are IRAM-resident. The new transition trace is build-qualified only;
no hardware ordering or callback-latency result is claimed.


## 2026-10-19 — conservative ordered trace live result

20s mono BIS1+Mac ACL:1998/1998 selected receptions,3 unscheduled gaps/PLC,
zero decoder errors/drops/stale; radio/worker cleanup clean. Mac156 GATT reads
of255bytes/28s,still connected. I2S drops/errors0,underruns2 by first5s report
and unchanged thereafter. Full64-record first-window trace:7 completed BIS events
retired+1032us from anchor; preparation lead931us; deadline+1006us. Two ACL
preparation wrappers24.5/26us. No sampled ownership mismatch; later-window and
failed-guard ordering remainUNKNOWN. No guard/abort policy change. Restoring
normal playback after bounded test. Full hashes and scope in ownership report.

Normal player restored and verified after diagnostic: image SHA256
`13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`.
Short observation reached2601valid frames per BIS,loss0/0,decode_errors0,
input/output drops0,scheduler fault0,I2S drops/errors0,one underrun counter.
Serial capture closed. This is a short regression only.


## 2026-10-19 — rolling trace and queue completion separation

Rolling64-record trace now samples across the full bounded diagnostic and freezes
on valid queued-BIS/foreign-arbiter disagreement. Flags distinguish valid queue,
published and EOF states; task draining stops producers first. Fixed DRAM2560B;
no allocation,callback logging,guard reduction or new global-stop permission.
Native sch_prog.o end-handler+1e..cc confirms queue-head callback dispatch and
retirement without an arbiter identity test. Experimental frame/end admission
now checks queue identity; deadline bit26 still requires queue+arbiter identity.
All native removal/retirement receipts and fault retention remain enforced.

Two20s conservative hardware runs:
- Recorder qualification:1993valid+8PLC,errors/drops/stale0;18708 transitions,
  no sampled disagreement;Mac147 reads/28s,connected at end.
- Queue-completion change:2000valid,PLC0,errors/drops/stale0;18694 transitions,
  no sampled disagreement;Mac149 reads/28s,connected at end. Selected
  subevents1/3=1334/666;no unscheduled gaps. Backing/lease release confirmed.
  I2S drops/errors0,underrun counter2. These are bounded results,not a causal
  comparison of loss rates or evidence of production coexistence.

Diagnostic build/host gatePASS. Reduced-guard failure remains unresolved; no
ownership mismatch was observed at sampled boundaries,and freeze-on-mismatch
branch was not exercised. Change remains default-off diagnostic only; normal
ISO backend still requires ACL idle. Evidence/hashes in ownership investigation.

Normal stereo image `13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`
restored after both tests. Short observation reached1398valid/BIS,loss0/0,
decode_errors0,scheduler fault0,I2S drops/errors0,underrun counter2. Serial closed.


## 2026-10-19 — exchange-memory state attribution

Added read-only mapped hardware slot word0/backing-reference and raw1/raw2 masks
to the rolling diagnostic trace; fixed buffer3328B. No global-stop/guard changes.
20s BIS+ACL:1977valid,2selected misses+22unscheduled gaps=24PLC,decoder errors/
drops/stale0;radio/worker/lease clean. Mac155 GATT reads,connected at end.
I2S drops/errors0,underrun counter2. Diagnostic build/host gatePASS.
Retained64 records correlate ACL ref022d and BIS ref025a;raw1 after ACL staging,
raw2 singleton at RX/deadline,raw3 at EOF entry. LIKELY executing-slot indicator,
not a stop receipt: all retained nonempty queues had count1;multiple outstanding
entries and error transition behavior remainUNKNOWN. Full hashes and limits in
ownership investigation. Normal stereo restored after diagnostic.

Restored normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211;
short observation998valid/BIS,loss0/0,decode_errors0,scheduler fault0,I2S drops/
errors0,underrun counter1. Serial closed; no full-duration regression claimed.


## 2026-10-20 — native multi-entry hardware-state observation

Added default-OFF `C3_CIS_RE_ET_QUEUE_OBSERVE`:task-only,bounded32 snapshots,
minimum137ms spacing,only queue count>=2. No ISR hook,radio/controller write,
new event,guard reduction or stop-permission change. Diagnostic build/host gate
PASS. 45s stereo capture yielded15 snapshots spanning11.88s:allcount2,two valid
entries,one raw1 pending-shaped slot and one raw2 slot matching consumer and
backing ref030e. Handles queue index wrap. This strengthens raw2 executing-slot
attribution with queued-ahead work;error transitions/global abort remainUNKNOWN.
Playback4200valid/BIS,loss1/1,decode_errors0,scheduler fault0,I2S drops/errors0,
underrun counter1. Full identity,hash and limitations in ownership investigation.

Both ON and OFF firmware builds pass; the observer symbol is absent from the OFF
image. Restored saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211.
Short post-restore observation1799valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,underrun counter1. Serial closed;build option leftOFF.


## 2026-10-20 — observation-only hardware identity classifier

Added component-format classifier for queue bounds/validity,lifetime,callback/
token,backing reference,raw2 singleton and repeated-sample agreement. No native
ABI/layout assumed. Integrated into experimental rolling trace only;no stop,
retirement,admission or official API capability change. Reason flags describe
observations,not controller errors. Added host negative cases and UBSan check.
20s conservative BIS+ACL:1991valid,3selected misses+6scheduling gaps=9PLC,
decoder errors/drops/stale0;radio/worker/backing/lease clean. Mac144 GATT reads,
connected at end. 3986 identity matches/7974 own-queue observations;other3988
have state/no-unique-raw2 reasons only,consistent with completion boundaries.
No changed-sample or identity-reference failures counted;no arbiter disagreement
observed. Existing sync observer dropped54 records;rolling trace retained latest64
of18628. Diagnostic build/host gate/UBSanPASS. Foreign-arbiter stop remains
unqualified. Full evidence and hashes in ownership investigation.

Saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored after diagnostic. Short check1798valid/BIS,loss0/0,decode_errors0,
scheduler fault0,I2S drops/errors0,underrun counter1. Serial closed.


## 2026-10-20 — intermediate trailing guard experiment rejected for lack of coverage

Tested a temporary1ms next-ACL clearance while retaining1.25ms before BIS and
all stop/retirement guards. Initial20s run clean but lacked new-region coverage
counter. Follow-up120s:10327valid,4selected misses+1671unattempted events=1675PLC,
errors/drops/stale0,radio/worker/lease clean. Mac659 GATT reads/130s,connected.
The new region was selected0times. Thus safety/benefit of smaller clearance is
NOT established;experimental capability/helper changes reverted before commit.
Stale NEXT_GUARD_HUS!=2500 is explicitly rejected. Fixed1.25ms geometry retained.

Unattempted events account for13.923% of12002 output frames,selected-packet
misses0.0387% of10331 attempts. No sampled ownership disagreement or asserts.
Phase differs from prior run:do not attribute loss-rate differences to a guard
which admitted no extra events. Next investigate nominal ACL duration versus
actual native completion and why BIS anchors are rejected. Full hashes and
confidence/limits in ownership report. This is not production BIS+ACL support.

After rollback,diagnostic2500HUS buildPASS. Focused native-CMake execution of the
new rejection clause accepts2500 and rejects2000/500;the timing capability was
not retained. Saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored;short observation2999valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,underrun counter1. Serial closed.


## 2026-10-20 — ACL duration evidence and later-copy candidate fix

Added read-only paired ACL start/EOF and mapped program-duration observations,
plus admission reason counters. Repeated candidate checks are not unique lost
events. Anchors verified in667 records;EOF handler return can exceed programmed
duration by~999us. RF versus IRQ/handler delay remainsUNKNOWN;nominal duration
alone is not a completion receipt. No shorter-guard policy enabled.

Fixed experimental planning to retain an event while its last copy still meets
lead;each selected copy passes original lead/guard checks. Exact39-bit prior-
attempt exclusion prevents duplicate events. Existing first-anchor API behavior
and normal stereo planner unchanged. Host wrap/stale/single-copy tests and UBSan
PASS. Moved progress UART logging from planner into fixed8-entry SPSC ring.

Controlled20s fixture:one previously skipped event selected and its third copy
received;first/last leads1.2965/3.6925ms. Overall1994valid,7packet losses/PLC,
zero unattempted gaps;decoder errors/drops/stale0,resources clean,Mac138reads and
connected. Progress drops0. This is one deliberately covered case,not broad
loss-rate improvement or production coexistence. Fixture defaultsOFF;official
ISO backend still requires ACL idle. Full hashes and preceding runs in
[ACL budget and candidates](reverse_engineering/acl_budget_and_candidates.md).

Final normal/diagnostic buildsPASS;late-planning fixtureOFF in both caches.
Restored saved normal stereo image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211.
Short observation reached cumulative11610valid/BIS,loss0/0,decode_errors0,
scheduler fault0,I2S drops/errors0,underrun counter2. Serial closed. Next:identity-
bound actual ACL retirement and longer natural-phase planner qualification.


## 2026-10-20 — Native hardware identity investigation

Read-only archive/disassembly pass recovered C3 `r_lld_core_init` full-word
MMIO equality check: `0x60031004 == 0x09001b00`, mismatch invokes platform
assertion (`lld.c:324`). Hardware compatibility signature LIKELY; instructions
and expected value CONFIRMED, field encoding UNKNOWN. No live read performed.
H4 input magic/version checks are RAM configuration checks, not hardware IDs.
Equivalent H4 identity remains UNKNOWN after bounded direct-call/MMIO analysis;
indirect initialization/ROM paths remain. No firmware changes or flashing.
Artifacts pinned by hashes; [evidence](reverse_engineering/hardware_version_check.md).


## 2026-10-20 — ACL programmer queue retirement observer

Added identity-bound before/after observation to the existing native-end wrapper.
Exact callback/context/anchor/slot,paired EOF and queue consumer/valid/count
transition are required;this grants no scheduling or global-stop permission.
Short20s live test:1996valid,5PLC,zero unattempted gaps,667retirement matches,
zero changed/no-EOF cases,10.5..12us EOF-to-retirement observation. Mac145 GATT
reads/28s,connected. Decoder errors/drops/stale0,resources clean. Host gate,
focused UBSan and both buildsPASS. See [detailed evidence](reverse_engineering/acl_budget_and_candidates.md).


Two-minute follow-up: 11,131 valid + 869 PLC / 12,000 frames (7.24%); 820
unattempted events and 49 selected packet misses. ACL connected through 679
GATT reads. All 3,999 qualified retirement transitions matched; zero changed
or no-EOF cases. Decoder errors/drops/stale zero; cleanup clean. Phase-dependent
admission remains the blocker; no guard or admission policy changed. Separate
sync diagnostic streams dropped records, as detailed in the evidence report.


Saved normal stereo image `13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`
restored after the diagnostic. Short observation: cumulative 2,799 valid frames
per BIS, lost0/0, decode_errors0, scheduler fault0, I2S drops/errors0, underrun
counter1. PCM peak was zero in this capture (source silence); no audible-quality
claim. Serial closed. Build-acl duration returned to20s,late fixtureOFF.


## 2026-10-20 — Read-only completed-ACL admission comparison

Added hypothetical admission counters with unchanged guards and radio policy.
Two20s runs clean;first found0 extra candidates,second found1. In second run,
1789/2010 receipt/identity-qualified comparisons failed exact current-or-next
anchor alignment. Displacement not yet measured;no tolerance introduced.
Second run1,888valid+114PLC,ACL connected through150GATT reads;667retirement
matches,zero changed/no-EOF,decoder errors/drops/stale0. Builds/host gatePASS.
Next measure native anchor history;no production coexistence gain claimed.
Details and hashes: [admission evidence](reverse_engineering/acl_budget_and_candidates.md).


Normal saved stereo image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored. Short capture reached1,398valid/BIS,lost0/0,decode_errors0,radiofault0,
I2Sdrops/errors0,underrun counter1. Serial closed. Diagnostic remains20s and
late fixtureOFF. No continuous stereo+ACL capability enabled.


## 2026-10-20 — Native anchor updates and 60ms GAP experiment

Resolved the anchor mismatch:all2,364 displaced30ms observations matched raw
schedule fields captured at retirement;nominal interval residual -22.5..136.5us.
Native-next shadow now binds exact next-anchor and event-counter identity;
3,849 matches in a20s run but no new eligible candidates with fixed guards.
No radio admission or stop policy changed.

Added diagnostic GAP interval selection24(default30ms) or48(60ms).60ms was
accepted by the Mac.120s run:11,860valid,141selected losses/PLC (1.17%),zero
unattempted events;ACL connected through449GATT reads.2,001retirement matches,
no changed/no-EOF,decoder errors/drops/stale0,cleanup clean.10,110displaced
60ms anchors matched native history. One phase only;not a general zero-skip
claim or two-BIS+ACL support. Default remains30ms. Full evidence and hashes in
[admission report](reverse_engineering/acl_budget_and_candidates.md).


Restore regression found a separate software stop in saved normal stereo image:
first split-slot insert returned raw1,accepted mask0,fault1 at~31.9s. SDU counters
froze at2920/BIS;PLC continued. No assert observed;causeUNKNOWN (not confirmed
late). No ownership bypass attempted. Full hard reset recovered same image;
40s capture reached4600valid/BIS,lost0/0,decode_errors0,radiofault0. Serial closed.
This remains unfixed. Next priority is a failed-insertion timing/ownership
snapshot before extending the split scheduler to ACL. Details/hashes in report.


## 2026-10-21 — Custom scheduler reconstruction and first core

REA6.7.0 native adapter rejected relocatable RISC-V object;direct installed
Ghidra12.1.4 headless fallback succeeded,checked against objdump/readelf. New
confirmed native insert reference:now + rwip_prog_delay*625 +1000HUS. At delay3
this is1.4375ms;late insertion remains an unproven cause of the saved-player fault.

Implemented internal plain-C fixed8-entry ISO scheduler core:two BIS/three copies
and control,protected ACL ranges,expired-opportunity selection,independent copy
cancellation,generation/token checks and fail-closed uncertain ownership. It is
host-tested policy,NOT yet the native radio scheduler or a full arbiter clone.
Exact native lead helper and first-copy-late/two-BIS geometry cases pass ASan/
UBSan. Integrated host gatePASS. Normal and opt-in trace-enabled buildsPASS.
Prepared one-shot split insertion-refusal capture;task logging only,no forced
reuse. Trace disabled again in both caches. No flashing/live dispatch/rejection
reproduction in this phase;running board firmware unchanged.

Next implement and qualify the native dispatch adapter,including preparation
when slot0 is skipped,asynchronous cancellation and partial-acceptance retirement.
[Contracts,hashes and implementation boundaries](reverse_engineering/custom_scheduler.md).

## On-device custom scheduler policy test, 2026-10-21

CONFIRMED: opt-in `C3_CIS_RE_ISO_SCHED_PROBE` runs 30 explicit checks before
BLE initialization, then replays coherent split-calendar snapshots in a static
priority-1 task. It never publishes a radio job or modifies native scheduling.
Tests cover native admission lead, clock/generation wrap, missed-first survival,
protected ACL ranges, duplicate cancellation and unresolved ownership.

C3 v0.4 passed all 30 checks in 812 us; scheduler state is 328 bytes. The
55-second live capture ended at 5,803 valid SDUs per BIS, loss 0/0, decoder
errors 0, I2S drops/errors 0 and two underruns that stayed flat. Native split
scheduler showed 5,894 groups, no rejects/faults. Startup reported 15 skipped
logical events; this is not zero-loss cold-start qualification. No observed
assert, watchdog or unexpected reset.

The model accepted 356 live snapshots; eight had no eligible future opportunity,
and 348 retained a later opportunity after expiration of the first. These are
hypothetical pending-plan decisions, not native queue ownership receipts or RF
recovery measurements. Maximum task-side elapsed replay time was 10,237 us,
including possible preemption; minimum free task stack was 2,192 bytes. This is
not an ISR execution-time bound. The algorithm remains task-only.

Firmware SHA256: `0740df909403c46393d94fb6476e8ff73abad4667a9ec9a9ec6d0fe3a76f19b5`.
Capture SHA256: `ef22269882951251e215622fd717622e40a9e5006c996b6fe06b7543422336a9`.
IDF/controller pin unchanged: `fff9895c82d744c7237be8847347bdd1b07c6643` /
`51d9dfd`. Logs and images remain outside Git. Probe defaults OFF; the diagnostic
image is installed after an intentional USB reset to capture its startup result.

UNKNOWN: custom radio dispatch, partial batch acceptance and two-BIS plus ACL
production behavior. Next: first-eligible receive-group preparation and a backend
adapter with fresh publication checks and independently verified retirement.

Follow-up startup capture: after the intentional reset, the same image passed
30 checks and reached999 valid SDUs/BIS, loss0/0, decoder errors0. Its replay
maximum elapsed time was19,148us (task scheduling included), exceeding the
first capture's10,237us. The observer has no real-time execution guarantee.

Added `c3_iso_scheduler_publish_at` as an internal backend admission gate. It
checks current lead immediately before recording publication intent, expires
only the late pending job, preserves later copies and refuses stale generations,
invalid clock values and uncertain ownership. Success does not submit anything
to hardware. Target build and focused ASan/UBSan host tests pass. New tests
exercise exact lead, one-HUS lateness, time advancing after selection, duplicate
publication, uncertain-state immutability and wrap. This new gate is not wired
to live dispatch and is not in the installed diagnostic image.

## Fresh-publication gate device check, 2026-10-21

CONFIRMED: diagnostic firmware with ten additional startup checks passed all
40 checks on C3v0.4 in997us. The added checks execute the production
`publish_at` gate: selection then lateness, later-copy survival, exact lead,
duplicate publication and uncertain-owner immutability. Target build and
focused sanitizer host test passed. No radio dispatch policy was changed.

A45-second capture reached4,203 valid SDUs/BIS, loss0/0, decoder errors0,
I2S drops/errors0, one startup underrun that stayed flat, and no native split
reject/fault. Later-copy recovery reached33/48. Startup still reported15
skipped logical events. No observed assert/watchdog/unexpected reset.
Replay accepted307 snapshots, one had no future opportunity,306 retained
later opportunities after expiration of the first. Maximum task-side elapsed
replay11,951us includes possible preemption; minimum free stack2,192 bytes.
This is model execution alongside native scheduling, not custom radio dispatch.

Installed firmware SHA256:
`15c7f02ed5004c02ba111de5fe70e815c04434404f7b569ee2cf393a9cdd713f`.
Capture SHA256:
`39e9a737316e0511b5bb96bea002e774f94515c989aa65307a86dc404f9e2fb3`.
IDF/controller pin unchanged. Serial closed; diagnostic image remains installed.
Next remains first-eligible group preparation and guarded backend submission.

## Live custom ISO admission, 2026-10-21

Implemented opt-in `C3_CIS_RE_ISO_SCHED_DISPATCH`: the custom policy now controls
actual ISO reservation submission, retains later eligible copies and bootstraps
from copy2 or3. Native arbiter/timer/programmer remain in use; native ACL policy
and the normal ACL-idle gate are preserved. See
[adapter and failure evidence](reverse_engineering/custom_scheduler.md).

CONFIRMED bounded live results: copy2 bootstrap1001 groups/5007 started and
released jobs; copy3 bootstrap1001 groups/4012 started and released jobs. Both
cleanly stopped with zero policy/scheduler faults or decoder errors. Copy2
progress loss0/0, final drain valid1001/1001 lost2/2. Copy3 progress loss1/0,
final drain valid1001/1002 lost2/1. Boundary losses are not silently excluded.

Initial no-margin runs failed closed before native acceptance (one raw native1,
one local expiration). Full chip resets separated experiments; no forced
retirement.100us publication margin plus independent late-prefix accounting
resolved the tested path. Original raw1 cause remains UNKNOWN. Partial accepted
batch failure still retains ownership; graceful unwind remains to implement.
No observed assert/watchdog/unexpected reset in the captured experiments.

C3v0.4; IDF `fff9895c82d744c7237be8847347bdd1b07c6643` controller `51d9dfd`.
Copy2 firmware SHA256 `96a4d0be3fc877fd42b831e153411f21758bd8d9f21d6b58b97e87089fd15603`;
capture `e7a1da61ddfe9401afa2bcba163d715959387852fa483141c78e5b9b4d576b56`.
Copy3 firmware `e60ab35d6ac7d3964b49617add4d32179f1b3678de5c94b9913bbd6dbccdd588`;
capture `87dd16b5d88e7131c5ddf25ce78cb6aa5f3ce3f5d3e99a6b55b6c2b4dc3fcda7`.
Host receiver gate and ASan/UBSan scheduler/dual-prefix group checks PASS.
Callback WCET/full stack bound, long runs and two-BIS+ACL remain unqualified.

Unlimited follow-up: policyON, forced omissions0, shadow taskOFF, detailed
insertion traceOFF, run_seconds0. A35-second capture reached3199 valid SDUs/BIS,
loss0/0, decoder errors0, I2S drops/errors0 and one flat startup underrun.
There were3241 policy batches, all starting at copy2,16383 starts/releases,
and no rejection/policy/scheduler fault. No observed assert/watchdog/reset.
This is a bounded observation of an unlimited configuration, not long-run
qualification. Native first-copy bootstrap still occurs once before split
admission begins. The source was silent for parts of the test; complex-audio
and audible regression qualification remain separate.

Installed unlimited firmware SHA256:
`2abd2adef81bf26e68718a405f3043abcd6b0b66e8a1b2a446f738f3863e3033`;
capture `08d02c2f9218343adb3e4b13b532447e638f5bd5c3b8737598f1285efbc9ea9e`.
Feature-disabled target build also PASS. The experimental unlimited image is
left installed, serial closed. Repository option defaults remain OFF.
Next: exact native refusal classification/partial-acceptance recovery, complete
callback timing/stack qualification, then protected native ACL integration.
A global native scheduler replacement is not implemented by this adapter.

## Local empty-admission recovery, 2026-10-21

CONFIRMED: custom dispatch can abandon an unsubmitted local batch and replan
one future BIG event without reset. The backend requires zero native submission
calls and no accepted/started/retired/canceled native-node bits; the model must
also contain no published, active or uncertain jobs. Pending model entries are
canceled transactionally. An exact-parent one-shot receipt authorizes one
bounded retry through the existing BIG planner, advancing anchor, payload
counter and channel selection together. The skipped logical event is counted.
No native lists, timers, ACL records or ownership guards are overridden.

Test-only `C3_CIS_RE_ISO_SCHED_EMPTY_EVERY=64` cancels the first three local
opportunities before any insertion, exercising the empty-admission path. It
is disabled by default and requires custom dispatch. A20-second C3v0.4/nRF
run produced2000 attempts,31 injected empty plans,31 retries and1969 admitted
groups. All10911 started jobs released; no rejects, policy/scheduler faults,
decoder errors, observed asserts/watchdogs/resets. Shutdown receipt clean=1.
Final valid SDUs1970/BIS, losses32/BIS;31 whole events were deliberately
omitted. Do not describe this fixture as a loss-free reception test.

Firmware SHA256 `7ff88f6a161eae6b63e0cecbbd954ccd3aa9cd44c1c00b0c6015ebd196f9fd42`;
capture `e348135354c10b97dc009437e5eb7072cd4c011f081109793d98f09ee63f8eab`.
IDF/controller pin unchanged (`fff9895c82d744c7237be8847347bdd1b07c6643` /
`51d9dfd`), C3v0.4. ASan/UBSan scheduler tests and full host gate PASS; tests
require unchanged state when abandoning published/active/uncertain/stale jobs.

Native refusal after a call, partial acceptance and repeated local failure
beyond the one-retry budget remain terminal/retained cases. This change does
not classify raw native status1 or implement native rollback. Next: measure
callback stack/timing, capture/classify native refusals, then protected ACL
integration. Logs and binaries remain outside Git.

Fault injection disabled follow-up: dispatchON, run_seconds0, empty_every0.
The30-second capture reached2800 valid SDUs/BIS, loss0/0, decoder errors0,
I2S drops/errors0 and two startup underruns that stayed flat. No observed
assert/watchdog/reset, native rejection or policy/scheduler fault; empty/retry/
injection counters stayed0. This is not long-run qualification. Feature-disabled
and normal custom-dispatch target builds PASS. Serial closed; normal unlimited
custom-dispatch image remains installed.

Installed firmware SHA256:
`625d607938aebad19ed17dc126e1fb2850443fe0b14827b8af23c5e27f5e80fe`;
capture `060a48243541c113a2fe6a9d8ead9190caa357356fed2529a5fd3b663891750d`.
The retry receipt is invalidated before every new attempt, including validation
failure, so it cannot authorize a later unrelated attempt. This conservative
stale-receipt guard was code-reviewed and included in the follow-up image.

## ISR stack risk measured and reduced, 2026-10-21

Added opt-in cycle/stack extrema tracing; see
[measurement methods and failure record](reverse_engineering/custom_scheduler.md).
An initial `rdcycle` probe bug caused8 automatic illegal-instruction panic/reboots
in the23-second capture. Device held in ROM, then fixed using official
`esp_cpu_get_cycle_count()` (C3 performance CSR0x7e2); no RF/PHY change.

Corrected measurement found64 bytes observed ISR stack headroom in model load.
Moved its328-byte transaction scratch into fixed component DRAM through an
alias-checked internal workspace API. Model commits remain transactional.
Retest observed640 bytes load headroom,960 admission,736 native insert,1040
start; all sampled calls ISR, no invalid bounds or record drops. These are
sampled positions, not a worst-case whole-call-chain stack bound. At160MHz,
observed maxima were26.9us load,132.1us admission,6.3us native insert,128.3us start.

Ten-second workspace test:1002 admissions,6012 insert calls,5206 started/released
jobs, no scheduler/policy faults or decoder errors, clean shutdown. Progress
loss0/0; final drain1001 valid SDUs and6 losses per BIS. No panic/assert/watchdog
or unexpected reset after the probe fix. Full host gate and focused sanitizers
PASS. Generic API and official public ISO headers unchanged. No new native
refusal/partial-acceptance recovery was enabled.

Baseline corrected-probe firmware SHA256
`4075a3a3e19c37b4482b61b75ff9081bedf094bb0c3b4df94d3cafa0ba81ce8d`,
capture `4c17bacaf66878ed08adefe0135c7bf9b5398ec92e9ff25c3f8e7812a45a0d4d`.
Workspace measured firmware `72a41ceb5a062ff529bd7c6027ff5d0b29968aa5db98e6323ed194f5b9563037`,
capture `b9900236b9809bf874d664a1e1ce64476caca69c4a4d38f6b3191ce05618abf3`.
IDF/controller pins unchanged, C3v0.4; logs/images excluded from Git.

Workspace follow-up with metricsOFF and run_seconds0:30-second capture reached
2600 valid SDUs/BIS, loss0/0, decoder errors0, I2S drops/errors0 and one flat
startup underrun. No admission/policy/scheduler fault or observed unexpected
reset/assert/watchdog. Full host gate, focused ASan/UBSan tests and both measured
and uninstrumented target builds PASS. Instrumentation remains disabled in the
installed unlimited custom-dispatch image; serial closed.

Installed firmware SHA256
`7707fe276eeb98837d55ca2a226b7ef380b549dffaf1253a28b6de491bc07b4a`;
capture `ec535597c3d252232ce21998971cb5bdfd01c53099a6b76c1ebb865a2d396c9b`.
Next: classify native insertion refusals and assess partial-acceptance recovery
without relaxing ownership, then protected ACL integration. The measured stack
margin is not an exhaustive nesting or long-run stability qualification.


## Verified native late-refusal recovery, 2026-10-21

CONFIRMED on C3v0.4, ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643
(dirty), controller51d9dfd: actual ROM insertion has no archive-style insert
hook calls. Recovered its fixed-time late branch with ROM disassembly and
read-only Ghidra; see [evidence](reverse_engineering/custom_scheduler.md#rom-fixed-time-refusal-recovery-2026-10-21).
Added optional pinned-code/clock/ownership evidence capture and one bounded
retry only after proven absence of native acceptance. No native list clearing.
Other refusals and partial acceptance still retain ownership.

Tests: full receiver host gate, ASan/UBSan predicate tests, audit-enabled target
build and audit-disabled target regression build PASS. Ten-second forced-late
fixture:15 real native refusals,15 proofs/retries,4954 starts/releases, clean
shutdown, no scheduler fault. SDUs valid988/987, lost15/16 (intentional missing
events included). No observed assert/watchdog/uncommanded reset.

Restored normal unlimited two-BIS playback with custom dispatch and auditON,
fixture0, metricsOFF. Thirty-second startup capture reached2798 valid SDUs per
BIS, lost0/0, decoder errors0, PCM drops0. One I2S underrun was already present
at startup and did not increase through the last I2S report. Latest scheduler
snapshot:13951 starts/releases, fault0. ROM fingerprint and clock identity
verified; no natural native refusal occurred in this capture. Serial closed.
This is bounded validation, not full-duration stability or ACL coexistence.

| Artifact | SHA256 |
|---|---|
| forced-late firmware | 7ad3704967045cc483cc2aa0d2e1e69c0b76aaf35d6a002026f77d9d484eda2d |
| forced-late capture | 68d5b2527e6eb9767b7b4b1f7d55b2cf7701f0e1498851345359a2e40016cc0a |
| installed normal firmware | 8ecfebb8e15e80314c6ce5943f26b37285cab25e25dd6070188904c9723a8337 |
| normal capture | f0ae72ca0a641c57b5fde6bd0c66524bc9e6642655478d5f3c415241a427cf9a |

UNKNOWN: generic native refusal ownership, partial acceptance recovery, full
ISR WCET/stack qualification with audit, production continuous BIS+ACL.
Next experiment: classify actual conflict/partial-admission paths before any
further recovery; keep their current fail-closed guards. No CIS claim.


## Refreshable protected scheduler intervals, 2026-10-21

Implemented internal `c3_iso_scheduler_protect`: serialized, allocation-free,
transactional geometry refresh for up to two protected intervals. Pending ISO
jobs overlapping a protected range become BLOCKED; later copies remain eligible.
Overlap with PUBLISHED, ACTIVE or UNCERTAIN jobs rejects the entire refresh
without changing ownership. Previously blocked jobs are not revived by an empty
or newer snapshot. Uses an eight-bit decision mask, not a full ISR stack copy.

CONFIRMED host tests cover exact endpoints, controller wrap, stale generation,
invalid ranges, no mutation on ownership conflict, all three unresolved ownership
states, and seven-job two-BIS selection preserving later copies/control. Full
receiver host gate, focused ASan/UBSan and player target build PASS. No new
undocumented ABI, register access, native hook, public API change or hardware
flash. Installed working unlimited playback image remains unchanged.

Integration boundary: live split admission currently supplies zero protected
ranges and its completion checks expect all seven jobs. This helper is not yet
wired to ACL capture and does not enable BIS+ACL. Next adapt skipped-job masks
and completion/retirement as one transaction, then connect independently fresh
ACL snapshots under controller serialization. Never reinterpret BLOCKED as a
receipt for a job already submitted to the native scheduler. Freshness, guards
and ACL coexistence remain UNKNOWN on hardware. IDF/controller and last tested
chip pins unchanged from the preceding section; no crashes in host checks.


## Non-prefix split omissions, 2026-10-21

CONFIRMED implementation: custom split dispatch now derives an explicit
seven-bit never-submitted omission mask from scheduler state. Selection requires
ordered matching BIS1/BIS2 copies and control for the same full payload count,
at least one pending copy per BIS, and a pending control job. Published, active,
uncertain, retired and malformed batches are not valid new selections. Selection
is read-only and preserves outputs on failure. All128 omission masks and all
three unresolved ownership states are covered by host checks.

Only selected nodes reach native insertion. Commitment compares acceptance
against the selected mask, not a contiguous tail. After binding the exact group
tokens, `c3_split_radio_omit_unsubmitted` accounts EXPIRED/CANCELED/BLOCKED
holes through the existing prepared-job discard receipt. It verifies that each
omitted bit was never accepted/started/retired/canceled. Native accepted nodes
still require normal completion/removal; omission is not native cancellation.
A late initial job can bootstrap past a protected middle copy to copy3. Empty
selection still uses the existing zero-call bounded retry guard.

DefaultOFF `C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE` provides two protected ranges
matching the middle-copy windows. This is synthetic geometry, not a captured
ACL reservation or ACL scheduling permission. It requires custom dispatch.

C3v0.4 hardware, same pinned dirty IDF/controller as preceding tests: ten-second
fixture completed1002 groups,3269 starts/releases, scheduler/policy faults0,
decoder errors0 and clean shutdown. Omitted3006 jobs: initial expired copy plus
both protected middle copies per group; first selected index2. Final valid
SDUs997/1002, lost6/1. This validates ownership/retirement, not zero-loss audio.
No observed assert/watchdog/uncommanded reset. Firmware SHA256
85435c5fe954746231b39f5aa42c27ba3b7cc798233573891699eeaba35c016f;
capture23ebd633d0835bbae992800c9548593d11972332fff5886ddf39a1ad45968437.
Full host gate, focused ASan/UBSan and fixture/normal target builds PASS.

UNKNOWN: real two-BIS+ACL coexistence. Fresh ACL capture is not yet connected
to these ranges. Calendar snapshots deliberately retain their conservative
mask restriction: omitting first copies cannot silently authorize ACL admission.
Next: bind a fresh, identity-checked ACL window to one BIG admission, with
expiry at ACL rescheduling/start. Arbitrary native partial acceptance remains
fail-closed. Official public headers unchanged; no RF/PHY changes.


Normal restore after omission fixture: test windowsOFF, run_seconds0, custom
admission/auditON. Twenty-five-second capture reached2198 valid SDUs per BIS,
loss0/0, decoder errors0, PCM drops/errors0; one flat startup I2S underrun.
No observed panic/assert/watchdog/uncommanded reset. Last scheduler snapshot
had11382 starts and11380 releases with two jobs still in progress, fault0; this
unlimited run was not stopped for a final cleanup receipt. Serial closed.
Installed firmware SHA256
d4faa6eacd6ef71e2b05d5e30e90340b639aa32a8cb2a9e30b434cbb4daefd6c;
capturebc6c0264978ca27185699f42bd2b21e051fa413ebf2e5f2e88b0fd46951cbf54.


## ACL snapshot to protected-window bridge, 2026-10-21

Added internal task-only `c3_acl_protection_build`, using existing evidence-backed
ACL recording formats and classifier. Two snapshots must bind the same link,
record, event counter, access address, CRC, PHY, control, concrete scheduled
window, duration, priority/state and callbacks. Both must have identical known
arbiter attribution, including pending/active/secondary ownership; an attribution
transition is rejected. Clock samples and current time must advance within an
explicit bounded age modulo controller wrap. No periodic anchor extrapolation.
The output is one guarded component scheduler interval; failure preserves output.
Guard and age values are experiment policy, not hardware timing constants.

CONFIRMED host coverage: valid conversion, exact guard arithmetic, time wrap,
stale/reversed samples, identity/event/time/duration/callback/PHY changes and
arbiter-attribution transitions. Focused ASan/UBSan PASS. No undocumented native
layout/prototype was added, no RF/PHY/MMIO writes and no callback changes.

IMPORTANT integration limit: this task-only converter is not wired to live
split admission. Matching snapshots cannot lock native scheduling or invalidate
on subsequent ACL start/rescheduling/disconnection. A concrete native event
also does not establish future recurring ACL windows. Until controller-side
serialization and an epoch invalidation contract are established, conversion
is geometry only and the normal ACL-idle gate remains. Next use the existing
ACL lifecycle trace to establish that invalidation/recheck boundary; do not
publish two-BIS jobs based on a task snapshot alone. No new radio claim.

Per user instruction, future test firmware need not be restored to normal
between experiments. This step performs no flash. Pinned IDF/controller and
last tested C3v0.4 unchanged; no new hardware test, crash or assert observation.

Final bridge verification: full receiver host gate and warning-free player
target rebuild PASS. Focused address/undefined-behavior sanitizer run PASS.


## Observed lifecycle epoch, 2026-10-21

Added internal defaultOFF `C3_CIS_RE_ACL_EPOCH_OBSERVE`. An atomic32-bit
component counter packs observed transition generation and nesting depth.
Entry/exit both invalidate prior tickets; no ticket can be read during nested
transitions. Unbalanced exit, nesting overflow or generation exhaustion latches
failure rather than wrapping/reusing an old ticket. Upper24-bit generation is
finite: long observer runs must handle exhaustion; no automatic reset.
No callback logging/allocation. This is not a native ABI, controller lock or
allocator lease.

Observation edges: existing ACL start/frame wrappers, wrapped arbiter
insert/remove and component probe link-up/down publication. Full trace mode
uses its current wrappers and requires remove tracing. A lightweight mode uses
the same previously recovered raw callback ABI without the full trace logger;
existing playback insert/remove bodies are enclosed so all early returns
balance the epoch. Linker undefined roots retain these wrappers from the static
component archive. The non-trace single-ACL callback probe combination is
rejected to avoid duplicate callback owners.

When enabled, existing ACL timing capture reads tickets before/after capture
and rejects in-flight/change observations. `lifecycle_epoch=0` means untracked.
New task-only `c3_acl_protection_build_tracked` requires both snapshots to carry
the current matching ticket and rechecks after geometry conversion, preserving
output on failure. Normal geometry-only API remains explicit and unchanged.

CONFIRMED host tests: nested entry/exit, permanent failure on underflow/overflow
and generation exhaustion, unchanged output on unreadable ticket, refusal during
transition and after a completed transition, and successful tracked conversion.
Full receiver host gate and focused ASan/UBSan PASS. Observer-enabled actual
playback target build PASS; linked start/frame wrappers are in IRAM at
403882b0/403882ce for this build; atomic compare-exchange helper is also in IRAM
(4039715c). These addresses are build results, not native ABI constants.

Build investigation: enabling full trace in the playback configuration hit
existing mutually incompatible profile prerequisites; those gates were not
relaxed. A separate minimal compile harness then exposed an unrelated existing
`c3_bis_handoff.c` maybe-uninitialized warning in its unsupported all-features-off
profile; no runtime test or workaround was attempted there. The qualified
playback configuration with lightweight observation built successfully. Initial
link failure from archive extraction was fixed with explicit wrapper roots.

UNKNOWN coverage: ROM-internal calls and explicit `__real_` calls can bypass
link wrappers, including current split backend native calls. Two matching
tickets do not serialize native submission, prevent a later ACL transition or
cover subsequent periodic ACL anchors. Therefore this observer is diagnostic
invalidation only: NO normal ACL-idle gate or native ownership check was relaxed,
and no live two-BIS+ACL admission is enabled. Next measure covered vs bypassed
lifecycle edges and establish controller-side serialization/horizon coverage
before consuming a protected window in native submission.

No flash or hardware run in this step; installed image untouched. IDF/controller
pins and last tested C3v0.4 unchanged. No observed runtime crash/assert test here.

Final default-observer-OFF playback rebuild PASS; no compiler warnings/errors.
Observer remains opt-in; no firmware was flashed.


## Direct split-call epoch coverage and first live observer test, 2026-10-21

CONFIRMED source change: split backend `insert_raw` and `remove_raw` explicitly
bracket their direct `__real_r_sch_arb_insert/remove` calls with the opt-in
observer. Both completion removal(mode1) and redundant-copy cancellation(mode0)
share this path. Raw a0 results are saved before epoch exit, preserving their
existing interpretation. No native return status, list mutation or ownership
receipt rule changed. A normal-task logger reports readable/ticket only.

Source inventory of explicit real arbiter calls: normal split backend is now
bracketed directly; receive insert/remove wrapper bodies were already bracketed
in the prior change; full trace and fallback epoch hooks bracket their real
calls. The separate no-radio `c3_split_reservation_probe.c` fixture still has
unobserved direct calls and was OFF in this test. ROM-internal calls remain
UNKNOWN. This inventory is source evidence, not complete runtime coverage.

Hardware test on C3v0.4, pinned dirty IDF/controller unchanged: observerON,
custom dispatchON, synthetic blocksOFF, native rejection injection0, run10s.
1002 groups,5014 starts/releases, scheduler/policy faults0 and clean shutdown.
All sampled epoch tickets readable, advancing from4864 at startup through
6870272 after shutdown (advertising also invalidates the global observer).
Nested observation did not remain busy or latch failure in the capture.
No observed panic/assert/watchdog/uncommanded reset. No ACL was connected in
this test: ACL start/frame/connection-lifecycle coverage remains untested here.

Playback reports reached998 valid SDUs/BIS, lost0/0 and decoder errors0.
Final drain:1002 valid/BIS, lost2/2. I2S drops/errors0; underruns1 at startup,
2 near the bounded stop and15 at I2S shutdown. These drain/underrun counters
are reported separately; the test does not establish loss-free final drain or
continuous playback latency. Do not attribute every final underrun to the
observer without a matched measurement.

Full host gate and focused epoch/protection ASan/UBSan tests PASS. ObserverON
player target build PASS without compiler warnings/errors. Firmware SHA256
2125260a5f86d2df473d138e2d11ffba7369945960d3f0547dacf28675bccca7;
captureaf21dd0a0c00c5b56108495233e9247eeb827c89caa7f29c2b667f0ec03453d4.
Per user instruction no normal-image restoration: the bounded10-second test
image remains installed, so its completed audio session is stopped. Serial closed.

Next: observe real ACL transitions and identify the controller-serialized
recheck/horizon boundary. Epoch observation still grants no admission; normal
ACL-idle and partial-acceptance guards remain. Two-BIS+ACL remains UNKNOWN.


## Real ACL epoch/window observation, 2026-10-21

Added task-only diagnostic sampling when both ACL identity probe and epoch
observer are enabled. A static second-snapshot scratch avoids adding a complete
snapshot to the sampler stack. Each connected sample attempts two coherent
captures plus tracked geometry conversion with explicit experiment age2000HUS
and setup/tail2500HUS each. Compact result/tickets/cumulative counters enter
the existing fixed record ring; normal task logging drains them. It also compares
the previous sample ticket with current ticket, showing when it is stale. No
native scheduling, radio-record writes or ACL admission occurs in this helper.
The guards are observation policy, not qualified safe coexistence margins.

CONFIRMED hardware: C3v0.4 with Debian MT7925 controller28:D0:43:64:23:4D,
SSH root@192.168.11.224, BlueZ5.82. Two successful ACL connect/hold/disconnect
cycles, public handle1 reused. C3 connections at7366/20756ms and requested
disconnects at19165/32164ms. Event counter advanced normally and reset on new
connection while observer tickets remained newer. Last logged cumulative
tracked geometry pass/fail231/0; logged later samples showed old_invalid1 and
first/second/current ticket agreement for successful conversion. This confirms
observation freshness on the sampled paths, not complete native hook coverage.

48-second startup capture, no observed panic/assert/watchdog/reset or stack
overflow. Task low-water headroom sampler1140bytes, logger1024bytes. Debian
reported both connections successful and both requested disconnects completed.
Full receiver host gate and target build PASS. Identity-diagnostic target emits
two existing unused-function warnings in player main (receiver_service_entry,
start_periodic_sync_probe); no compiler errors or new probe warnings.
No BIS playback or concurrent BIS+ACL was run; identity mode deliberately
suppresses receiver-owner launch and advertises for the diagnostic ACL.

Pinned dirty IDF/controller unchanged. SHA256:
- firmware7aa35c2aec8c491a9af63f92e45d8154f160aaa05d6420127ee8934230908dc5
- serial46a5fbdeb36330cfac1366b5abff19f4113310838ff694a616e991262669c66e
- Debian transcript a6619124fdc2d12be7dea8f4a4116a7a2ee2cb55081f422b55a0ef709739abc6

Per user instruction no playback restoration: the read-only ACL diagnostic image
remains installed and advertising; serial closed, Debian disconnected. Next bind
one independently rechecked concrete ACL window to a controller-serialized BIG
admission, including protection against later ACL anchors. ROM bypass coverage
and whole-horizon coverage remain UNKNOWN; normal idle/ownership gates intact.


## Whole-batch preflight before a concrete ACL anchor, 2026-10-21

Implemented internal task-only `c3_acl_protection_before_anchor`: read-only
preflight over a selected seven-job model. It requires matching tracked ACL
snapshots, the ACL as the observed pending head, no active/secondary arbiter
object, empty programmer observations with matching producer/consumer, valid
model generation/selection and a final unchanged epoch. Every selected job must
have publication lead and finish before the guarded concrete ACL start and
within20,000HUS(10ms) from now. No next ACL anchor is projected. Boundary touching
is allowed; one HUS past the bound is rejected. No model mutation, allocation,
callback, native submission or ownership release occurs here.

CONFIRMED host/sanitizer cases: end boundary, exceeded end/horizon, controller
wrap, stale/mismatched snapshots, active/secondary/programmer ownership,
producer/consumer disagreement, insufficient lead, wrong generation, a blocked
initial copy, published ownership and epoch invalidation. Full receiver host
gate, focused ASan/UBSan and diagnostic target build PASS.

Added static task scratch for synthetic split-plan checks in the existing ACL
identity diagnostic. Geometry:7 jobs spaced2396HUS, audio duration2300HUS,
control2700HUS, publication lead3075HUS. Initial late copies expire normally.
This phase is arbitrary relative to any actual broadcaster: fit ratios are
not audio throughput/loss estimates. The explicit native_calls0 log describes
this synthetic preflight, not normal ACL controller operation.

C3v0.4/MT7925 Debian live observation: one connect/hold/requested-disconnect,
32-second startup capture. Last logged cumulative fit/unfit108/33; tracked
geometry pass/fail139/2. Both acceptance and refusal paths were exercised.
Reasons for the two geometry failures are not individually attributed by this
compact record. No observed panic/assert/watchdog/reset or stack overflow.
Minimum observed task headroom sampler1148bytes/logger936bytes. No concurrent
BIS receive/transmit was attempted. Dirty IDF/controller pins unchanged.

SHA256 firmware5727e456ca041e0050189b804b1ad592d3e888132fcae49c37fbe0aa718a4f2a;
serial83cbf63b1115b4fc12fbc43ac659cd1cad4c91da134f97f0e72c516d738e37b4;
Debian955689a2d088a7b548b0743688eeefea6fc4c2c9231cc5a598c28ce24cd2c559.
Read-only diagnostic firmware remains installed; serial closed, Debian
connection released. No normal-playback restoration, as requested.

UNKNOWN/unimplemented: a native controller-owned serialization/submit boundary
and complete native bypass coverage. The task preflight itself cannot establish
a lock or grant a radio lease; there is no native submission after this test's
check. It is not connected to normal split admission and does not relax idle or
partial-acceptance guards. Next bind these checks to an evidenced controller
execution point and preserve the native ACL backing across receiver setup.


## Controller-task serialized read-only recheck, 2026-10-22

Added defaultOFF `C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT`, requiring identity/epoch
and controller-poll observers. One fixed software mailbox copies a prepared
snapshot/model from the sampler, consumes it once after native `r_rwip_schedule`
dispatch, and publishes a compact result to the logger. State progression is
EMPTY/WRITING/READY/RUNNING/DONE/EMPTY; busy offers are counted, not overwritten.
No callback logging/allocation, scheduler insertion, RF programming or native
ownership change. The callback rechecks epoch and captures fresh native ACL
state under one FreeRTOS critical section, then evaluates the existing whole-
batch before-anchor predicate. It preserves stock dispatch exactly once and
skips during cache-off/ISR contexts using the existing poll guard.

CONFIRMED passive test on C3v0.4 + Debian MT7925:14 controller checks ran on
btController but all were stale and rejected before capture. Delay11..46 ticks
at FreeRTOS1000Hz (11..46ms), cycles1187..1793. Passive polling is not a prompt
notification and cannot satisfy the current1ms snapshot-age bound. No gate was
relaxed to make this test pass.

Added defaultOFF `C3_CIS_RE_ACL_PREFLIGHT_WAKE` diagnostic alternative: after a
successful offer only, the normal sampler invokes the existing read-only HCI
RSSI roundtrip (`ble_gap_conn_rssi` through `c3_coex_acl_barrier`). Never called
from controller/ISR context. This prompts native controller work without taking
vendor-offload signal1, which is coexistence-owned in this configuration.
A failed HCI request does not reclaim/cancel a mailbox; normal controller drain
still owns it. The HCI roundtrip is not a scheduling lock or admission receipt.

CONFIRMED prompted hardware test:16/16 checks ran in btController, all captured
fresh state and passed, with0 tick delay and unchanged epoch across the critical
check. One ACL connect/hold/requested-disconnect; no observed panic/assert/reset,
watchdog or stack overflow. Observed critical-check cost7021..14883cycles at
160MHz with PM disabled (~43.9..93.0us); not a WCET bound. Sampler minimum
headroom992bytes, logger928bytes; controller stack headroom not measured.
Busy-offer counts are diagnostic mailbox backpressure, NOT lost audio packets.
No BIS playback or native arbiter submission was attempted in either run.

New host mailbox protocol test compiles actual mailbox code against explicit
controller/clock/capture/predicate substitutes. Covers copied caller storage,
backpressure, ISR deferral, exactly-once consumption/drain, stale refusal before
capture, epoch change during capture and critical-section entry/exit around
checks. It does not test native serialization. Full receiver host gate and
focused ASan/UBSan PASS; both diagnostic target builds PASS. Native ABI and
public official ISO headers unchanged. Pinned dirty IDF/controller unchanged.

SHA256:
- installed prompted firmware7be434a756c3c7231bb2cce33ebdc46f495be45e2b7269a3b9e8e8e1d873d276
- passive serial330aeb488d5d245bb6df6a53a0ff6e6e5a32ed0b2249a388a3f83e45c3f0c063
- prompted serial08e2158aef565552b7fb32dab8b65cb375c6099f249d0f6e72e6bc0e236a1477
- passive Debian4ced5985f4a1b2983c1bddd1802491c2f5924aee2f36f85c370360a7e192e8ec
- prompted Debian4196a30c9e79477294a4522b426c030ede48f0d662a68f74c2b2dc4441e17840

Diagnostic image remains installed/advertising, no normal playback restoration;
serial closed and Debian disconnected. UNKNOWN: full ROM bypass coverage,
controller stack/WCET and native submission at this boundary. Next run one
bounded no-radio native scheduler experiment after the same recheck, with
independent acceptance/retirement receipts; do not jump to two-BIS RF submission.
The normal ACL-idle and partial-acceptance guards remain intact.


## Native no-radio insertion at the controller boundary, 2026-10-22

Implemented defaultOFF `C3_CIS_RE_ACL_CONTROLLER_NOOP`, requiring prompted
controller preflight and the qualified controller clock helper. Starts with the
same fresh whole-batch check under the same controller critical section, then
checks time again immediately before preparing/submitting its own node.
Reuses the already-qualified132-byte raw node offsets from c3_sched and
c3_split_radio: time+4/+8, duration+16, flags/priority+20, start+24, cancel+32.
It inherits the captured ACL flags/priority word and clears the existing
0xc000 fixed-time policy mask exactly as the split backend does. No native C
structure/prototype was invented. Raw insertion/removal shims use the existing
a0/a1 evidence. Direct calls invalidate the observation epoch explicitly.

Three distinct fixed nodes are used once each per boot. The next is considered
only after earlier nodes are RETIRED; none is recycled. Raw refusal, changed
accepted time, unexpected/duplicate callback, cancel/defer or ambiguous removal
latches failure and retains all nodes. No force-removal/ownership relaxation.
The start callback only records time/ownership/queue words and removes its own
exact active node(mode1) if the programmer is consistently empty. A clean
receipt requires raw removal0, active own->0 and identical programmer indices/
count before/after. Compact receipts have fixed storage; logging/fault reporting
runs in the normal task. Callback/helpers are emitted in IRAM; nodes/receipts in
DRAM. There is NO BLE programmer push, packet TX/RX, exchange-memory write or
RF/PHY setting change. Duration625HUS is an arbiter parameter; active ownership
is released in the callback, so this does not hold the radio for312.5us or prove
hardware event completion.

CONFIRMED first one-node test: insert0, callback, remove0, own active pointer
cleared and empty queue unchanged; both ACL connection cycles completed. Then
extended to three independent nodes to test repeatability without reuse.

CONFIRMED final C3v0.4 + Debian MT7925 hardware run,43-second startup capture:
- Three native insertions returned0; three callbacks; all states RETIRED(4).
- Distinct addresses3fc9ef08/3fc9ef8c/3fc9f010; active own->0 for all three.
- Programmer queue000b0b/000b0b/000202 respectively stayed unchanged; removals0.
- Callback time minus requested time=-1861HUS for all three (-930.5us).
  This is the native preparation callback before the anchor, not an on-air
  timestamp. LIKELY corresponds to3 coarse slots of preparation lead plus
  ~7us callback/getter overhead, consistent with recovered native timing.
- Two successful connect/hold/requested-disconnect cycles; no further nodes
  after quota exhaustion or reconnect. No observed assert/panic/watchdog/reset,
  stack overflow, cancellation or latched fault. Event counters kept advancing.
- Observed controller critical-check cost15113..29701cycles (~94.5..185.6us at
  fixed160MHz); includes the extended diagnostic path, not a WCET bound.
  Sampler low-water992bytes, logger912bytes. Controller/ISR stack not qualified.

Full receiver host gate and all target builds PASS. Host mailbox tests cover
the default no-submission branch; the raw native no-op ABI/path is validated by
these bounded hardware receipts, not host mocks. No official ISO API change.
Pinned dirty IDF/controller unchanged; coexistence remains enabled, no offload
slot was stolen. Wi-Fi airtime and full RF coexistence were not exercised.

SHA256 final firmware31636087ecd986feb72a439bf2e2fcad6b195c014aa5262df0e699ba93645b5d;
final serial60c0d7995b4517d0c470e092a9111c6814493ea147986640dd585caa29809953;
Debian df4a90bd15b1cc399862a2ab41bcc7500c7c2c49533a32c3cc40239ed86008d9.
Initial single-node firmware23b70f8202de8f36a22bb9e84ea431f36b53ed5f17bdd25ecb556e1f3bd1b8c9;
capture92328725e5f1cccd7c3e22200cd7ce99e80d885e1b0541628fa2723931038727.

No restoration: diagnostic image remains installed/advertising with its three
nodes already retired and quota exhausted. Serial closed; Debian disconnected.
This proves bounded native arbiter admission/callback/retirement alongside ACL
at the controller boundary, NOT concurrent BIS RF reception, whole seven-job
publication or partial-acceptance recovery. Next qualify a selected no-radio
batch at that boundary, then integrate independent BLE activity backing while
preserving ACL state. Normal RF admission/ownership guards remain intact.


## Seven-node controller-boundary batch (2026-10-22)

CONFIRMED on C3 v0.4, pinned dirty ESP-IDF commit
`fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`:
the opt-in `C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH` prepares seven distinct static
nodes before publishing them in one controller-task critical section. It checks
lead again before each insertion. No packet programmer, exchange-memory or RF
configuration is touched. All options remain off by default.

A conservative software bound was corrected: the 10 ms event envelope now has
its publication lead in addition to that envelope. Previously the lead consumed
the same 10 ms horizon. The complete modeled envelope must still fit 10 ms and
the concrete guarded next ACL anchor remains the earlier hard cutoff. This is
a planning-policy correction, not evidence of a changed hardware limit.

43-second capture with two Debian MT7925 connect/hold/requested-disconnect cycles:
- planned/called/accepted/retired masks all `7f`, fault=0;
- seven inserts returned 0, seven exact-own callbacks removed with return 0;
- all seven states RETIRED(4); each active pointer became zero;
- packed empty programmer queue `000707` stayed unchanged in each receipt;
- callback minus requested time -1861 HUS for six nodes, -1860 HUS for one
  (-930.5/-930 us): native preparation callbacks, not on-air timestamps;
- no observed assert, panic, watchdog, cancellation or unexpected reboot;
- 25 reported controller checks cost 10357..37308 cycles (64.7..233.2 us at
  fixed 160 MHz), not a WCET bound; sampler/logger low-water 992/800 bytes.

Full receiver host gate, focused ASan/UBSan preflight tests (including seven-job
geometry, guarded ACL rejection and wrap), batch-ON and batch-OFF target builds
PASS. Partial-acceptance failure and node reuse remain unqualified: ambiguous
ownership latches failure and retains storage. Busy mailbox offers are not RF
packet losses. Controller/ISR stack usage remains unqualified.

Installed firmware SHA256:
`b28aa4a21032d40c6ff4ce128299e2a460f554f5cb7692e55b783f3f232db6e3`.
Serial capture SHA256:
`e6acc24476cea37c5feb9207f27a1bc0719dfe800b69b2dd5c0e026e13ebbc54`.
Debian transcript SHA256:
`9adc8863ff189dfbfb5acd5a1e96bfb4b4da712cb263acfb9fa7cc43609b8636`.
Logs and firmware are outside Git. Diagnostic image stays installed, its one
batch quota exhausted; serial closed, Debian disconnected, audio disabled.

UNKNOWN: actual concurrent two-BIS RF reception with ACL. This test retires
nodes at preparation and does not occupy the radio for their declared duration.
Next experiment: audit independent BLE activity backing and packet-programming
ownership with ACL preserved, then qualify a bounded RX event. No normal
BIS+ACL admission guard is relaxed by this result.


## Controller-boundary backing preview (2026-10-22)

CONFIRMED on C3 v0.4, same pinned dirty IDF/controller as the preceding batch
experiment: controller preflight now reads the existing mapped seven-record
backing plan under its task critical section. It reuses the qualified mapper,
manager/identity/overlap validator and ordered activity IDs 2/3/8/4/5/6/7.
Observed lifecycle epoch must match the captured ACL before and after reading;
the captured ACL binding must also match. A static result stores the observation.
The existing scoped observer retains its allocator-scope checks. The preview
acquires NO lease, performs NO record stores, and cannot authorize radio writes.
A valid preview is diagnostic only and does not relax normal admission guards.

38-second live capture with Debian MT7925: 19/19 reported previews valid,
mask `1fc`; seven no-radio nodes again accepted and retired with masks `7f`
and fault=0. ACL held approximately 19.7 seconds and disconnected on request;
no observed panic/assert/watchdog/reset or ownership fault. Sampler/logger
low-water 992/880 bytes. Observed controller critical cost 41728..70180 cycles
(260.8..438.6 us at 160 MHz), including the additional read-only mapping checks;
not a production timing guarantee or WCET. Controller stack is still unqualified.

Full host gate PASS after adding the new observer substitutes to the mailbox
harness (the first gate failed at link because those substitutes were missing).
Target build PASS. Mapper/record validity is hardware evidence; mailbox host
substitutes do not prove native ABI. The final source combines the two diagnostic
log lines into one; that logging-only revision built and passed the host gate,
while the installed tested image retains the two-line format.

Tested/installed firmware SHA256:
`0728da5ccda49e5218f81c3dca62a8b946ac04959da9ea8d24f250b15490a096`.
Capture SHA256:
`30b441abdfd8847ab6beccbf3fc42cdde6d25f5b9bd36eeaedfe7dd024b6b5ed`.
Debian transcript SHA256:
`24983123299ed9e34dcfb0b53e056c473ff744f4f15dde14252185439d226f51`.
Serial closed, Debian disconnected; diagnostic firmware remains installed with
its batch quota exhausted, no playback restoration.

UNKNOWN: reservation/allocator ownership spanning controller publication through
packet-programmer retirement. Mapping and raw free state are not that lease.
Next: connect the existing ACL-preserving constructor lease to publication with
fresh identity/epoch validation, then exercise one bounded RX job and exact
queue/backing retirement before enabling a full two-BIS batch. Do not call
this preview actual BIS reception or software/hardware impossibility evidence.


## Explicit constructor map held across controller batch (2026-10-22)

CONFIRMED software mismatch: the compiled playback map3 contains activity1,
which is the live ACL slot in this diagnostic. The prior constructor acquisition
therefore correctly rejected that map. The validated candidate map2 is ordered
2/3/8/4/5/6/7 and does not overlap ACL1. This was a map-policy mismatch, not a
hardware limit or permission to weaken the ACL exclusion.

Added component-internal explicit-map constructor acquisition. Existing default
map acquisition remains unchanged; both validate the selected map before and
after the HCI barrier. The lease stores its own seven-byte map and revalidates
it on ready checks. A task-only authorization check lets the controller validate
an existing constructor lease without becoming its owner. Wrong handle,
changed ACL binding, changed RX owner generation and busy/duplicate/ACL-aliasing
maps remain refused. Original owner task alone can release.

Default-OFF `C3_CIS_RE_ACL_CONTROLLER_LEASE` requires the existing batch and
radio-scope diagnostics. Sampler acquires the explicit map; controller requires
fresh timing/backing preview plus authorization before no-radio insertion;
sampler releases only after every planned node is RETIRED and fault is clear.
No record stores or BLE programming occur. A partial/uncertain batch retains
its nodes and allocation guard. If no batch is admitted the diagnostic retains
the lease rather than guessing cleanup; no production timeout is implemented.
The wrapper guards the verified IP+1196 allocator path, not all unknown internal
allocation paths. No native manager busy-state values are invented.

CONFIRMED 40-second C3v0.4/Debian MT7925 capture, pinned dirty IDF
fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd:
- ACL connected at8069ms, explicit lease acquired8086ms, clean release8177ms;
- planned/called/accepted/retired all7f, fault0; all seven native removals0;
- ACL held until requested disconnect27618ms (~19.5s), no observed reset,
  assert, panic, watchdog or ownership fault;
- 20 reported checks cost41635..83104cycles (260.2..519.4us at160MHz);
  sampler/logger low-water848/896bytes. Not WCET; controller stack unqualified.

Full host gate and target lease-ON build PASS; lease-OFF regression build PASS.
Guard tests additionally check explicit-map alias rejection, caller map-copy
independence, delegated authorization without release permission, changed
binding rejection, and successful alternative map when the default aliases ACL.
Firmware SHA256 b9aa6e2cadd55980ea006a5de07d0b2edd1f5fa9c7d80095f81ca527e3a42451;
serial b8e5642901148ad2889cbaa97aed7d62b4a611f9586d93ad3588784ed0b441af;
Debian a3a1a647c269dca650ccfe7b793171f0e3b696afbc6487f2fad9149dd716e7c4.
Logs/images excluded from Git. Installed diagnostic remains, quota exhausted,
lease released, serial closed, Debian disconnected; no playback restoration.

Next: use this explicit map/owner lifecycle to stage a bounded RX descriptor,
then prove exact packet-programmer and backing retirement with ACL preserved.
Actual two-BIS+ACL RF operation is still UNKNOWN. No official API changes.


## 2026-10-22 — RX backing staged under controller-batch lease

CONFIRMED: explicit-map lease now stages seven free RX-shaped records through
the existing fourteen-offset write set, holds them across the seven-node native
batch, verifies/restores all90bytes per record and releases cleanly. Template0
is unchanged; fixed scratch preserves the compact task stack. C3v0.4+MT7925
ACL stayed connected until requested disconnect; no observed fault/reset.
Full host gate and staging-ON build PASS. This does not program the radio or
prove packet reception. Details, hashes and timing: latest leased RX-record
staging entry in [validation](validation.md). Next: one bounded packet-programmer
submission with exact queue retirement, then a full BIS batch.


## 2026-10-22 — One programmed RX event with live ACL

CONFIRMED: the new controller-boundary path published one native RX descriptor,
requested an owned deadline end, received EOF, proved the exact queue pop,
restored staged records and released its lease. Two boots passed independently;
final ACL stayed connected~19.45s until requested disconnect. Initial lead-time
refusal made zero native calls; an extra250us synthetic lead fixed the bootstrap
without relaxing guards. Full host gate and RX-ON/OFF builds PASS.

No valid payload was received/decoded and no continuous BIS+ACL claim follows.
Next attach a real BIS plan and activity-specific drain, then receive a known
packet. Evidence, budgets, hashes and limits: [validation](validation.md),
“One controller-boundary RX programmer event with ACL”.


## 2026-10-22 — Real LC3 BIS packet received alongside ACL

CONFIRMED: controller-boundary RX now admits one real BIS request, binds its
AA/CRC/channel under the explicit lease and uses the qualified activity-specific
descriptor drain. A100-byte LC3 packet matched the nRF's known tone frame exactly;
queue retirement, backing restoration and lease release passed with ACL connected.
A separate run matched the sender's LC3 silence frame. Full host gate and
BIS-ON/OFF builds PASS; capture checker passes and rejects corrupt expected data.

This is one-packet coexistence evidence, not continuous two-BIS+ACL playback.
The source is cached before ACL; no active-ACL reset is used. Next: repeated
real events, source refresh, then integration with existing SDU/official ISO
callbacks. See [validation](validation.md), “Real BIS packet through controller
boundary with live ACL”, for exact evidence, source-test fixes and limitations.


## 2026-10-22 — Seven repeated BIS packets with ACL and timestamp feedback

CONFIRMED: seven distinct native nodes now receive real BIS packets sequentially
under one retained lease. Fixed programmer/timer storage rearms only after clean
retirement and logger acknowledgment, with no per-event timer allocation.
Initial untracked test received2/7; timestamps showed packets moving toward the
window edge. Added bounded sparse software anchor feedback; final7/7 targeted
packets matched the known100-byte tone, all nodes retired and lease released.
ACL stayed connected~27.84s until requested disconnect, no observed reset/fault.
Full host gate and repeat-ON/OFF builds PASS.

This is task-paced bounded evidence, not continuous playback or a loss-rate
measurement. Cache remains15s and quota7, no native node reused. Next: reusable
node lifetime and faster planning, source refresh, then existing SDU/ISO delivery
and two-BIS opportunities. See [validation](validation.md), “Seven real
controller-boundary BIS events with sparse clock feedback”.

## 2026-10-22 — Both BIS identities received with ACL

CONFIRMED: the controller-boundary repeat diagnostic can now alternate BIS1 and
BIS2, deriving each stream's AA/CRC/anchor/channel through the existing qualified
planner. Previous payload counters are tracked per BIS; packet clock feedback is
shared across the BIG. Seven targeted packets passed: four BIS1 tone frames and
three BIS2 silence frames, each byte-exact against distinct sender input. Swapping
expected channels correctly fails validation. All seven nodes retired, backing
was restored, lease released, ACL stayed connected until requested disconnect
(~27.84s), and no assert/reset was observed. This also received a valid BIS1
packet on channel32; previous channel31/32 concerns are not a universal channel
hardware failure with this source/path.

LIMIT: this remains seven spaced opportunities, NOT paired reception every10ms,
continuous stereo playback, retransmission recovery or a measured stream loss
rate. Normal stereo playback remains a separate ACL-idle backend. The current
mailbox/logger acknowledgment (~1Hz),100ms owner polling, seven unique-node
quota and15s source-cache lifetime must be replaced/qualified for streaming.
Next implement a fixed delivery/receipt queue independent of UART logging, then
recycle native nodes only after exact queue retirement plus absent references,
and admit both BIS windows against fresh ACL timing before feeding the existing
stereo SDU/decoder worker. Do not solve throughput by bypassing retirement guards
or issuing a host HCI command for every audio packet.

## 2026-10-22 — Buffered receipts and first native-node reuse

CONFIRMED: optional bounded receipt buffers decouple owner progression from UART
payload/admission dumps. Sampler archives completed controller checks (16 fixed
records); RX archives payload+identity+retirement evidence (8 fixed records).
Producer/consumer publication is atomic; full buffers backpressure instead of
replacing evidence. No new callback copying, logging or per-event allocation.
A seven-event live test still matched both sender channels byte-for-byte with
ACL connected. Owner rearmed several events before their payload dumps appeared.

A separate eight-event test then reused native node0 once after its original
receipt was consumed, exact retirement confirmed, and native pending/active/
secondary/programmer references absent. All8 packets matched: four BIS1 tone,
four BIS2 silence. Old and reused node0 receipts identify the same address and
distinct programmed times. Final timer/backing/lease cleanup passed; ACL lasted
~27.25s until requested disconnect, no observed assert/reset/watchdog. Enabled/
disabled target builds and full host gate checked; capture checker requires an
explicit single-recycle mode and exact eight-receipt/attempt evidence.

LIMIT: one node reuse is not indefinite streaming qualification. Owner sampling
remains100ms, host HCI kick is diagnostic, and only one selected BIS opportunity
is admitted at a time; no same-interval paired stereo or audible coexistence yet.
Source cache remains15s. Normal playback backend and official API unchanged.
Next replace diagnostic pacing with a bounded controller/owner streaming handoff,
archive native receipts without per-node UART acknowledgment, qualify repeated
node cycling, then paired admission and existing stereo ISO/SDU delivery.

## 2026-10-22 — Controller-paced stereo output with ACL

CONFIRMED: the experimental loop now repeatedly reuses seven native nodes for a
20second session and feeds a static stereo LC3/I2S worker. It uses fresh controller
poll snapshots and monotonically changing model generations, exact native queue
retirement, owner notification, and a recovered allocation-free native semaphore
wake. No per-packet HCI commands or offload-slot replacement. A valid packet can
end its owned RX event early; missing packets retain the1100us deadline fallback.

Progression on the controlled nRF two-BIS48k/100byte source:
- Native poll alone: ~20selected packets/s, most output frames concealed.
- Explicit native wake: ~98packets/s, repeated-node/audio cleanup passed.
- Early packet end/owner notification: ~160packets/s at48.75ms ACL interval.
- Standard GAP300ms control interval: two independent20s runs exceeded3800
  selected packets and rendered2000/2001 stereo frames. Latest delivered
 1934/1935 valid packets,1933/1934 rendered valid channel frames,67/66 PLC frames
 (~3.35% worse channel), zero decoder/output-drop errors, clean native/PCM/codec
 cleanup and requested ACL disconnect. This is not loss-free coexistence.

The normal official ISO/BAP backend remains ACL-idle. The new connector is an
explicit known-profile experiment: fixed20s/one session per boot, local40ms jitter
startup, no live BIG updates, no full repeated-copy recovery or public ISO routing
on this path. PLC includes unscheduled opportunities, not just RF errors. Timing
accuracy, arbitrary ACL parameters/load, unbounded sessions and reconnect cleanup
remain unqualified. The main remaining quality gap is admission around ACL,
followed by normal ISO/SDU integration and session lifecycle/source updates.

Native wake ABI, active-vs-flash archive distinction and evidence are documented
in `reverse_engineering/controller_stream_wake.md`. Full host gate, ASan/UBSan
pair-window tests, capture checks (including negative decoder-error case) and
feature ON/OFF builds pass. Radio callbacks remain allocation/logging-free;
vendor decoder internal allocation is still separately unqualified. See the latest
validation entry for exact counts, hashes, startup/refusal failures and limits.

Follow-up on the same installed image: eleven successful remote GATT read
counters were confirmed after waiting for BlueZ ServicesResolved. The ACL session
contained20seconds stereo output:2001frames,1932/1931valid channel frames,
69/70PLC (~3.5%), zero decode/output-drop errors and clean radio/PCM/codec exit.
This establishes low-rate control-read overlap, not arbitrary BASS/GATT-load
qualification. The test image remains installed and stops after20seconds per boot.

## 2026-10-22 — Scheduler explanation and audible cadence observation

Documented the [stock/custom scheduling boundary](scheduler_explained.md): our
ISO planner and RX lifecycle still use native arbitration, programming and
hardware timing; this is not a global stock scheduler replacement. No code or
firmware change, and no new hardware test in this update.

User reports audible dropouts approximately every0.3s. The last experimental
stereo/ACL configuration negotiated300ms ACL timing. Alignment with protected
ACL airtime is LIKELY, not measured or confirmed. Next correlate missing payload
counters with actual ACL anchors before assigning the cause or changing guards.

## 2026-10-22 — Alternate-copy selection experiment

CONFIRMED software behavior: experimental stream previously retired a payload
counter after any attempt, including misses. Added default-off
`C3_CIS_RE_ACL_STREAM_RECOVERY`: retain failed counters for later-copy selection,
select earliest opportunity across both BISes, suppress copies after success.
Normal public ISO backend and native ownership/ACL timing guards unchanged.
Host sanitizer tests cover recovery, channel ordering, duplicate suppression,
clock/payload wrap and transactional failure; full receiver host gate passed.

First20s hardware trial:3875selected,1945/1924good,1/5selected misses;
2001stereo frames,1944/1924valid,57/77PLC (~3.85% worse channel), decoder errors0,
but PCM output_drop3. Exact native retirement/lease/codec/output cleanup passed;
no observed assert/watchdog/reset. This is NOT a successful dropout fix or a
qualified replacement for the preceding image. Added bounded admission-refusal
and payload-gap traces to locate the scheduling holes before changing margins.

LIKELY limiting mechanism, derived from configured timing: this source spaces
copies1198us apart (2396us first-to-third), while the experimental owner-driven
selector requires2500us setup lead after rearm. After a1100us missed-RX deadline,
there cannot be enough remaining time to schedule the third copy of that same
BIS event through this path. This is a software timing restriction, not proof of
a baseband limit. Retaining missed counters is necessary but insufficient for
same-event recovery here. A preprepared later opportunity or a separately
qualified faster publication path is needed; do not simply bypass native guards.

Trace follow-up CONFIRMED: first32 gap records contain16 exact BIS/payload
matches to the first32 protection-refusal records. BIS1 refusal counters advance
by30 each time and ACL anchors by ~300005us, matching the negotiated300ms
control cadence. This establishes a periodic software admission hole for those
captured frames, not proof that every audible dropout or every loss is ACL-caused.
Other captured gaps lack this match. Prefix overflow is explicit (gaps196,
refusals100), so the trace is not a full-session loss map.

Reconstructed isolated diagnostic build, recoveryON:3788selected,
1921/1853good,14/0selected misses;2001PCM frames,1921/1853valid,80/148PLC
(~7.40% worse channel), output_drop1, decoder errors0, clean radio/codec/output
retirement. This is a failed quality gate, not a recommended playback image.
Recovery remains defaultOFF; no reservation, ACL guard or RF settings reduced.
The diagnostic image remains installed,20s/session exhausted; no normal firmware
restore. Next: preprepare fallback opportunities while retaining exact native
ownership/retirement, and independently resolve PCM output capacity failures.

## 2026-10-22 — Prequeued fallback and successful-copy suppression

CONFIRMED bounded hardware progression alongside one ACL:
1. Queue a no-radio first appointment plus real third-copy RX beforehand:
   BIS1 copy3 returned100bytes matching the external nRF tone fixture.
2. Open first RX, deliberately discard its valid payload, wait for the1100us
   deadline, confirm exact native queue pop, switch the checked staged channel
   word and let the prequeued third appointment receive: PASS for BIS1 and BIS2.
3. Keep a valid first copy instead: BIS2 copy1 delivered the source-matching
  100bytes and the prequeued tail callback retired without RF/queue advancement.

Both native nodes were accepted before the first requested start, retired exactly,
and backing/lease restoration passed. No owner-task round trip or new insertion
is needed between the failed first window and its fallback. ISR work is bounded
bookkeeping, private alarm disable and one precomputed staged channel transition;
no ISR logging/allocation. Capture checker checks identities, source bytes,
first-to-third timing, native queue receipts and ACL lifetime; deliberate wrong
copy/retirement/tail-RF alterations are rejected. Full host gate and probeOFF
translation-unit compilation passed. Default playback and official ISO API unchanged.

One BIS2 attempt failed to establish ACL (BlueZ local connection abort); no C3
ACL callback occurred and no receive evidence was counted. Unchanged image retry
passed. No observed native assert/watchdog/uncommanded reset in completed probes.

LIMIT: exactly one two-event pair per boot, one selected BIS, controlled source.
This does not establish continuous stereo recovery or fix the periodic ACL
admission holes. Missing-first behavior is injected payload discard, not natural
RF interference; pending tail removal is not implemented (tail skips RF at its
normal start callback). Current speaker image is the bounded BIS2 success probe,
not a continuous audio player. Next: fixed per-opportunity contexts/receipts for
repeated two-channel groups, then continuous audio/ACL quality checks and further
ACL admission work. [Design and exact switches](reverse_engineering/prequeued_fallback.md).


## 2026-10-22 — Repeated fallback and leading ACL margin diagnostic

Repeated first/third groups and remaining-copy single jobs are default OFF.
Both native nodes require exact retirement/absence before reuse; never-published
late requests can retry only with no native calls/references/publication.
Baseline repeated groups passed bounded ownership checks but failed stereo
quality (rightPLC350/2001 at5000HUS lead).3500HUS lead also worsened channel
admission. No dropout fix claimed.

Experimental `C3_CIS_RE_ACL_STREAM_SETUP_HUS=2000` reduces only the leading ACL
margin to1ms (default2500HUS=1.25ms; trailing margin/native duration unchanged).
First hardware run FAILED native lifetime after~16s audio:3011started/3009retired,
two accepted nodes uncertain; stop_refused0,no observed baseband assert/reset.
User heard fewer dropouts before stop. Do not use reduced margin for normal
playback or reduce the other side yet. Native ownership retained after failure.
Added cancellation/start/retirement fault receipts; no stop-permission relaxation.
H4 instructions rechecked: independent hardware-reference checks and conditional
record copying confirmed; H4 abort semantics remain unknown. Host receiver gate
and focused admission sanitizer test PASS. Details and hashes:
[prequeued fallback investigation](reverse_engineering/prequeued_fallback.md).


Correction to preceding margin report: the2000HUS preflight still encountered a
2500HUS final submission check. Those were mixed-policy tests, NOT effective1ms
clearance tests. Their failure/listening changes cannot be attributed to1ms.
Final stream admission now shares the configured setup/tail guards. User-requested
1000/1000HUS (500us each) bounded test is separate. `before_anchor` only consumes
the protected start as cutoff; trailing clearance is not independently qualified.
Second mixed-policy run retired3998/3998nodes but failed audio quality (PLC74/1666,
output_drop1). Defaults remain2500/2500HUS. See detailed investigation.


## 2026-10-22 — Working500us baseline and queue-attributed handoff

User selected500us per side as the controller-stream working baseline (defaults
`ACL_STREAM_SETUP_HUS=1000`, `ACL_STREAM_TAIL_HUS=1000`). Native ACL duration,
3075HUS publication guard and global-stop ownership unchanged. Before-anchor
admission only directly exercises leading clearance, not a post-ACL guard.

Read-only Ghidra/objdump recovered native completion by queue callback/token,
followed by exact validity/count/consumer pop. A next own tail may prepare before
the previous reservation ends. Added default-off `ACL_STREAM_PAIR_DEFER`: hold
that own tail without RF until exact first retirement; skip without RF after a
good first, resume only with checked lead after a miss, or retire an unprogrammed
late tail with a missing receipt. Foreign ownership still faults. Atomic RX faults
now reach owner so the diagnostic cannot silently stall. Fixed a native-return
register lifetime bug in the new held-tail release helper; checked emitted code.

Non-injected20s:3941/3941native starts/retirements,2595deliveries,good1959/632,
clean restoration; audio quality FAIL (PLC42/1368 of2000frames,output_drop1).
Forced-first-loss20s:4002/4002native starts/retirements,1994fallback recoveries,
4failed pairs,clean restoration; second BIS starvation remains. Neither corrected
run exercised a held tail, so that branch still needs a successful live receipt.
User reports longer undistorted periods. No long-run/stereo-quality pass claimed.
REA tools now connected but reject C3 ET_REL/soft-float ET_EXEC; direct read-only
Ghidra used with explicit provenance. [Evidence/design](reverse_engineering/deferred_bis_handoff.md).

Listening duration `ACL_STREAM_SECONDS` is1..120(default20); intentional loss OFF.
Normal public ISO/BAP backend remains ACL-idle; controller-stream is experimental.


## 2026-10-22 — Arbiter replacement implementation plan

Added [staged implementation plan](reverse_engineering/scheduler_replacement_plan.md).
Fresh read-only Ghidra/objdump check covers C3 insert/remove/cancel/timer/start
and H4 per-record preparation/ledger consumers. Global takeover remains gated on
complete native routing, callback quiescence, sleep/coexistence and programmer
ownership.500us is the working stream baseline. Latest Mac listening run timed
out ACL despite4089/4089BIS retirements and10safe late-tail skips; audio quality
failed. No further RF/settings changes were made for this planning request.
REA6.7.0 connected; native analysis rejects original ET_REL/soft-float inputs.
Recorded2residual unknowns and exported ledger outside Git; no REA artifact
verification claimed. Prepared boundary-trace image builds; hardware capture is
next. The plan includes channel-fair audio QoS with guaranteed ACL maintenance.

## 2026-10-22 — Separate first/fallback event storage

`c3_acl_controller_rx.c` now owns two fixed software records, each containing
its own eight-word programming descriptor, BIS timing plan, 200-byte payload
buffer and raw packet words. The fallback plan is prepared at bind time. After
exact first-event queue retirement, fallback selects record1 without overwriting
record0. Group rearm returns to record0 after reporting and absence checks.

CONFIRMED by source/build: storage is distinct and allocation-free in callbacks.
The target build passes. This is software storage separation only: current node,
receipt counters, deadline timer and physical activity backing remain serial.
UNKNOWN: live effect on audio/ACL stability; no new hardware result is claimed.
Next: separate per-event ownership/deadline receipts and qualify the transition
before permitting overlapping native programming or replacing the arbiter.

### Separate event ownership/completion records

First/fallback records now retain their own node identity, published/EOF/retired
flags, queue-pop receipt, removal status, callback/deadline/stop counts, packet
counts and copy/channel selection. The armed timer count is retained per record.
End-wrapper tickets identify the record; unexpected record changes fail closed.
The group switches only after the exact first native pop. Session faults remain
sticky, and physical activity/timer access stays serial. Target and host gates
pass. This increment does not authorize concurrent RF or global arbiter takeover.

## 2026-10-23 — Serial record qualification and source blocker

The separate-record20-second hardware run retired3998/3998native nodes, exercised
8fallback recoveries and1safe late-tail skip, restored the lease, and held ACL
until scripted disconnect. No assert or stop refusal. Audio failed: only1BIS2
payload versus2000BIS1. This is not stable stereo qualification.

The same-settings pre-separation comparison acquired ACL late and received no
valid payload; it is inconclusive for regression attribution. A known-tone rerun
was prepared, but the nRF USB device disappeared. Enumeration now finds C3 and
Pico only. Separate-record firmware has been restored on C3. No hardware
concurrency, global arbiter replacement or audio-quality success is claimed.

Added a fail-closed group reuse check: a fallback result requires the retained
first record's published/EOF/retired flags and successful removal receipt.
This final additional check is build-qualified only, pending source reconnection.

### Reconnected-source result and admission gap

Known-tone runs with sole USB feeder confirm BIS2 starvation in both shared and
separate-record builds; the storage change is not its origin. Separate-record
repeat with new per-copy counters retired4000/4000nodes and restored the lease;
selected2023payloads (good2001/22), no selected misses. PCM2001valid2000/22,
PLC1/1979, no output drops or decoder errors. Audio quality FAIL.

Selection/preflight attempts were BIS1 requests2306/13/11, fits1990/13/11;
BIS2 requests0/1977/312, fits0/1913/278. Fits are repeated attempts, not unique
frames or native acceptance. BIS2 candidates therefore reach preflight yet seldom
reach received receipts. LIKELY investigation direction: final insertion gates,
publication-lead consumption, and repeated selection; not evidence of a hardware
channel failure. Keep all retirement guards and500us margins. Next: measure final
noop submission refusal reasons and remaining lead before changing admission.
Target and complete host gate PASS; diagnostic image remains installed.

## 2026-10-24 — Final insertion diagnosis prepared

Added [final admission diagnostics](reverse_engineering/final_bis_admission.md).
The existing boolean protection check now delegates to one reason evaluator,
retaining admission geometry, ownership, age, epoch and publication-lead checks.
Experimental final submission tracks per-BIS/copy lease/state/claim refusal,
protection reason, remaining lead/snapshot age, later expiry, submit failure and
completed insertion batches. Fixed counters; logger drains after stream stop.

Target and full host gate PASS; added focused reason/boundary assertions.
This is measurement infrastructure, not a starvation fix. Actual refusal cause
remains UNKNOWN until the diagnostic is run. Samsung normal playback firmware
is still installed: no flash for this increment, to preserve the user's phone test.

## 2026-10-24 — Offline scheduler work without C3

Recovered native arbiter timer and deferred-cancellation contracts from original
object disassembly/relocations, cross-checking retained direct Ghidra export.
Added pure C timer-target calculation to the scheduler model: no MMIO, no live
integration. Host gate and address/undefined sanitizer scheduler test PASS,
including1250fine/delay sweep cases, wrap and invalid-input boundaries.

CONFIRMED static: timer target is clamped to now+400HUS (200us), independently of
RF reservation and insertion lead; canceled-list dispatch pops nodes before
calling node+32 and uses an initial bounded count. Corrected a prior raw-mask
note: bit0 is preserved by0xfc0f, not cleared. See [timer/cancel evidence](reverse_engineering/arbiter_timer_cancel.md).

This does not fix BIS2 starvation or reduce live timing margins. Samsung speaker
firmware remains untouched. No hardware result is claimed for the new model.

## 2026-10-24 — Conflict and priority shadow models

Added pure C six-way native conflict classification and pairwise priority-action
models, with no live caller or native field writes. Differential test agrees with
instruction-derived arithmetic over420000cases, including wrap, fine phase,
duration limits and touching/equal boundaries. Explicit branch-table tests cover
strict/equal priorities, active exclusions/exceptions and raw option modes.

Fresh read-only direct Ghidra and GNU disassembly cross-check actual C3 rev3 ROM,
not only archive objects. Conflict/priority branches agree with the models;
200us timer clamp and cancel callback ordering also agree. ROM does not use the
archive insertion hooks. Full host gate, ASan/UBSan test and both target builds
PASS. No hardware access or flash; Samsung firmware remains installed.

Remaining: whole-list displacement/option/deadline semantics and routing,
callback/sleep ownership, H4 arbitration equivalence, and live BIS2 refusal data.
See [conflict/priority evidence](reverse_engineering/arbiter_priority_conflicts.md).

## 2026-10-26 — Bounded whole-list insertion shadow

Added `c3_iso_arbiter_shadow.c` and internal header: canonical pending-list scan,
optional active node, earliest-time adjustment, tentative victim run, rollback on
later conflict/shift, insertion predecessor and raw coarse-bound checks. Fixed
capacity8, no allocation/native calls/controller mutation; no live caller.

Focused ASan/UBSan tests PASS, including10000transaction invariants, wrap,
rollback, floor-duration boundary and input/output alias rejection. Complete host
gate PASS. This is offline shadow progression, not a radio or native-state
qualification. Samsung speaker firmware remains untouched.
See [whole-list model](reverse_engineering/arbiter_whole_list_shadow.md).

## I2S clock synchronization review,2026-10-28

Reviewed upstream AirPlay surround source at f8aa855. [Findings and staged adaptation](airplay_i2s_sync_review.md): tagged DMA completion, physical presentation timeline and slow independent I2S rate discipline are useful; current BIS radio-anchor tracking does not close the DAC clock loop. C3 HAL has a temporary-divider workaround, so upstream live register bypass is unqualified. Source review/documentation only; no runtime change or flashing.

## I2S synchronization implementation plan,2026-10-28

Added [staged plan](i2s_sync_implementation_plan.md): preserve the working stream and radio, carry timing through PCM and tag DMA completions, map clocks, validate a shadow servo, then qualify a C3-specific actuator before opt-in clock control. First batch is observation-only. No runtime changes, builds, hardware tests or flashing in this planning step.

## Consolidated implementation audit,2026-10-28

[Plan-by-plan status](implementation_status_audit.md) distinguishes working BIS playback, live custom scheduling overlay, offline replacement-arbiter shadow, unfinished continuous ACL coexistence, official API subset and planned I2S synchronization. Documentation audit only; no new tests/build/flash.

## PCM/DMA observation increment,2026-10-28

[Implementation/evidence](i2s_sync_progress.md): PCM timing sidecars and a descriptor-addressed DMA EOF observation ring added, with explicit phase_valid0 and no clock adjustment. Timeline sanitizer tests and full host gate PASS; fresh normal player/I2S target build PASS. Exact PCM-to-DMA association remains unqualified because the IDF write path can abandon partial queued buffers. C3 is not currently visible over USB; no flash or hardware result.

## Offline playout models,2026-10-28

[New models/evidence](i2s_playout_models.md): explicit DMA-generation/write-commit ledger, wrap-safe bracketed clock map, and bounded fixed-point shadow PI added without live callers. Focused ASan/UBSan and normal C3 build PASS. Synthetic30minute drift tests cover0/+50/-50ppm with jitter; this is not measured speaker synchronization. Exact live write-buffer attribution, clock observation integration and active rate tuning remain pending. No flash.

Offline playout model final check: complete receiver host gate PASS, including playout_model and pcm_tracking; normal target build PASS. No additional runtime changes or hardware execution.

## Optional write-buffer observer,2026-10-28

[Implementation/limits](i2s_write_observer.md): default-OFF, hash-pinned build-local I2S copy hooks publish actual buffer/offset/sample events; ISR only records EOF, task replays ownership model. Overflow and unknown writes invalidate attribution. Observer sanitizer tests, full host gate and instrumented target build PASS. Candidate completion is not proven prefetch/DAC phase; no clock control, SDK mutation, hardware execution or flashing.

## Candidate PCM/EOF timing pipeline,2026-10-29

[Task-side integration](i2s_candidate_pipeline.md) preserves presentation metadata through observed driver writes and EOF callbacks, samples bracketed controller/local time at1Hz in opt-in mode, and reports estimated candidate errors. Source metadata/timestamp-wrap sanitizer tests and instrumented target build PASS. GDMA read-start/FIFO/DAC timing is not qualified: phase_valid0, actuatorOFF and no accepted real shadow-control samples. Default observer stays OFF; no flashing.

Candidate timing pipeline final regression: full receiver host gate and observer ASan/UBSan tests PASS; observerON and observerOFF target builds PASS. OFF compile manifest contains original SDK i2s_common.c and no instrumented source. No clock actuation or hardware results.

## Pure C3 I2S rate planner,2026-10-29

[Arithmetic, resolution and limits](i2s_rate_planner.md): independently implemented rational-divider bracketing and arithmetic level averaging, with C3 HAL limits and constant-integer safety gate. Optional READY-state driver-info query/log only; no clock writes. Sweeps, combined quantized-servo simulations and observer tests PASS under sanitizers; host gate and observerON/OFF target builds PASS. Clock actuation remains gated on qualified chronology and real BCLK/LRCK measurements. No flash.

I2S rate follow-up: independent rational-rate averaging checks and a one-hour
slow drift-reversal simulation PASS under ASan/UBSan. Exploratory abrupt
+50/-50 ppm reversal exceeds the shadow controller's 2 ms phase admission:
explicit reacquisition remains required. See [rate planner](i2s_rate_planner.md).
Test/documentation changes only; no flash or clock writes.

Explicit PCM recovery primitive added: producer-serialized discard/park/disable,
then silent DMA preload and new generation on explicit begin. Failure latches
restart refusal. No automatic trigger or clock writes. C3 target build PASS;
hardware recovery behavior NOT tested. See [plan](i2s_sync_implementation_plan.md).

PCM recovery failure injection PASS under ASan/UBSan for 2/3/4 DMA descriptors,
using actual output code and test-only driver/RTOS shims. Observer regression
PASS. Tests cover stop/restart ordering and refusal after injected failures;
real writer concurrency, silent DMA output and restart remain unqualified.
No flashing or clock writes. Run `python3 tools/check_pcm_recovery.py`.

Recovery follow-up: production writer-loop host cases and complete receiver host gate PASS (radio not tested). No production change in this follow-up; next hardware acceptance experiment recorded in the I2S sync plan. C3 not visible, no flash.

## Custom scheduler shadow transactions, 2026-10-29

Added fixed calendar commit/cancellation lifecycle: generation/revision checks,
recomputed insertion, atomic victim transfer and FIFO cancellation receipts.
Focused sanitizer tests PASS with the 10,000 existing insertion invariants.
Offline only: no native dispatch/timer ownership change, RF test or flashing.
See [whole-list shadow](reverse_engineering/arbiter_whole_list_shadow.md).

## Scheduler cancel/retry lifecycle, 2026-10-29

Offline calendar now cancels pending events into deferred FIFO, invalidates old
proposals, retries with fresh identity and permits generation advancement only
when both lists are empty. Focused sanitizer checks PASS for 20,000 mixed
operations plus previous 10,000 insertion invariants; C3 target build PASS.
Native arbiter/timer ownership and 500 us ACL baseline unchanged; no flash.

## Arbiter observation comparator, 2026-10-29

Added pure task-side comparison and offline JSONL replay tool with explicit
incomplete/unsupported/match/mismatch outcomes. Synthetic sanitizer/CLI cases
and target build PASS. No complete native captures yet: current traces lack
ordered before/after insertion snapshots. No live recorder, native mutations,
timer takeover or flash. See whole-list shadow notes for capture requirements.

Scheduler ROM seam recheck: retry can reinsert displaced nodes before insertion
returns. Corrected comparator to require independently observed pre-retry victim
transfer; post-return membership alone is incomplete. Raw retry-field helper
passes 327,680 sanitizer cases and stage-flag CLI regression. Target build PASS.
No native recorder/handover/flash; direct objdump evidence, no REA native result.

Scheduler retry scan added: ROM-derived single deferred-node geometry/field
progression, including non-displacing collisions and raw latest-bound refusal.
Focused ASan/UBSan PASS with 10,000 additional retry invariants; target build
PASS. Offline only; no native callback/timer/ownership change or flashing.

Whole deferred retry-pass model added: identity-preserving ordered retries,
retained failures, one aging step per original event and deferred-work flag.
Focused sanitizer checks, all625fine-phase seven-event chains, complete receiver
host gate and C3 build PASS. Offline only; no software interrupt, callback,
native list/timer takeover or flash. See arbiter timer/cancel notes.

Cancellation dispatch ownership model added: initial-count pass, FIFO pop before
callback handoff, separate in-flight callback receipt and generation/reentrancy
refusals. Focused sanitizer tests and C3 build PASS, including full-queue callbacks
that append next-pass work. No native callbacks/interrupts, takeover or flashing.

Scheduler preparation timing: ROM-derived WAIT/DUE/LATE classifier and calendar
head timer intent added without writes.787,500focused sanitizer cases and C3
build PASS. Late-head software assertion path documented separately from RF.
No native timer/callback/active ownership change or flashing.

Custom scheduler active-event subset added: DUE handoff records active ownership
before start receipt; arbiter removal and programmer retirement are independent.
Unknown publication retains ownership. Focused sanitizer tests and target build
PASS. One live event only, no concurrent insertion/native receipt capture or
hardware scheduling changes; no flash. See arbiter timer/cancel notes.

2026-10-30: default-OFF no-radio native receipt adapter added to existing
non-stream task drain. Focused sanitizer tests and diagnostic ON/normal OFF
builds PASS. All temporary observer/preflight/no-op options restored OFF.
Only a programming-delay byte is added to the opt-in callback record; replay
uses static task scratch, no native mutations/new calls. Live capture not run;
RX/insertion-policy evidence remains incomplete. See arbiter timer/cancel notes.

2026-10-30: RX lifecycle receipt replay adapter added with independent publication,
active-removal and exact queue-pop evidence; tested at all16ring slots including
wrap. Focused ASan/UBSan, full host gate and normal C3 build PASS. RX raw capture
hooks remain pending; booleans do not fill missing fields. No live native RX
comparison, timer handover, controller change or flash. Sony work deferred.

2026-10-30: opt-in RX raw receipt capture now implemented at publication,
active removal and native queue-pop boundaries. Full isolated capture-ON RX
build PASS; normal playback flag remains OFF. Fixed per-event records and static
task replay scratch; no added callback logging/allocation or clock calls, and
existing retirement guards retained. Hardware capture/classification and overhead
remain untested; no native scheduler takeover or flash. See arbiter timer/cancel notes.

2026-10-30 integrated scheduler pass: added transactional serial dispatch step
(late-head deferral, DUE handoff, next timer intent, cancellation indication,
atomic double-late refusal). ASan/UBSan: 24,000 starts/4,000 cancellations across
wrap, synthetic only. Added raw task-side RX receipt logs and actual-C offline
replay with incomplete/duplicate handling. Original ROM confirms timer setter's
rwip_env+4 write is consumed by sleep; timer/SW handler table routes mapped with
fresh relocation hashes. REA provider still rejects original soft-float ROM.
No native takeover, RF change, margin change or flash. See scheduler replacement
plan and arbiter_timer_routing.md for exact limits and remaining hardware gates.

Final integrated pass checks: normal capture-OFF and isolated non-stream RX
capture-ON target builds PASS; full receiver host gate PASS including dispatch
and actual-C log replay regressions; focused ASan/UBSan shadow/dispatch tests
PASS; git diff whitespace check PASS. Direct RX object call-relocation audit
confirms replay/logging confined to task log_report and no allocator calls in
that object (not a transitive ISR/WCET proof). No C3 serial endpoint available;
no runtime test, crash/assert observation, native MATCH or flashing this pass.
Normal ACL setup/tail remain1000HUS each (500us); recorder remains OFF.

2026-10-30 local hardware: user connected C3 v0.4; diagnostic flashed and verified.
Debian is remote over VPN, so Mac CoreBluetooth/Bleak supplied local ACL instead.
Found and corrected recorder workload mismatch (modeled7, actually submitted1):
only non-repeating RX receipt mode now models1. No timing/ownership guards changed.
Native RX raw receipt mask31 and offline actual-C replay MATCH at12.5ms ACL;
one event accepted/retired, fault0, lease restored/released. ACL remained live12s
until requested disconnect and re-advertised. Earlier15ms run also MATCH/25s ACL;
30ms request was rejected and removed from final code. No observed assertion/
watchdog/unexpected reset. Normal and diagnostic builds PASS. Left silent test
firmware installed; serial closed. This is lifecycle evidence, not BIS audio,
custom global dispatch or takeover. Unstarted-no-admission diagnostic disconnect
cleanup remains TODO; no forced release. Details/hashes: arbiter_timer_routing.md.

2026-10-30: reduced combined dispatch step's local frame896->144bytes through
prevalidation/commit, with40,000differential transactions PASS. Both native
receipt adapters now exercise combined step in task-side shadow. Corrected RX
probe repeated MATCH; new combined-step image also native receipt MATCH, clean
restoration,12s Mac ACL and successful re-advertising. Logger/sampler measured
minimum free stack760/840bytes. Diagnostic/normal builds and full host gate PASS.
No global takeover or real BIS payload tested. Silent diagnostic left installed,
serial/ACL closed. Unstarted-disconnect restoration still requires recovered
ownership contract; no guards bypassed. See arbiter_timer_routing.md for hashes.

2026-10-30 user-requested playback restoration: flashed normal capture-OFF
playback image on C3 v0.4, hash verification PASS. Selected broadcast123456,
48kHz/100-byte LC3, single BIS1 channel; +12dB hardware gain, unity PCM scale,
one-frame prebuffer/two DMA buffers. Initial empty acquisition cleaned/retried;
second session reached200decoded frames with0missing/decoder errors and I2S
0drops/underruns/errors in the short startup capture. Playback left running;
serial reader closed. This is short functional playback, not a long-run test.


2026-10-30: stereo presentation startup and opt-in automatic I2S feedback
implemented and flashed on C3v0.4. nRF BASE and installed Mac HAL now advertise
30ms (CoreAudio1440frames/48kHz). Stereo remains twoBIS100B/channel, DAC receives
both channels, +12dB hardware gain/unity PCM. Fresh task-side clock anchors fixed
feedback sample starvation without relaxing guards. Final55s capture:46feedback
windows,7424accepted samples,28successful API updates, fault/errors0;
I2S4821pushed/4810consumed, drops/underruns/writeerrors0, writer free stack1272B,
PCM rails0/0. RX4801decoded/7missing/0decodererrors; missing did not increase
through the final~18s. DMA candidate range11..133us, not calibrated DAC phase.
Commands stayed near zero and quantized to nominal12,288,000Hz: nonzero physical
clock correction and long-term/acoustic synchronization remain unqualified.
Initial empty acquisition retried cleanly. No asserts or unexpected resets in
this bounded capture. Full host gate PASS; focused mocked feedback/failure tests
PASS. Playback left running, serial closed. Custom scheduler/ACL coexistence
unchanged. Details: i2s_presentation_start.md.


2026-10-30 listening regression investigation: the preceding summary's
4801decoded/7missing describes BIS1 ONLY. Full stereo counters in that same
capture are valid4801/3748, lost7/1060. It is NOT a stereo quality pass.
User reports intermittent choppiness. Follow-up capture reproduces predominant
BIS2 loss while I2S has no underruns/errors. nRF consecutive console summaries
advance BIS1/BIS2 equally by500 with no change in USB underflow/gap/CRC counters.
This does not rule out over-air or receiver-side loss. Per-channel admission
late/stale/rejected counters added to task-side progress snapshots. Automatic
live tuning disabled temporarily for an otherwise unchanged stereo comparison;
30ms presentation and timestamped startup retained. Cause/fix pending.


2026-10-30 stereo choppiness correction: CONFIRMED receiver task-side late
admission, not merely presumed radio loss. With auto tuning OFF and12ms SDU
cutoff,29s capture reached valid2397/1948, lost6/455, late0/1343. At16ms,
55s capture reached valid4794/4791, lost13/16, late15/18, rejected0/0;
I2S drops/underruns/writeerrors0, decoder errors0. Some initial losses and sparse
later losses remain, so this is a large regression reduction, not lossless
qualification. No crashes/asserts observed. Per-channel admission telemetry added
to preallocated task progress records; no ISR logging/allocations added.
30ms BASE/Mac delay, stereo DAC, +12dB/unity unchanged. Installed listening
profile: I2S_AUTO_RATE=OFF, PRESENTATION_START=ON, SDU_DELAY_US=16000.
Clock servo implementation retained but active tuning deferred for controlled
listening and elimination of needless quantized no-op divider rewrites.
Playback left running, capture closed. C3 application SHA256:
36cea3aa448d25f8f728183d695be5c573e495ff6829103954b2a24c560607ed
Next: user listening comparison; separate decode/drain scheduling if sparse late
arrivals remain; requalify automatic actuation independently of stereo recovery.


2026-10-30 automatic tuning re-enabled at user's request, recovery deadline16ms
retained, presentation30ms/stereo/+12dB/unity unchanged. Build and flash hash
verification PASS.55s hardware capture:46feedback windows/9408samples,
28successful tuning calls, no feedback faults/driver errors; I2S
4810pushed/4801consumed, drops/underruns/writeerrors0. Stereo valid4794/4795,
lost8/7 (includes startup), admission late0/0, rejected0/0, decoder errors0.
Commands near0ppm quantized to nominal12,288,000Hz; this is not proof of nonzero
physical correction or long-term/acoustic synchronization. Playback left
running, serial closed. Image SHA256:
420a23570b441f10926427972dd27354d98d2c3edc2567f70b7d93e73cf82220.


2026-10-30 redundant I2S divider writes suppressed; user listening result:
"Glitches reduced". Automatic tuning remains ON, recovery16ms/presentation30ms,
stereo/+12dB/unity unchanged. Full receiver host gate and focused mocked policy
regressions PASS; build/flash hash verification PASS.55s live capture:
46feedback windows,9416accepted samples,24real tuning API calls,15rounded-away
requests skipped; command5ppm, actualMCLK12,288,058Hz (about+4.72ppm vs nominal),
errors/fault0. Stereo valid4797/4797, lost5/5 including startup, late0/0,
rejected0/0, decoder errors0. I2S drops/underruns/writeerrors0, writer stack
1272B minimum free. This is real nonzero rate actuation, not acoustic phase
qualification. No crashes/asserts observed; playback remains running, C3 serial
capture closed. Image SHA256:
b3c2b7f609b0259bb03024eda95936d096a0c7b3a2aa51ab44f0d180c05ab836.

Remaining: user hears close but distinct Sony/C3 timing gap with unknown sign;
no blind delay trim made. Measure inter-device acoustic/pin latency separately.
nRF7s console also showed USB underflow79->80; source inserts10ms LC3 silence
on underflow. Sparse receiver losses, real live-divider changes and source
silence insertion are distinct remaining glitch candidates. No sender firmware
or Mac driver edits in this step. Internal SDK HAL used only for arithmetic;
actual actuation still uses the public driver API, documented in
i2s_presentation_start.md. No stock Bluetooth scheduling or controller changes.


2026-10-30 user reports slight audible drift; upstream AirPlay clock source
rechecked at same f8aa8550 commit against our newer actuator. Confirmed upstream
fractional-only single-word updates + per-block two-level dithering +15s slope
centering differ from our public-driver updates/one-second mean PI. C3 field
formulas/source selection agree statically, but safe live bypass of its LL
workaround remains UNKNOWN. Read-only audit/bounded actuator validation next;
see airplay_i2s_sync_review.md. Documentation only; speaker firmware unchanged.


2026-10-30 final fractional-clock/refill image implemented and flashed onC3v0.4.
CONFIRMED: guarded fractional-only one-word writes, existing independent rational
planner/dithering, fast continued-fraction brackets, fixed-point15s drift
centering, read-only source/ownership audit and independent DMA cadence check.
Short critical path verified inIRAM; maximum observed4us. Radio scheduler,
PHY, ISO public API, stereo DAC mapping, +12dB/unity and30ms BASE/Mac delay
unchanged. Recovery16ms retained. Legacy player decodes at most one stereo pair
per radio-drain cycle. Startup requires a consecutive lookahead frame; bounded
4ms refill wait after each complete write prevents eager10ms silence insertion.
Original unbuffered start helper remains7.5ms minimum; buffered helper admits2ms
only after lookahead validation. No per-frame allocation, no new task/ISR work.

Full host gate PASS (includes actual writer late-producer/timeout tests, mono/
right-only stereo, failed/cancelled preload, fixed-point learner and fractional
ownership tests). Normal option-OFF and combined C3 target builds PASS.
Final180s capture: stereo valid17220/17219, lost13/14 including startup,
late3/3, stale0/0, rejected0/0, decoder errors0. I2S17245pushed/17228consumed,
drops/underruns/writeerrors0; clock faults/errors0, center windows10, mean
request+30ppm. Independent15s DMA cadence measurements follow actual correction
changes; reported mean target is NOT driver-reported instantaneous frequency.
Last-minute logged physical residual66..213us (30progress samples), not a
calibrated DAC/acoustic phase. Writer minimum free stack1272B, clock critical
maximum4us, planner wall maximum320us including possible preemption. No asserts,
watchdogs or unexpected resets observed. Speaker left playing, serial closed.
Image SHA25603758c6442540a890e246107c19a3ce78c7fe55e65bcc0d539c994a80bf6f072.

Earlier20ms and one16ms fairness-only startup trials inserted silence and froze
timing; those are FAILs, not clock successes. Root queue/refill handling was
then corrected and tested without relaxing fault guards. User heard both drift
and glitches improve with fractional actuation but subsequently reported
residual drift; final refill-image listening feedback is pending. Remaining:
measured acoustic alignment with Sony, longer stability, sparse packet loss,
source USB underflows and explicit recovery after genuine output chronology
faults. See i2s_fractional_actuator.md for implementation/evidence and limits.


2026-10-30 fixed-offset investigation: user reports no choppiness, but a fixed
Sony/C3 gap absent in an earlier non-synchronized version. Controlled comparison
retained timestamped startup/refill, stereo and30ms BASE while disabling only
AUTO_RATE/FRACTIONAL/RATE_CENTER; user reports "Gap remains". This does not
establish the actuator as the cause. The unframed BN1 synchronization reference
was crosschecked against Bluetooth Core6.3 PartG3.2.2 and local Zephyr ISOAL:
BIG anchor + BIG_Sync_Delay; BAP presentation adds BASE delay. No ISO interval
or BIG synchronization term was removed speculatively.

User requested changing the advertised broadcast delay to40ms to test Sony
compatibility. The abandoned C3-only extra-delay patch was removed and was
never flashed. Shared sender/Mac header changed30000->40000; codec, PHY, USB
queue and other QoS unchanged. C3 continues to follow received BASE with no local
override. Correction remainsOFF for this controlled comparison; restore the
qualified fractional-clock profile after phase comparison. Installation/runtime
confirmation and listening outcome follow. Sony's actual minimum delay remains
UNKNOWN; improved listening at40ms alone is not a measurement of that limit.


2026-10-30 advertised40ms test installed: nRF application-only DFU reports
Device programmed; C3 BASE reports presentation_delay_us=40000 and estimated
BIG_sync_us=7038. Installed Mac HAL reports1920frames/40ms at48kHz, output
buffer36frames/0.75ms unchanged. C3-local delay proposal fully removed and never
flashed. No C3 flash was needed to follow the new BASE; no packet format/codec/
BIS geometry, radio or receiver buffering change in this step. C3 correction
remainsOFF for the30->40ms controlled comparison; timed startup/refill remainON.
The short C3 capture has2799/2799valid,2/2lost including startup, and no I2S
underruns/errors, but sender USB_valid=0 then: silence packets, NOT an audio
quality result. User asked to resume Mac BIS playback and SW1 Sony reassistance
after nRF reset. Relative phase/listening result pending. Sony minimum supported
presentation delay remainsUNKNOWN.


2026-10-30: user reports smaller Sony/C3 gap with advertised40ms; this does not
prove a Sony minimum-delay limit. At user's request re-enabled AUTO_RATE,
I2S_FRACTIONAL and I2S_RATE_CENTER, leaving BASE/Mac delay40000us and recovery
16000us unchanged. No C3-only delay override, no source/codec/buffer or gain
change. Configuration-only rebuild; C3 image again matches qualified refill
image SHA25603758c6442540a890e246107c19a3ce78c7fe55e65bcc0d539c994a80bf6f072.
Build/flash hash verification PASS.90s hardware check: BASE40000, stereo
valid8409/8409, lost7/7 including startup, decoder errors0; I2S drops/underruns/
writeerrors0. Five slow-learning windows, real DMA cadence measurements follow
fractional adjustments, clock errors/fault0; critical maximum4us, writer minimum
free stack1272B. Last correction+36ppm, last physical residual402us during
acquisition (not acoustic phase). Music PCM nonzero on both channels. No asserts,
watchdogs or unexpected resets observed. Playback left running; capture closed.
The learner continues settling after this bounded check. Exact Sony/C3 acoustic
alignment, remaining fixed offset and extended stability remain unqualified.


2026-10-30 speaker-only phase calibration trial: user now identifies C3 as early.
Added example-only C3_SAMPLE_I2S_EXTRA_DELAY_US (default0;0..10000us admission,
requires timestamped I2S startup). Trial value5000 shifts both mono/stereo PCM
presentation tags +10000HUS with controller-wrap handling before submission to
the output component. ISO callbacks/timestamps and BASE remain unchanged. The
clock learner sees the same shifted playback timeline, so it does not undo the
trim. Broadcast/Mac stay40000us, local player target45000us. No sample insertion
or extra allocation; existing480sample frames and fixed rings retained.

CONFIRMED build and flash hash verification PASS;90s live check BASE40000,
player trim5000/local45000, correctionON. Stereo valid8402/8403, lost8/7
including startup, decoder errors0. PCM drops/underruns/writeerrors0, tuning
faults/errors0. Clock center windows5, critical path4us maximum, writer free
stack1272B. PCM depth maximum4 (existing capacity4); larger trims are NOT
qualified by this result. This is an unmeasured listening calibration trial,
not proof of Sony latency or synchronized-rendering compliance. User comparison
pending; leave image playing and serial closed.
Image SHA2567a3f812c189f2aaf6e30c5a8ffe99b44cebe166582e585cafd92155594813031.

## Sender latency probes, 2026-10-31

CONFIRMED: instrumented Mac sender and nRF firmware built and installed; C3 was not flashed. Mac callback-arrival to successful USB write averaged10.10ms for the oldest sample and0.35ms for the newest sample of a10ms frame. Stereo encoding averaged112us. nRF validated-record queue residence averaged3.074ms (0.976..5.004ms) across3001 stereo records during a30-second direct-device tone. No nRF CRC/sequence/queue overflow errors in that run. No BASE/presentation compensation applied; advertised delay remains40ms.

UNKNOWN: complete source-to-synchronization-reference delay. Summing measured stages (~13.2ms) omits USB delivery/parser time and controller scheduling, uses separate aggregate windows and is not an end-to-end measurement. Do not use it to subtract13.2ms from BASE or treat CoreAudio's reported40ms as an additional physical queue. Sender evidence: `/Volumes/Projects/mac-bis-output/evidence/sender-latency.md`. Next establish sequence-correlated controller TX Sync and clock-domain mapping, then measure electrical/tone latency. Active nRF controller is Nordic SDC, so Zephyr split-controller code is comparative evidence only.

Prior C3 configuration rollback: +5ms trim was rejected by listening as too late; trim0 and rate/fractional/center correctionOFF were built/flashed and passed a short35-second check (stereo2799/2800valid,6/5lost including startup, no PCM/I2S errors). Timestamped startup was stillON in that check; a full pre-sync startup comparison remains pending. This sender experiment does not resolve that separate fixed-offset regression.

2026-10-31 requested lower-delay trial prepared: sender BASE40->25ms,
provisional sender allowance15ms, estimated Mac report unchanged40ms. nRF build
and DFU package PASS; Mac rebuild matches installed binary exactly, so no driver
restart. No C3 flash, trim or clock-correction changes. Added native USB-audio
and on-nRF stereo LC3 encoding to `i2s_sync_implementation_plan.md`, starting
with CPU/deadline benchmarking. Trial is not calibrated latency compensation.
Installation currently waits for nRF USB DFU enumeration; after physical RESET
confirmation neither its application nor DFU USB device was visible. Do not
report25ms installed until DFU and runtime BASE verification succeed.

Installation follow-up: nRF DFU subsequently enumerated and flash PASS. C3
confirmed BASE/local25000us, trim0, auto_rate_mode0. First acquisition cleanly
retired without PCM then reacquired; second bounded run reached2582/2580valid,
20/22lost, decoder errors0 and nonzero PCM. PCM/I2S drops, underruns and errors0.
Four initial PCM frames skipped by timed-start guard. BASS peer1/phase8/ready1.
Mac report remains40ms. Listening alignment and longer stability pending; do
not describe the provisional15ms allowance as calibrated sender compensation.
Test tone and serial captures completed. C3 firmware itself was not changed.

## Sync investigation and96kbps receive preparation,2026-10-31

The same two-BIS48k100/BASE25ms stream reproduced a startup admission defect:
mandatory two-frame lookahead skipped5209frames over~52s before a chance start.
First DMA EOF then occurred4977us after the requested target (expected5000us).
This does not establish an acoustic phase or Sony support for25ms.

Implemented single-full-frame startup with the existing stricter7.5ms lead;
consecutive lookahead retains2ms admission. Runtime exposed a separate persistent
10ms silence insertion. Extending initial grace alone did not remove it. Added
compact first-silence diagnostics: target+14194us, DMA blocks2, consumed2,
identifying the *regular*4ms refill cutoff after the first write. Revised bounded
refill grace8ms for the full10ms DMA ring leaves2ms reuse margin. Actual-writer
mock tests admit a6ms producer gap and still time out10ms; preload/enable/stop
failure guards retained. Controller callbacks and clock actuation unchanged.
Final C3 build/flash PASS SHA256
0db0e8f01d0d817651e14abdb536b659752cf110b4c17f19ec85b18c1cb2a77b.
Hardware qualification of final8ms regular refill is pending nRF DFU recovery.
Rate/fractional/center correctionOFF, trim0, presentation-startON.

Receiver-only matched48k120 FL/FR two-BIS admission added, with capacity, timing
and mismatched-size rejection retained. Host gate and focused PCM tests PASS.
Live boot codec120byte test PASS,12frames with left PLC and right bit-exact
reference, worst stereo decode5468us. Live source remains100bytes=80kbps/channel;
96kbps source/USB wire update and RF qualification NOT performed.

See [timing diagnosis and revised discipline](i2s_sync_diagnosis.md). Source40ms
comparison image built with an explicit compiler override; installed Mac driver
held constant to isolate receiver-relative timing. nRF flash not yet performed:
application and DFU USB nodes absent after first reset, physical re-entry asked.
Do not claim the early Sony/C3 offset is fixed: source-side delay is common to
both sinks and25ms rendering support on Sony is UNKNOWN.

2026-10-31 source40ms DFU comparison completed. Runtime confirms40ms and zero
I2S silence insertions/drops/errors in the combined8ms-refill profile; nonzero
stereo test/music PCM verified. First DMA EOF4981us after requested target;
free-running advisory phase grows~30us/s, correctionOFF. User still hears C3
early, so the fixed acoustic offset remains unresolved. Authorized C3-only,
Sony-only and combined short microphone recordings passed sample-continuity
and clipping checks, but Sony was~28dB quieter. Template fitting failed control/
stability checks; no gap or trim claimed. Better acoustic SNR requested.
See `i2s_sync_diagnosis.md`; recordings remain outside repository.

## Global scheduler resume and linked builds,2026-11-13

Added component event registry, transactional calendar bridge (prepare/start,
separate retirement receipts, bounded cancellation dispatch, generation and timer
checks), programmer-observation leases and RX replay integration. Added explicit
privacy-renewal event family after verifying original-ROM IP-table insertion.
Existing full receiver host gate passed; actual normal and receipt-replay-enabled
player firmware builds link. No flashing or native global scheduler activation.
See `reverse_engineering/scheduler_replacement_plan.md` for hashes, resource costs
and unresolved takeover requirements. Normal BIS playback remains separate from
unqualified ACL-coexistence and global-dispatch replacement.

Scheduler continuation: optional task-only installed-route capture and offline
ELF comparison implemented, default OFF. Normal+diagnostic firmware builds and
full host gate pass; no flash or new RF claim. Separate event identities,
programmer retention, raw-prefix decoding and timer-transfer protocol are in
place, but global native producer routing and actual timer/sleep handover are
still incomplete. Native global scheduler has not been replaced at runtime.

2026-11-13 continued scheduler core: added native-style unlink/no-op status and
pending-head timer intent separately from cancellation notification; fixed
callback-time active removal lifetime; added same-cookie cancellation-callback
successor with separate immutable key. Original ROM and archive evidence is in
`reverse_engineering/arbiter_timer_cancel.md`. Host sanitizer tests/full gate and
normal+diagnostic firmware builds PASS. No flash, new RF result or runtime native
global takeover. Remaining: producer adapters/interception, full reentrant native
list semantics, timer/sleep and planner/alarm/slice ownership, then hardware
qualification across event families.

2026-11-13 native producer-adapter increment: stable common-prefix admission now
feeds the transactional bridge; submitted native metadata and effective timing
remain separate. Exact-key start/cancel target selection added, including
callback-only self-reinsertion. Raw callbacks remain data and are never invoked.
Tests cover every component event-family label and decoded mode, malformed/alias
refusal, late-time shift, successor ancestry and callback lifetime. These are
host coverage, not native per-family compatibility evidence. Full receiver host
gate, replay tests and normal/diagnostic IDF builds PASS. No flashing or live
route changes. Native producer binding/writeback/dispatch and timer/sleep
ownership remain incomplete.

2026-11-13 guarded writeback increment: implemented coarse-only normal-RAM
writeback plan/commit with full-prefix, identity, revision, timer-owner epoch and
future-preparation checks, plus owner/revision-gated component removal. Tests
confirm only node+4..7 changes; callbacks, fine time, opaque fields and tail stay
intact. This is a caller-owned RAM primitive, not an installed controller hook;
real native lifetime/serialization and timer handover remain external unresolved
requirements. Full host gate and normal/diagnostic IDF builds PASS. No flash,
live route/table/list/timer change or native scheduler takeover.

2026-11-13 active-admission correction: calendar now evaluates new requests
against current arbiter-active geometry instead of blanket refusal. Active
identity and programmer/callback leases remain retained; preparation stays
serialized and unknown ownership blocks admission. Preserves verified native
higher-priority overlap exceptions without authorizing physical overlap. Focused
ASan/UBSan bridge tests and10000 shadow transaction invariants PASS; normal and
diagnostic firmware builds PASS. Runtime routing remains inactive; no flash.

2026-11-13 active-admission final validation: complete receiver host gate PASS
(radio not tested), including active/proposal regressions, writeback and native
adapter suites. Normal and diagnostic actual IDF builds PASS. Original failed
host expectations and their evidence-based corrections are recorded in the
scheduler replacement plan. No live controller mutation or flashing.

2026-11-13 timer readback increment: added raw timer/sleep-mirror consistency
checks and readback-derived disabled status for handover begin/complete. Does
not read hardware, call native setter or install routes. Strict sanitizer tests,
full receiver host gate and normal/diagnostic IDF builds PASS. Native register
read semantics, snapshot/IRQ quiescence and real handover remain unqualified.
No flashing or live-controller change.

2026-11-13 timer command service: added fresh-time/calendar/epoch validation,
supplied timer-set/read service invocation and post-set readback/revalidation.
Unconfirmed writes latch command+owner uncertainty and block retries. No native
service backend or live binding is supplied. Focused sanitizer tests, full host
gate and normal/diagnostic IDF builds PASS. No flashing, device timer calls or
hardware handover. Native backend, serialization and route takeover remain.

2026-11-13 native timer binding: implemented default-OFF task-only service
binding using existing controller-time reader and verified raw a0/a1 setter
invocation through the SDK linker symbol. Installed setter must match that
symbol; unknown patches refuse. Readback is still a separately supplied,
qualified service; no MMIO reader, handover or route installation is included.
Corrected interior instruction4002f2aa versus ROM entry4002f2a2/public thunk
400014cc. Host gate and enabled C3 compile/disassembly check PASS. No hardware
execution/flash; live timer and global scheduler activation remain unqualified.

2026-11-13 timer operand readback experiment: added independent default-OFF
read-only probe with paired raw observations and I/O fences. No player calls it.
Native binding now refuses to expose a setter unless its supplied current
readback is consistent. Host gate, focused pair sanitizers and enabled target
compilation pass. No hardware read/echo semantics or handover is established.
Native timer and MMIO options restored OFF; no flash/device execution.

2026-11-14 alarm scheduler: recovered independent HS-alarm node/dispatch/clamp
contracts and added fixed-storage alarm core, including callback-held successor
identity. This is separate from the HUS preparation backend. Focused sanitizers,
full host gate and normal/diagnostic actual IDF builds PASS. No native alarm
binding, callback execution, device access or flash. Remaining global takeover
includes HS timer/IRQ/sleep integration as well as the existing HUS gates.

2026-11-14 planner subset: added raw-prefix decode, fixed registry append/removal,
RV32 clock-wrap offset updates and separate conflict callback selection. Archive
set_hack appends without combined conflict processing; planner notification uses
raw tag+20 rather than a node pointer. Full host gate and normal/diagnostic IDF
builds PASS. No native callback, list write, route change or flash. Actual
conflict detection, interval/offset search and live planner integration remain.
