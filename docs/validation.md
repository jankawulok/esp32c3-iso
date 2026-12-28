# Packaging validation

## Tighter C3 BIS/ACL Margins & Adaptive Strided Dual-BIS RX (2026-12-27)

- **Scope**: [`components/c3_cis_re/priv_include/c3_rmt_copy_recovery.h`](../components/c3_cis_re/priv_include/c3_rmt_copy_recovery.h), [`components/c3_cis_re/c3_rmt_copy_recovery.c`](../components/c3_cis_re/c3_rmt_copy_recovery.c), [`components/c3_cis_re/c3_acl_protection.c`](../components/c3_cis_re/c3_acl_protection.c), [`components/c3_cis_re/c3_acl_controller_rx.c`](../components/c3_cis_re/c3_acl_controller_rx.c), [`components/c3_cis_re/c3_acl_controller_noop.c`](../components/c3_cis_re/c3_acl_controller_noop.c), [`components/c3_cis_re/c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`components/c3_cis_re/tests/test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c), [`components/c3_cis_re/tests/test_rmt_copy_recovery.c`](../components/c3_cis_re/tests/test_rmt_copy_recovery.c).
- **Host, Static & Closure Gates** (`examples/bis_player` `-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, `c3_bis_player.bin` `0x9ba90` B / `39%` free, ELF SHA-256 `80d460be40bfbb2469350b9aeded8aa8ba432b0190d64f68a645817937513c11`):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: **PASS** (Clang ASan/UBSan, incl. updated `900/1600 hus` guard boundaries & strided 3-slot Interleaved/Sequential tests; `ISO API 21/21`).
  - `tools/check_ieee802154_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`51/18/69`).
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: **PASS** (`{'app': 0, 'rom': 39}`).
  - `tools/check_scheduler_rt_closure.py` (**21 linked roots**): **PASS** (`direct_code_placement_pass: true`, `86` funcs / `22,950` B, `failures: []`).
  - `tools/check_examples_build.py`: **PASS** (`9/9` ESP32-C3 targets).
- **Live Silicon A/B Receipts** (ESP32-C3 v0.4 `/dev/cu.usbmodem13201` vs. live nRF52840 `Max_PDU = 205U`, `BIG_sync=5934us`, `pres=10000us`, Interleaved `0x01`, `120 B` LC3 + macOS CoreBluetooth BLE NUS console `watch=ON`):
  - **Trial 1 (`3400 hus` Gap #2 holdoff, ELF `8f224dfc...`, 58 s)**: Confirmed `-150 µs` pre-start (`bis_air=1436..1520(1452)hus`, `miss=0/0`, `plate=0`, `ov=0/0`, `acl_ins/acl_ends=458/135=3.39:1`, `presentation_start target=340176 before=340178 after=340179 skip=0`), **but** `3400 hus` Gap #2 holdoff recreated `5` periodic `59`-frame `ch=1/0 rf=0/0` `B1c0` skips (`f=2093, 2152, 2270, 2329, 2506`, `air=2062..2207/3262`).
  - **Final (`4200 hus` Gap #2 holdoff restored, ELF `80d460be...`, 75 s total / `64.5 s` steady-state `watch=ON`)**:
    - Pre-reset 30 s idle: `frames=3001 PLC=0/0 dPLC=0/0`.
    - Launch: `bis_i2s: presentation_start target=337721 before=337724 after=337724 skip=0` (`0 µs` width, `+3 µs`).
    - Steady-state (`t=10.1..74.7 s`, `>6,450` stereo frames, `phy=2/2`, `dle=80/680/251/2120`, `itvl=59 lat=0 to=500`, `reason=531`):
      - `f=3001`: `PLC=2/0 dPLC=0/0 stale=0 future=0 drop=0 err=0 ph=0(-25..90) fw=1867`, `RMT_REC b0=2984/2976/8/0/0/0 b1=2983/2973/10/0/0/2 chain_late=2`.
      - `f=6003`: `PLC=2/0 dPLC=0/0 stale=0 future=0 drop=0 err=0 ph=0(-25..142) fw=4022`, `RMT_REC b0=5984/5974/10/0/0/0 b1=5983/5967/15/0/0/2 chain_late=2`.
      - Disconnect summary (`t=74.7 s`): `acl_ins=874`, `acl_ends=251` (`3.48:1`), `acl_air=735..3461(2283)hus (ov=0/0)`, `bis_air=1438..2157(1454)hus(n=12942)`, `rt=24/48/71us`, `DROP ins=0/0/0/0 hold=0 plate=0(bar=0) cut=0/0 aprio=0(max=32) aclose=0 anondef=0 mcap=291`, `astreak` delta `0` (`28->28`), `fail` delta `0` (`8->8`), `hw_u=0`, `sw_u=0`, `eof_late=0`, `zd=0/0`, `fault=0/0`, `restarts=0`. Only `2` `len=1` PLCs occurred during the initial `itvl=9` connect handshake (`f=824, 828`); **`0` steady-state PLCs** across `>1.5` full crystal-drift phase cycles.

## Deterministic Hardware-Timed I2S Launch & Zero-Phase Convergence (2026-12-26)

- **Scope**: [`components/c3_cis_re/c3_bis_pcm_output.c`](../components/c3_cis_re/c3_bis_pcm_output.c), [`components/c3_cis_re/c3_bis_playout_model.c`](../components/c3_cis_re/c3_bis_playout_model.c), [`components/c3_cis_re/priv_include/c3_bis_playout_model.h`](../components/c3_cis_re/priv_include/c3_bis_playout_model.h), [`components/c3_cis_re/tests/test_playout_model.c`](../components/c3_cis_re/tests/test_playout_model.c).
- **Host, Static & Closure Gates** (`examples/bis_player` `-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, ELF SHA-256 `661686865e393a17dfa6c00a2b4a88496883599f23ef21531c425def89fb0eda`, `c3_bis_player.bin` `0x987f0` B / `40%` free):
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: **PASS** (incl. `phase_servo()` in `test_playout_model.c` and `check_pcm_recovery.py`, `ISO API 21/21`).
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers`: **PASS** (`{'app': 0, 'rom': 39}`).
  - `tools/check_scheduler_rt_closure.py` (**23 roots**: 14 V3 scheduler + 7 RMT/ILV + `presentation_start_alarm_cb` + `sent`): **PASS** (`direct_code_placement_pass: true`, `55` funcs / `11,772` B, `failures: []`).
- **5-Start Repeatability + Soak Launch Receipts** (ESP32-C3 v0.4 `/dev/cu.usbmodem13201` vs. untouched nRF52840 `Max_PDU = 225U`):
  - Run 1: `target=1151581 before=1151584 after=1151585 skip=0` (`+3 µs`, `1 µs` width)
  - Run 2: `target=1091966 before=1091968 after=1091969 skip=0` (`+2 µs`, `1 µs` width)
  - Run 3: `target=1071117 before=1071120 after=1071121 skip=0` (`+3 µs`, `1 µs` width), settled `phase=-1us (-17..88)`
  - Run 4: `target=731235 before=731237 after=731238 skip=0` (`+2 µs`, `1 µs` width), settled `phase=-2us (-4..27)`
  - Run 5: `target=1256426 before=1256428 after=1256429 skip=0` (`+2 µs`, `1 µs` width)
  - Soak : `target=776913 before=776916 after=776917 skip=0` (`+3 µs`, `1 µs` width), settled `phase=0us (-10..65)`
  - Peak-to-peak startup jitter across all 6 consecutive boots: **`1 µs`** (`+2..+3 µs`, `0` outliers, `skip=0`).
- **60 s Steady-State Soak (`Max_PDU = 225U`, `ble_console=1` + `watch=ON`, `phy=2/2`, `dle=80/680/251/2120`, `itvl=59`)**:
  - `f=3000`: `PLC=3/2 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=3710 max_dec=8597 ph=0(-4..60) fw=930`, `RMT_REC b0=2967/2965/2/0/0/0 b1=2966/2964/1/0/0/1 chain_late=2`.
  - `f=6000`: `PLC=3/2 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=4060 max_dec=8597 ph=0(-10..65) fw=1763`, `RMT_REC b0=5959/5955/3/0/0/0 b1=5957/5952/5/0/0/1 chain_late=2`.
  - 5 s `watch=ON` `[I2S] phase=` samples (`f=1108..6000`): `-2, -1, -1, 0, 0, 0, 0, -1, 0, 0, 0, 0 µs` (mean `-0.4 µs`, `hw_u=0`, `sw_u=0`, `fault=0/0`, `astreak` delta `0`, `fail` delta `0`, `dPLC=0/0` across `4,811` steady-state frames).

## Timed I2S Startup Lead Gate Fix (`too_late_for_start` Deadlock) (2026-12-26)

- **Scope**: [`examples/bis_player/main/controller_audio_pair.h`](../examples/bis_player/main/controller_audio_pair.h), [`examples/bis_player/main/controller_stream_audio.c`](../examples/bis_player/main/controller_stream_audio.c), [`components/c3_cis_re/c3_bis_playout_model.c`](../components/c3_cis_re/c3_bis_playout_model.c), [`components/c3_cis_re/priv_include/c3_bis_playout_model.h`](../components/c3_cis_re/priv_include/c3_bis_playout_model.h), [`components/c3_cis_re/c3_bis_pcm_output.c`](../components/c3_cis_re/c3_bis_pcm_output.c), [`tools/tests/controller_audio_pair_test.c`](../tools/tests/controller_audio_pair_test.c), [`components/c3_cis_re/tests/test_pcm_presentation_start.c`](../components/c3_cis_re/tests/test_pcm_presentation_start.c).
- **Change**: Replaced coupled legacy startup lead thresholds (`20000u` pre-decode, `15500u` post-decode, `15000u` single-frame `c3_playout_start_target()`) with `BIS_AUDIO_START_MIN_LEAD_HUS = 14000u` (`7.0 ms`), `BIS_AUDIO_START_MIN_POST_DEC_HUS = 8500u` (`4.25 ms`), and `c3_playout_start_target()` single-frame floor `8000u` (`4.0 ms`), matching `REFILL_GRACE_US = 8000 µs` on the `10 ms` I2S DMA ring.
- **Host & Build Gates**:
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py` (Clang ASan/UBSan, incl. `check_controller_audio_pair.py` and `check_pcm_recovery.py`): **PASS**.
  - `examples/bis_player` (`-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, ELF SHA-256 `4d2567c57f8c6a7d6006406a8cd694adfc568173ea5d82d964254857158db5c6`): built cleanly (`0x98250` B / `41%` free) and flashed to `/dev/cu.usbmodem13201`.
- **Live Silicon Receipts (ESP32-C3 v0.4 ↔ nRF52840)**:
  - Temporary `Max_PDU = 120U` OTA: `BIG_sync=3894us pres=10000us`, `bis_i2s: presentation_start target=778996 before=778998 after=780280 skip=0`, `frames=3001 PLC=0/36 dPLC=0/5 stale=0 future=0 drop=0 err=0 avg_dec=2210 max_dec=6174 ph=1385(1293..1763) fw=591`, `hw_u=0 sw_u=0`, `RMT_REC b0=3003/2979/23/1/0/1 b1=0/0/0/0/0/0 chain_late=0`.
  - Restored `Max_PDU = 225U` baseline (`mac-bis-source.zip` reflashed): `BIG_sync=6414us pres=10000us`, `bis_i2s: presentation_start target=716790 before=716793 after=716851 skip=0`, `frames=3000 PLC=0/0 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=2614 max_dec=4318 ph=109(52..139) fw=606`, `hw_u=0 sw_u=0`, `RMT_REC b0=3001/2999/2/0/0/0 b1=3001/2988/13/0/0/0 chain_late=0`.

## BLE CIS Feasibility Silicon Gates & BIS `Max_PDU == SDU` OTA Audit (2026-12-26)

- **Scope**: Read-only static RE (`esp32c3_rev3_rom.elf` SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`, `libbtdm_app.a` SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`) + temporary `/tmp` two-board RF probes (deleted after run) on ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`) ↔ nRF52840 Dongle (`/dev/cu.usbmodem14101`). Zero production C files modified; documentation added in [`cis_feasibility_audit.md`](reverse_engineering/cis_feasibility_audit.md) and [`bis_max_pdu_spacing_audit.md`](reverse_engineering/bis_max_pdu_spacing_audit.md).
- **CIS Silicon Gates (Track A + H1–H4)**:
  - `FORMAT=2` TX Byte 0 passthrough (`2M PHY`, ch 22, whitening ON, `CRC=1`): `0x00, 0x10, 0x40, 0x50 (0 B & 8 B), 0x20, 0x80, 0xC0, 0xFF→0xF3, 0x02/124 B`; `CS+24[12]=NESN`, `CS+24[13]=SN` (`0x40→0x48`, `0x50→0x58`), `CS+24[14]=LAST_EMPTY` (`0x11, len=0`).
  - `MAXEVTIME=1` (`625 µs`) at `124 B` + `CIE=1` (`0x10`/`0x12`) + `150 µs` turnaround: `FORMAT=2` (`124 B` + `150 µs` reply, `rxcnt=1, rx2=0`; `MAXEVTIME=2` triggered 2nd `124 B` TX at `dt2=701 µs`), `FORMAT=3` (`124 B` RX → `0 B` Null `s0=0x54` at `t_addr=183 µs` AND `84 B` voice `s0=0x14` at `t_end=518 µs`, total `1,070 µs`, `CRC=1, rxcnt=1`).
  - `EM_BLE_CS` `SK`/`IV_ACL` + live `aes_hal` CIS CCM: `RW_AES_OUT=6e7f96b5...` → `r_lld_con_enc_key_load` → `CS[44..59]=248b7f3911e28218fbb3d4f7b5967f6e` (exact NIST MSByte-first), `CS[60..67]=24abdcbabebaafde` (BLE LSByte-first), `IV_CIS=8168e0e0bebaafde`; `C→P` (`MIC=399d2c7a`) and `P→C` (`MIC=b86ea0bf`) matched Python `cryptography.AESCCM` bit-for-bit (`ok=1`); live 160 MHz CCM benchmark: `52.5 µs` @ `120 B`.
- **BIS `Max_PDU = 120U` Temporary OTA & Restored `225U` Receipt (Track B)**:
  - Temporary nRF52840 `BIG_MAX_SDU = BIG_MAX_PDU = 120U` (`bis_spacing = 674 µs`, `BIG_sync = 3894 µs`, `BIS1_sent = BIS2_sent = 8509`) vs. unmodified `examples/bis_player`: `[DIAG] fault=0/0 planned=07 late=0/0 miss_all=0/0`, `[STAT] rx_ev=12439 good=6227/6208 miss=0/4 copy=6213/14/6208`, `[STAT] frames=0 valid=0/0` (I2S timed-start deadlocked by `lead_hus < 20000u`).
  - Restored nRF52840 to `225U` (`mac-bis-source.zip`, `Device programmed.`) and `examples/bis_player` onto ESP32-C3: `BIS standalone ready: frame=120B BIG_sync=6414us pres=10000us trim=0us free_ram=74788B ble_console=1`, `bis_i2s: presentation_start target=1582577 before=1582579 after=1582634 skip=0`.

## Interleaved (`0x01`) + BLE Console ACL Starvation Fix & DLE `80/680` Hardening (2026-12-26)

- **Scope**: [`c3_rt_sched.h`](../components/c3_cis_re/schedulers/rt_flat/include/c3_rt_sched.h), [`c3_rt_sched.c`](../components/c3_cis_re/schedulers/rt_flat/c3_rt_sched.c), [`c3_acl_controller_preflight.c`](../components/c3_cis_re/c3_acl_controller_preflight.c), [`examples/bis_player/main/main.c`](../examples/bis_player/main/main.c), [`examples/auracast_speaker/main/main.c`](../examples/auracast_speaker/main/main.c), [`test_rt_sched_v3.c`](../components/c3_cis_re/tests/test_rt_sched_v3.c).
- **Host, API & ELF static gates**:
  - `tools/check_receiver_host.py`: **PASS** (Clang ASan/UBSan, incl. new `test_early_rearm_gap2_acl_coex()` in `test_rt_sched_v3.c`).
  - `tools/check_iso_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`21/21`).
  - `tools/check_ieee802154_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`51` functional, `18` unsupported, `69` total).
  - Continuous `examples/bis_player` (`-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, `c3_bis_player.bin` `0x98250` B / `41%` free, ELF SHA-256 `788fadade60e9f662b6c51db6473e48bd9d3317b17586d5ec78c3360dfc20871`, temp build removed):
    - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers`: **PASS** (`{'app': 0, 'rom': 39}`).
    - `tools/check_scheduler_rt_closure.py` (**21 roots**: 11 V3 scheduler roots + `c3_rt_sched_standalone_cutoff`, `c3_rt_sched_acl_skip_streak`, `c3_rt_sched_should_wait_gap_acl` + 7 interleaved/RMT ISR roots): **PASS** (`direct_code_placement_pass: true`, `70` funcs / `13,412` B, `failures: []`).
  - `tools/check_examples_build.py`: **PASS** (`9/9` ESP32-C3 targets).
- **Live Silicon A/B Receipts** (ESP32-C3 rev `v0.4` `/dev/cu.usbmodem13201`, MAC `3c:84:27:af:3d:e8`, vs. nRF52840 SoftDevice Interleaved `0x01` `bis_spacing=1198 µs` / `sub_interval=2396 µs` / `10 ms` PD + macOS CoreBluetooth BLE NUS console `watch=ON` + periodic `status` TX):

| Metric | Before (Regression, ~30 s `watch=ON`) | After — Run 1 (`status` every 5 s, 74 s, ELF `c2d534cf...`) | After — Run 2 (`watch=ON (5s)` + `status` every 10 s, 73.4 s, ELF `788fadad...`) |
| --- | --- | --- | --- |
| Negotiated ACL PHY / DLE / Interval | `phy=2/2`, `dle=251/2120/251/2120`, `itvl=59` | **`phy=2/2`, `dle=80/680/251/2120`** (`try=1 rc=0`), `itvl=59` | **`phy=2/2`, `dle=80/680/251/2120`** (`try=1 rc=0`), `itvl=59` |
| Steady-state `PLC_BURST` (`rf=0/0`) | **+8/+2** (`21/11 -> 29/13`, every `9×73.75 ms`) | **`0 / 0`** (`PLC=1/0` flat, `f=3001..9003+`) | **`0 / 0`** (`PLC=4/1` flat, `f=2968..10263`, `>7,300` stereo frames) |
| `astreak` delta (`acl_skip_streak == 8`) | **+658** (`1299 -> 1957`) | **`0`** (`31 -> 31`) | **`0`** (`51 -> 51`) |
| `fail` delta (`stream_poll`) | **+181** (`324 -> 505`) | **`0`** (`9 -> 9`) | **`0`** (`15 -> 15`) |
| `acl_ins / acl_ends` | **`8.91:1`** (`205/23`, `409/46`) | **`4.00:1`** (`983 / 246`) | **`4.04:1`** (`994 / 246`) |
| `node` / `acl_air` / `ov` | `node=3262..7026`, `acl_air=1923..3193`, `ov=0/0` | `node=3260..7688(4812)`, `acl_air=918..3877(1493)`, `ov=0/0` | `node=3260..7688(4812)`, `acl_air=917..3876(1494)`, `ov=0/0` |
| `miss_all` / `fault` / `plate` / `hw_u` / `sw_u` / `restarts` | `6/6` / — | **`0/0` / `0/0` / `0(bar=0)` / `0` / `0` / `0`** | **`0/0` / `0/0` / `0(bar=0)` / `0` / `0` / `0`** |
| BLE discovery (`span6 > 12500` ADV fix) | Slow (`2` scans; `span6=13880 < 15000`) | Slow on reconnect (`span6=13880 < 15000`) | **Instant on 1st scan** (`advov=414`) |

- **Step 3 Decision**: Tail-sliced interleaved batch (`[B2c0, B1c1, ...]`) skipped — Steps 1 & 2 achieved `0` steady-state `rf=0/0` `PLC_BURST` drops and `0` `astreak` delta across >73 s (~110 `9×ConnInterval` periods).
- **Pre-start `-175 µs` (`350 hus`) & `rec_lead=3500` / `gap=4200` Follow-Up (`1f5527e60e313f7903c365bee64397cf854fd4264dcaf7c0c81d3cbd16558ae1`)**:
  - Static & host gates: `audit_scheduler_direct_calls.py` PASS (`app: 0, rom: 39`), 21-root `check_scheduler_rt_closure.py` PASS (`direct_code_placement_pass: true`, `70` funcs, `failures: []`), `check_receiver_host.py` PASS.
  - Live `58 s` `watch=ON` + `status` soak against nRF52840 Interleaved `MaxPDU=225` (`bis_spacing=1094 µs`, `BIG_sync=6414 µs`) with Sony WH-CH730N paired: `bis_air = 1489..2158 (1502) hus` (`751 µs` typical across `11,661` slots, `-72 µs`/slot vs. `-250 µs` baseline), `dle=80/680/251/2120`, `astreak` delta `0` (`67->67`), `fail` delta `0` (`19->19`), `acl_ins/acl_ends = 786/197 = 3.99:1`, `dPLC=0/0` across final `37 s`, `ov=0/0`, `plate=0`, `fault=0/0`, `hw_u=0`.
- **Idle ADV `4-copy` Early-Rearm Horizon Fix (`b5897364cc70abe7b0f94eb8f18f93b0991afd5396d95843031d4391f5a8d93c`)**:
  - Static & host gates: `audit_scheduler_direct_calls.py` PASS (`app: 0, rom: 39`), 21-root `check_scheduler_rt_closure.py` PASS (`failures: []`), `check_receiver_host.py` PASS (`ISO API 21/21`).
  - Live `65 s` dual-UART idle capture (`/dev/cu.usbmodem13201` ESP32-C3 + `/dev/cu.usbmodem14101` nRF52840 `MaxPDU=225` / Sony WH-CH730N paired at `38.75 ms`, no BLE console connected):
    - Before (`1f5527e6...`, idle): `RMT_REC b0 started = 92.6%` (`2779/3002`, `223` unrecovered 1-copy `c0_pair` frames per `30 s`), `3` `adv=1` `PLC_BURST`s in `45 s`.
    - After (`b5897364...`, `0..30 s`): `frames=3000 PLC=0/0 dPLC=0/0 stale=0 future=0 drop=0 err=0`, `RMT_REC b0=3001/2979/22/0/0/0 b1=3000/2969/31/0/0/12` (**`100.0%` 3-copy retention**).
    - After (`b5897364...`, `0..60 s`): `frames=6001 PLC=3/3 dPLC=3/3`, `RMT_REC b0=6003/5956/43/1/3/1 b1=5999/5913/85/1/3/35` (**`100.0%` 3-copy retention**, `130` ambient RF blips recovered silently, **`0` `adv=1`/C3-side drops**). All `3` `PLC_BURST`s (`f=5512, 5516, 5520`, `+40 ms` spacing, `both=1 rf=1/1 late=0/3 acl=0 adv=0 prog=0 plan=3f`) were nRF52840 BIG TX preemptions by Sony's `38.75 ms` (`latency=0`) ACL.
    - BLE discovery (`BleakScanner.find_device_by_name("C3-BIS-Audio")`, `300–400 ms` 1-ch ADV): `found=True` in `2.21 s` on 1st scan.

## Interleaved (`0x01`) 2-BIS Stereo Reception in Flat-RT Receiver (2026-12-25)

- **Scope**: Active flat-RT receiver (`c3_rmt_copy_recovery.{h,c}`, `c3_coex_probe.c`, `c3_acl_protection.c`, `c3_acl_controller_rx.{h,c}`, `c3_acl_controller_noop.c`, `c3_acl_controller_preflight.c`, `c3_sync_probe.c`, `test_rmt_copy_recovery.c`, `test_big_control.c`) supporting interleaved 2-BIS (`[B1c0, B2c0, B1c1, B2c1, B1c2, B2c2]`, `4`-slot `2+2`, and `2`-slot `c0_pair` when `bis_spacing_us >= 950 µs`), plus review edge-case fixes (`c3_rmt_ilv_on_slot_cancel`, `slot 0` late-skip & symmetric `started[0]||started[1]`/`skipped_all` retirement, `last_slot` `early_cancels` suppression, no-defer-first interleaved `c0_pair`, no sequential fallthrough on `!bis2_three_copy`, and `BIGInfo` `sub_us`/`bis_sp_us`/`pack` logging).
- **Verification gates (all PASS)**:
  - `tools/check_receiver_host.py`: **PASS** (Clang ASan/UBSan, incl. interleaved `6`/`4`/`2`-slot protection, 8-path state machine incl. `PREP_LATE` cancel / `BIS1`-all-late+`BIS2`-win / `last_slot` win / all-skipped, 15-entry EM rearm in `test_rmt_copy_recovery.c`, and interleaved `BIG_Control_Offset` in `test_big_control.c`).
  - `tools/check_iso_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`21/21` functional).
  - `tools/check_ieee802154_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`51` functional, `18` unsupported, `69` total).
  - Continuous `examples/bis_player` (`-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, `c3_bis_player.bin` `0x97e50` B / `41%` free, ELF SHA-256 `31da5783847fe2db7a48557293850fa4cf2a10a146740373713604b9c2580648`, temp build removed):
    - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: **PASS** (`{'app': 0, 'rom': 39}`, `unapproved_app_transfers: []`).
    - `tools/check_scheduler_rt_closure.py` (**19 roots**: 7 V3 scheduler roots + `c3_acl_controller_rx_interleaved_{should_run,defer,canceled}`, `c3_acl_controller_rx_{end_after,start}`, `c3_acl_controller_noop_cancel_pending_rmt_copies_for`, and all 6 `c3_rmt_ilv_*` ISR helpers): **PASS** (`direct_code_placement_pass: true`, `87` funcs / `17,848` B, `failures: []`).
  - `tools/check_examples_build.py`: **PASS** (`9/9` ESP32-C3 targets).
- **Live Silicon OTA Receipts (2026-12-26)**:
  - **Transmitter**: nRF52840 Dongle (`mac-bis-output`, SoftDevice `CONFIG_BT_LL_SOFTDEVICE=y`, `CONFIG_ISO_PACKING_INTERLEAVED=y`, `MAC_BIS_PRESENTATION_DELAY_US=10000U`, `48_4_1` 120 B/ch, `MaxPDU=251`, `+8 dBm`): `SOURCE_STATUS USB_valid=1847 CRC_errors=0 BIS1_sent=2506 BIS2_sent=2506 pair_overruns=0`.
  - **Receiver**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, MAC `3c:84:27:af:3d:e8`, `examples/bis_player -DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, ELF SHA-256 `45bcc1dfeb0216c1465040fa089804dccc9b2efb0071b1221cae30a357d05a10`):
    - Lock & timing: locked in `1.30–1.69 s`, `BIS standalone ready: frame=120B BIG_sync=7038us pres=10000us trim=0us free_ram=75300B ble_console=1`, `bis_i2s: presentation_start ... skip=0` (`BIG_sync = 1*1198 + 2*2396 + 1048 = 7038 µs` confirms interleaved `bis_spacing=1198 µs, sub_interval=2396 µs`).
    - 30 s idle stereo summary: `frames=3001 PLC=1/1 dPLC=0/0 stale=0 future=0 drop=0 err=0 avg_dec=3657 max_dec=6119 ph=78(30..149)`, `RMT_REC b0=3003/2993/8/0/1/0 b1=2999/2998/1/0/1/3 chain_late=3` (`plan=3f` full 6-slot interleaved; single `f=189` `b1` 3-slot late-skip recovered cleanly with `fault=0` and `0` PLCs over the following `42 s`).
    - 72.6 s live run + macOS CoreBluetooth ACL connect (`MTU=256`, `phy=2/2`, `itvl=59 lat=0 to=500`) + 6× BLE NUS `status` commands: `frames=7258 valid=7256/7255 plc=2/3 drop=0 i2s_u=0 sw_u=0 hw_u=0 eof=4904..5096(0) zd=0/0`, `rx_ev=14517 good=7257/7256 miss=2/2 copy=14477/31/5`, `DROP ins=0/0/0/0 hold=0 plate=0(bar=0) aprio=0(max=32) aclose=0 anondef=0 ov=0/0 mcap=4`, `rt_max=29/54/105us`, `fault=0/0 restarts=0`.

## BIS RX vs. macOS ACL Connect & BLE Console TX Hardening (2026-12-25)

- **Hardware & image**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, MAC `3c:84:27:af:3d:e8`, controller `[51d9dfd]`, `prog_delay=3`), live nRF52 2-BIS 48 kHz / 10 ms stereo broadcast + macOS CoreBluetooth (`bleak`) BLE NUS console (`examples/bis_player -DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON`, `c3_bis_player.bin` `0x988e0` B / `40%` free, ELF SHA-256 `2a27c54d997294bf570ebe3723188f2190b49a789ffbbd9b995f0475d01eb93a`, build/logs outside Git).
- **Static & ELF audits**:
  - `libbtdm_app.a(lld_con.o:r_lld_con_evt_time_update)`: confirmed `CS[act_id]+32` (`MAXEVTIME`) and `CS[act_id]+30` (`MINEVTIME`) in `625 µs` (`1250 hus`) slots, updated only on conn-param/PHY/DLE changes; `CONFIG_BT_NIMBLE_NVS_PERSIST` confirmed unset in `bis_player`.
  - `tools/check_receiver_host.py`: **PASS** (incl. new `test_acl_coex_guards_maxevt_and_drop_diag()` in `test_rt_sched_v3.c` under Clang ASan/UBSan).
  - `tools/check_iso_api.py`: **PASS** (`21/21`). `tools/check_ieee802154_api.py`: **PASS** (`51/18/69`).
  - `tools/audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: **PASS** (`{'app': 0, 'rom': 39}`).
  - `tools/check_scheduler_rt_closure.py` (7 V3 roots incl. `rt_prog_push_entry`): **PASS** (`direct_code_placement_pass: true`, `33` funcs / `11,082` B, `failures: []`).
- **Live macOS A/B telemetry receipts (same board & nRF52 broadcaster)**:

| Metric | Baseline (Step 1 telemetry) | Trial `fix1` (6-copy defer before 4-copy) | Trial `fix3` (`defer=7` on `itvl=9`, `mcap=1` steady) | Final (`4->6` defer order, `guard=1800`, `defer=5/6/8`, `mcap=2`, `DLE 80/680`) |
| --- | --- | --- | --- | --- |
| Connects succeeded / `reason` | `4/4` (`531`, 0 `520`) | `3/3` (`531`) | `2/4` (`2× 520` on `itvl=9` `420 ms` to; `stop_notify` stall on `mcap=1`) | **`4/4` (`531`, 0 `520`, 0 `BleakError`)** |
| Negotiated steady ACL PHY / DLE | `phy=2/2`, `dle=251/2120/251/2120` | `phy=2/2`, `dle=80/680/251/2120` | `phy=2/2`, `dle=80/680/251/2120` | **`phy=2/2`, `dle=80/680/251/2120`** (`itvl=59 lat=0 to=500`) |
| Steady `acl_air` / overruns (`ov`) | `772..7,098 hus` (`3.55 ms`), `ov=5/670` | `1,609..12,410 hus` (8-skip drift), `ov=0/0` | `776..8,077 hus`, `ov=0/0` | **`699..4,533 hus` (`0.35..2.27 ms`), `ov=0` steady** (`1/172` once on Cycle 2 connect), `mcap=358` |
| `rt_arb_insert` refusals / `hold` / `plate` | `0/0/0/0` / `0` / `0(0)` | `0/0/0/0` / `0` / `0(0)` | `0/0/0/0` / `0` / `0(0)` | **`0/0/0/0` / `0` / `0(0)`**, `aprio=0(max=32)`, `anondef=0` |
| Steady `as` (`diag_acl_streak`) | `0` (`52->52`, 45 s) | `1588` (starved Gap #2) | `0` (`38->38`, 91 s) | **`0` (`73->73`, 65 s / `7,320 B` / `183 pkts` / `33 cmds`)** |
| `RMT_REC` 3-copy retention (`b0`) | `89.9%` (`5,390/5,998`) | `99.1%` | `99.3%` (`68.4 s` `0/0` PLC window) | **`98.6%` (`5,914/5,997`)** (`Cycle 1`: `0` handshake + `0` TX drops, `frames=6001 PLC=2/1`) |
| `hw_u` / `sw_u` / `eof_late` / `fault` | `0 / 0 / 0 / 0` | `0 / 0 / 0 / 0` | `0 / 0 / 0 / 0` | **`0 / 0 / 0 / 0`** (`rt=22/49/101 µs`) |

- **Honest gap note**: During `final_verify` (`180 s`, `18,001` frames, `4` connects + `65 s` sustained TX), single-frame (`len=1`) PLCs still occur on macOS `CONNECT_IND` (`10.77–12.5 ms` `WinSize` holding `6.0–6.6 ms` RX on air), on occasional `itvl=9` handshake collisions (`1` each on Cycles 2/3/4, `0` on Cycle 1), and rarely (`4` ACL-adjacent + `4` ambient 2.4 GHz RF bursts over `65 s`) when `4`-copy Gap-#2 frames leave BIS2 with 1 copy.

## Live Two-Board C3-to-C3 Auracast 2-BIS Stereo `1 kHz` LC3 Audio (`FORMAT=2`, 2026-12-24)

- **Hardware**: Board 2 `/dev/cu.usbmodem13401` (Broadcaster, ESP32-C3 v0.4, MAC `8c:d0:b2:a9:52:34` / BT `8c:d0:b2:a9:52:36`) -> Board 1 `/dev/cu.usbmodem13201` (Receiver `examples/bis_player`, ESP32-C3 v0.4, MAC `3c:84:27:af:3d:e8`), controller `[51d9dfd]`, ESP-IDF `v6.1-dirty`. Both boards left running live after capture.
- **ELFs**:
  - Broadcaster (`tx_bis`, temp `/tmp/c3_bis_ota/tx_bis`, deleted after capture): `33dca7ec6e1f35a57a7d5df41e7f35ca7f1bb366daac9dbf3e57f44014eb898e` (`0x9cbf0` B, `39%` free).
  - Receiver (`examples/bis_player -DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_CIS_RE_FIRST_BROADCAST=OFF -DC3_CIS_RE_BROADCAST_ID=4404034`): `139d4a9871789735ec29bce9988fa0c63035106a2655131d291aa618b29e994a` (`0x94540` B, `42%` free).
- **Fixes verified in `components/c3_cis_re/c3_bis_tx_driver.c`, `c3_acl_controller_rx.c`, `c3_acl_controller_preflight.c` & broadcaster setup**:
  - **Activation order**: `c3_rt_sched_activate()` must precede `ble_gap_ext_adv_start()`; otherwise `g_rt_sched.table[]` is zeroed, `rt_family()` returns `C3_RT_UNKNOWN`, and `r_lld_adv_start_schedule_asap()` hits `BLE assert lld_adv.c 2773`.
  - **Coprime advertising intervals**: `ExtAdv` `63.75 ms` (`itvl=102`) and `PerAdv` `33.75 ms` (`itvl=27`) prevent phase-locking to the `10.0 ms` BIS period (`inj=1` -> `inj=222` in 1-BIS, `inj=149` in 2-BIS @ `1000/3000 µs`, `inj=56` in `15 s` @ `1100/3300 µs`).
  - **2-BIS TX timing + 1-slot ISR-chain deferral (`g_tx_deferred_elt`)**: `1600/4800 µs` left only `1.356 ms` for `PerAdv` (`inj=0, sk=496`); `1000/3000 µs` and `1150/3450 µs` without deferral tripped `ef=0x31` (`g_tx_in_flight == true` because `rwip_prog_delay=3` HS fires `tx_evt_start_cbk` `937.5 µs` early). Adding 1-slot `g_tx_deferred_elt` chaining in `tx_frame_cbk()` with `sub_interval_us = 1100u, bis_spacing_us = 3300u`, `tx_pwr_idx = 8u` (`0 dBm`), and `min_lead_hus`/`late_push`/`deferred_cnt` telemetry gave zero skips, zero late pushes, and zero faults. Wider `1250/3750 µs` (`inj=7`) and `1400/4200 µs` (`inj=0`) starved `PerAdv` `BIGInfo` injection under `RT_BIS_NATIVE_GUARD_HUS=1400` + `RT_BIS_OPP_GUARD_HUS=2600`.
  - **Receiver recovery & 3+3 copy tuning**:
    - `c3_acl_controller_rx.c`: added dynamic `rmt_rec_rx_deadline_us()` (`clamp((11 + expected_wire_bytes()) * 4 + 86, 250, 580)` -> `530 µs` for 100 B, keeping 120 B at `580 µs`), lowered `lead_ok` floor from `440` to `390 HUS` (`195 µs`, `+40 HUS` above native `350 HUS` push floor), and added `c3_acl_controller_rx_get_rmt_rec_stats()` / `c3_acl_controller_rx_get_isr_chain_late()`.
    - `c3_acl_controller_preflight.c`: gated `adv_overlap` 4-slice downgrade on `span6 > 15000 HUS` so `1100/3300 µs` (`span6 = 12900 HUS`) retains full 3+3 copies instead of downgrading BIS 2 to 1 copy.
- **Broadcaster receipts (`13401`, 2-BIS stereo `0x433342`, 48 kHz / 10 ms / 100 B LC3 `1 kHz` sine, `LC3_1KHZ_READY len=100 head=fb 52 b0 22 LC3_1KHZ_DIFF_8_9=0`)**:
  - Initial `1000/3000 µs, pwr=0` (`33dca7ec...`, `20 s`): `ok=12000/12000 sk=0 abrt=0 ef=0 sf=0 inj=149 sk_chm=0 sk_adv=0 sk_off=0`.
  - Tuned `1100/3300 µs, pwr=8` (`bb9ff094d...`, `15.7 s`): `TX_LIVE seq=1503/1503 ev=3002 st=9000 end=8999 sk=0 ok=8999 miss=0 ovr=0 empty=4 abrt=0 ef=0 sf=0 inj=56 sk_chm=0 sk_adv=0 sk_off=0`, `TX_LEAD b0=[1831/870/870] b1=[867/870/869] late=[0/0/0|0/0/0] def=[0/1500/1500|1500/1500/1500]`.
  - *(Intermediate 1-BIS `1600/4800 µs` run `fc7ee76f...`: `ok=6000/6000 sk=0 abrt=0 ef=0 sf=0 inj=222 sk_chm=0 sk_adv=0 sk_off=0`. Earlier `FORMAT=2` 1-BIS `100 B` bench soak `e1395fa2...` with `tx_bis` `inj=1`: `ok=5999/5999 sk=0 abrt=0 ef=0 sf=0`.)*
- **Receiver receipts (`13201`, `bis_player` continuous flat-RT, `41 B` 2-BIS stereo BASE, `hw_u=0 sw_u=0`, `0` restarts, `fault=0`)**:
  - `1000/3000 µs, pwr=0` (`139d4a98...`): locked in `2.1 s`, `150` `PLC_BURST` warnings in `18.4 s` (`8.1/s`).
  - `1100/3300 µs, pwr=8`, `580 µs` deadline / `440 HUS` / 4-slice `adv_overlap`: `b0=1500/1481/0/17/1/18`, `b1=1385/1341/0/41/3/44` (`c2=0` dead — 100% of copy-0 misses skipped copy 1 late; `115` single-copy downgrades on `b1`), `chain_late=1`, `8` `PLC_BURST`s in `15 s` (`0.53/s`).
  - `1100/3300 µs, pwr=8`, `500 µs` deadline / `440 HUS` / 4-slice `adv_overlap`: `b0=1500/1399/91/8/2/8`, `b1=1386/1345/23/18/0/18`, `chain_late=0`, `4` `PLC_BURST`s in `15 s` (`0.27/s`).
  - **`1100/3300 µs, pwr=8`, `530 µs` deadline / `390 HUS` / `span6<=15000` 6-slice**: `b0=1499/1425/54/19/0/15`, `b1=1498/1457/7/33/1/34`, `chain_late=0`, **`1` `PLC_BURST` in first `15 s` (`0.067/s`)** and `3` more in `15..18.5 s` (`2` `ch=0/1 late=0/1`, `1` `ch=1/0 late=0/0`). **Note**: occasional single-frame dropouts are still audible and not yet completely eliminated (remaining asymmetry: `b1` `late=34` vs `b0` `late=15`).

## `BLE_DIAGSTAT bank=0x3f` 3-Bit Waveform Decode & `F25`/`F127` Mode B Test (2026-12-24)

- **Hardware**: Board 2 `/dev/cu.usbmodem13401` (TX ELF `cdc261fcb2060417ba631e67e6a5b38695540ec3fc6acca0fd9788c601e475a4`) -> Board 1 `/dev/cu.usbmodem13201` (RX Run 1 ELF `7d1e214efbc0f468541e84df0fc306ffd772dbc684d24375ed11999e0adba72b`, RX Run 2 ELF `122512feb89851441b13e23d2ea6d9590959cc9e41f7549cb9e325cb76698339`). Temp dir `/tmp/c3_diag3f_decode/` deleted after capture; zero tracked C changes.
- **Calibration (`4096` samples @ `6.666 MHz`, `hi38` = `(v & 0x38) == 0x38`)**:
  - **Run 1 (`7d1e214e...`)**: `IDLE` `hi38=0` `h=[698,193,536,594,306,673,632,464]`; `PAT_00` `hi38=4096` `h=[39,3469,588,0,0,0,0,0]`; `PAT_FF` `hi38=3839` `h=[48,2071,1756,22,54,49,54,42]`; `PAT_0F` `hi38=4077` `h=[946,1885,1242,4,0,0,0,19]`; `PAT_55` `hi38=4096` `h=[35,2326,1735,0,0,0,0,0]`.
  - **Run 2 (`122512fe...`)**: `IDLE` `hi38=0` `h=[502,568,575,642,504,511,474,320]`; `PAT_00` `hi38=4096` `h=[0,0,8,3533,555,0,0,0]`; `PAT_FF` `hi38=4096` `h=[0,0,0,2,2103,1991,0,0]`; `PAT_0F` `hi38=4096` `h=[0,0,86,1591,1817,602,0,0]`; `PAT_55` `hi38=4096` `h=[0,0,25,612,2353,1081,25,0]`.
  - **Finding**: `bits[5:0]` is a 6-bit `±1`-stepping, `mod 64`-wrapping baseband monitor (`0↔7` wraps smoothly; Run 1 → Run 2 shifted `+2` LSBs from `57.1..57.5` to `59.1..60.5`), swinging only `±1..1.5` LSBs at `250 kHz` on `PAT_0F` (`r=0.46`, `27`-sample / `4.05 µs` period).
- **Live NCO `F25` / `F127` Mode B decode**:
  - Run 1 (`m=0..3` `v>=4`, `v<4`, `0..2`, `5..7`): `F25` `no_sfd best=24..27`, `F127` `no_sfd best=19..25` (`spc=3.333`).
  - Run 2 (`m=0..5` `v-1`, `1-v`, `v>=2`, `v==0`, `±dv` with `run>=16`): `TRIG F25 t=6896ms` (`hi38=315/12000`, `h=[2560,1313,1201,1236,800,1164,2140,1586]`), `F25` `no_sfd best=18..23`; `F127` `squelch timeout`.
- **Verdict**: `bank=0x3f` is **CONFIRMED NO-GO** as a clean post-demodulator 2 Mbps RX bitstream tap for `127 B` IEEE 802.15.4 RX.

## `c3_bis_tx_driver` `FORMAT=2` Migration & `BLE_DIAGSTAT bank=0x3f` Two-Board Probe (2026-12-24)

- **Baseline commit**: `73bd200` (`i154: post-review fixes, FORMAT=2 TX, Gate A2, FORMAT=28 closure & NCO 127B MSK proof`).
- **`c3_bis_tx_driver.{h,c}` + `test_bis_tx_driver.c` migrated `FORMAT=28` → `FORMAT=2`**:
  - `cs[0] = 2 | (ant_tx<<7) | (ant_rx<<6)`, `cs[2] = (phy&3) | ((phy&3)<<2)` (`0x0005` for 2M), `cs[13] = 0x0010` (short RX window, auto-terminates without `RFTEST_ABORT`), `RFTESTCNTL = 0`, `C3_BIS_TX_ABORT_MARGIN_US = 400` (watchdog only), `c3_bis_tx_engine_on_end()` updated to `(frame_status, abort_fired, emit_completion)` with `ok = (frame_status != 4u && !abort_fired)`.
  - **Verification gates (6/6 PASS)**: `check_receiver_host.py` PASS; `check_iso_api.py` PASS (`21/21`); `check_ieee802154_api.py` PASS (`51/18/69`); `check_examples_build.py` PASS (`9/9`, `i154_bench_default` `0x645b0` B / `61%` free); `audit_scheduler_direct_calls.py` PASS (`{'app': 2, 'rom': 39}`); `check_scheduler_rt_closure.py` (9 `rt_flat` roots on `c3_rx_diag.elf` `8a9f31a0...`) PASS (`direct_code_placement_pass: true`, `32` funcs / `10,000` B, `failures: []`).
- **Two-board `BLE_DIAGSTAT bank=0x3f` & `GPIO_LC_DIAG0..2` probe** (`/dev/cu.usbmodem13401` TX ELF `07b4adc7b7e8d21d75e61de6b54614bf9023a3bebe0bd8bc917abc60a9b652d6` -> `/dev/cu.usbmodem13201` RX ELF `8a9f31a01c74f364636219b0d48c5a116d7e6586e41f1f90a77d0dec4507acf4`, `4096` samples @ `6.666 MHz`, `98,311` cyc, `fault=0`):
  - `IDLE_REGS`: `r50=0, r58=0, r5c=0 (rw=0xffffffff), r60=0 (rw=0x00000000)`. `LOOP_SANITY rw_rx_on_hi=4096/4096`.
  - `IDLE`: `or=0xbf and=0x80 ones=[2018,1992,1895,3341,4009,65,0,4096] edges=[1848,1365,774,354,54,36,0,0]`.
  - `PAT_00` (`0x00` `-500 kHz` CW, `hdr=0x05`): `or=0xbf and=0xb0 ones=[2173,2573,1111,4013,4096,4096,0,4096] edges=[1133,517,315,50,0,0,0,0]`.
  - `PAT_FF` (`0xFF` `+500 kHz` CW, `hdr=0x04`): `or=0xbf and=0xb8 ones=[1230,785,3500,4096,4096,4096,0,4096] edges=[669,312,214,0,0,0,0,0]`.
  - `PAT_0F` (`0x0F` `250 kHz` sq wave, `hdr=0x01`): `or=0xbf and=0xb8 ones=[1805,2214,1882,4096,4096,4096,0,4096] edges=[727,375,375,0,0,0,0,0]`; `TRACE bit=0` repeating **`27`-sample (`4.05 µs` = `246.9 kHz` ≈ `250 kHz`)** period (`(1,10),(0,2),(1,4),(0,11)`).
  - `PAT_55` (`0x55` `1 MHz` alt `01`, `hdr=0x02`): `or=0xff and=0x80 ones=[2024,1104,745,1080,1079,4061,2989,4096] edges=[595,312,106,5,3,4,3,0]`.
  - `LC_DIAG`: all 8 `(BLE_DIAGCNTL ∈ {0x84848484, 0xbfbfbfbf}, BLE_DIAGCNTL2 ∈ {0, 0x80808080, 0x84848484, 0xbfbfbfbf})` pairs stayed stuck at **`e=[0,0,0], h=[4096,0,4096], r5c=0x00000000`**.

## Alternative Long-Frame (>25 B / 127 B) IEEE 802.15.4 TX Paths & `FORMAT=28` Closure (2026-12-24)

- **Hardware**: Board 2 `/dev/cu.usbmodem13401` (TX, ESP32-C3 v0.4, MAC `8c:d0:b2:a9:52:34`) -> Board 1 `/dev/cu.usbmodem13201` (RX, ESP32-C3 v0.4, MAC `3c:84:27:af:3d:e8`), controller `[51d9dfd]`, ESP-IDF `v6.1-dirty`. Temporary probe apps built in `/tmp/c3_longtx_re/` (deleted after capture); no tracked C files modified.
- **Task 1B — Definitive `FORMAT=28` (`TXTEST`) `act_id=0`, `TXDESC+2[3:0] = 0x00..0x0F` closure** (TX ELF `30a1500d4e81bdd5a0bec3b602f1f65023326acd5ae498699312358f3f06a0ce`, RX ELF `50c1921b37cfbc21bd5ec28100332c217b352a65d56f14cc93e47d35cf1a0e59`, `RFTESTCNTL=0x00000800`, `EM[0x9c00]=0xDEADBEEF...`):
  - **16/16 nibbles emitted hardware DTM patterns** (`5` pulses × `273 µs = 1365 µs`, `cs68=5, d4=5, td0=0x0000, ab=1`): `0x00=PRBS9`, `0x01=0x0F`, `0x02=0x55`, `0x03=PRBS15`, `0x04=0xFF`, `0x05=0x00`, `0x06=0xF0`, `0x07..0x0F=0xAA`. **CONFIRMED NO-GO** for arbitrary EM payloads (`c3_bis_tx_driver.c` must migrate to `FORMAT=2`).
- **Task 1A & Step 1C — `FORMAT=2` + `RFTESTCNTL` (`TXLENGTHSRC` / `INFINITETX` dynamic EM ping-pong)**:
  - Task 1A (`adv_buf=0x2400`, TX `30a1500d...` -> RX `50c1921b...`): `1A_BASE_248` (`rft=0`): `hi0=1137 µs, ab=0`, RX `len=248`; `1A_TXLEN_32`/`255` (`rft=0x4990, TXLENGTH=400`): **`hi0=1745 µs`** (RX `len=32` / `len=255` ending `08090a0b0c0d0e0f`); `1A_INFTX_240` (`rft=0xc0f0, 3 ms abort`): **`hi0=3105 µs`** single gapless pulse.
  - Step 1C (TX `8e56d71f8b1957cb7d022a2f15dc762545d4f8e1fd38287e38ae746f116541d9` -> RX `2ded25f70e248e9febeeec60f60bb1a68ae239ff6c90c2aff7aca381bf06b757`, `TARGET_AA=0x5A3CC3A5`): `1C_LEN511` (`rft=0x49ff, tdlen=255`, embed at `260`): `hi0=2189 µs`, RX `0` hits (EM fetch wraps at `td_len`); `1C_PINGPONG` (`rft=0xc0f0, tdlen=32`, overwritten **`ow_us=512 µs`** post-`RW_TX_ON` rise): `hi0=3106 µs`, RX captured `len=32, rssi=-78, hdr=0x02, st=0x0048, h=d0d1..df, tail=aaaaa5c33c5a0220` — **CONFIRMED dynamic EM re-fetch on Pass 1+** wrapping at `td_len <= 255 B` (enables unbounded / `127 B` hardware GFSK 2M TX).
- **Task 2A/2B — FE NCO Direct MSK Modulation (`0x60006040`/`0x60006050`)**:
  - ELFs: TX `501a88626791b0457b40c9130afe891b817a65cae6871ea6320753d6306152de`, RX Run 1 `95b26c255145c75e740cf8361ba5be6fe8ec63140bebdc73eaddf5b46ed8c596`, RX Run 2 `9d0eaf8e3ef2b27a240165bd1427ce9123242af1170f7ec3cb23f8660f9b7c9d`.
  - `INIT` `reg00=0x0e828040 reg40=0x2003a020 reg50=0x00000000 reg110=0x01000050 reg1e4=0x0000013c cal=0x00`; `TONE_ON` `fine=1 reg40=0x2006c000 reg50=0x00000000 reg110=0x01030e50 reg1e4=0x0000053c`; `RESTORED` bit-for-bit identical (`st=0, fault=0`).
  - **Test 1 (25 B PSDU, 2450 MHz, 80 cyc/bit)**: `T1_13_POS` (`±13 = ±507.8 kHz`, `1 LSB = 39.0625 kHz`, `cyc=158,728` vs exp `158,720`): **`ok=1 psdu=25 cerr=0 lqi=255 rssi=-29..-30 dBm 'HELLO_NCO80215'`**. `T1_13_INEG`: `cerr=0/1, lqi=255`. `T1_13_ATT40`: `cerr=0/1, lqi=255, rssi=-32..-33 dBm`. `T1_26`: `cerr=53..336`. `T1_03`: `len=170, ok=0`.
  - **Test 2 (127 B PSDU, 1,064 B / 8,512 bits / 4,256 µs)**: `T2_13_POS` `cyc=680,968` (exp `680,960`, `+0.001%`), RX `len=247, rssi=-29 dBm`, opening `cerr=0` (`phr=247 (0xF7) ^ 0x88 = 127` due to `k_parity=1` in inline snippet).
  - **Test 3 (`+2.0 MHz` NCO offset, RFPLL fixed at 2450 MHz -> 2452 MHz / BLE ch 23)**: `RX CH23` decoded **6/6 packets** (`T3_51p13_POS` `64/38` & `T3_51m13_NEG` `38/64`), **`cerr=0/1, lqi=255, rssi=-30 dBm 'HELLO_NCO80215'`**.
- **Task 3 — `dactrig` / `0x60033d90` static audit**: `0x60033d90` is written only once across `libphy.a`, `librftest.a`, and `libbtdm_app.a` (`0x000c2040` in `mac_init`); no `<=4 MS/s` divider exposed.

## IEEE 802.15.4 Post-Review Fixes, Gate A2 (`INFINITERX=0`) & Two-Board C3-to-C3 OTA (`FORMAT=2`) (2026-12-24)

- **Hardware**: Board 1 `/dev/cu.usbmodem13201` (ESP32-C3 v0.4, MAC `3c:84:27:af:3d:e8` / BT `3c:84:27:af:3d:ea`, restored to `bis_player` afterward) and Board 2 `/dev/cu.usbmodem13401` (ESP32-C3 v0.4, MAC `8c:d0:b2:a9:52:34` / BT `8c:d0:b2:a9:52:36`), controller `[51d9dfd]`, `phy_version 1235,8bd8c6fc`, ESP-IDF `v6.1-dirty`.
- **Critical bugs fixed (`c3_i154_mac.{h,c}`, `c3_i154_radio.{h,c}`, `c3_i154_api.c`)**:
  - Removed `gptimer_stop(timer)` in `i154_abort_timer_cb()` (fixed broken 2nd+ TX).
  - Switched Mode A RX `RFTESTCNTL` to `0x08000000` (`INFINITERX=0`, fixed 1-packet capture stall).
  - Atomic `uint32_t` CAS RX buffer pool (`c3_i154_mac_rx_alloc/release/in_use_count`), `volatile` + barriers on ISR-shared state, live `c3_i154_radio_set_channel()` re-arm in `RECEIVE`, race-safe `stop_rx_if_running()` with `s_op_stop_req`, callback-safe `rx_when_idle`, and deduplicated `hygiene_clears` accounting.
  - Switched `c3_i154_radio.c` TX from `FORMAT=28` to **`FORMAT=2`** (`C3_I154_FORMAT_CONN_MST = 2`, `enc_len <= 255 B` / `25 B` max PSDU).
- **Gate A Re-Run (`INFINITERX=0`, Board 2, ELF `5e35b136e7ca2ac5cad2dc2481176a8ce4464c3218087274c939bd8bca0009c3`, `0x5fe00` B) — CONFIRMED PASS**:
  - `A1_GOOD_M0` (`CRCInit=0x555555, 0x08000000`): `rxint=37 desc=37 len_gt0=37 crc_err=1 cs74=36 d8=36 rw_aft=0x0010070f rf_aft=0x00000000`.
  - `A2_BAD_M0` (`CRCInit=0x123456, 0x08000000, PERCOUNT_MODE=0`): `rxint=34 desc=34 len_gt0=34 crc_err=34 cs74=0 d8=0` — every logged packet had `d1=0x0048`, `d9 != 0`, and byte-for-byte intact BLE ADV payloads in `EM[d[9]]` (e.g., `bd1f86bc90740201020affc4`, `0e9381af7b5a020af90b162c`).
  - `A2_BAD_M2` (`CRCInit=0x123456, 0x0a000000, PERCOUNT_MODE=2`): `rxint=40 desc=40 len_gt0=40 crc_err=40 cs74=40 d8=40` (`0348866e364102011a17ff4c`, etc.).
  - `RT_RETIRE ok=1 ins=3 push=3 end=3 skip=0 fault=0`.
- **Major silicon discovery — `FORMAT=28` vs `FORMAT=2` (Two-Board OTA, Board 2 TX -> Board 1 RX `4166ba49fcdff9ba97fdc339bb936de8044f76fc2d42ca66775358c7755c231e`, 2M ch 22, `AA=0x71764129`, `WHIT_DSB=1`)**:
  - `FORMAT=28` payload-source probe (TX ELF `1f136ebf9...` and `e391f6ebc...`, `EM[0x9c00] = 0x11..0x30`, `TXPLDSRC=0/1`, `act_id=0/7`): **`FORMAT=28` ALWAYS emitted hardware DTM patterns** (`hdr0=0x00 -> PRBS9`, `0x01 -> 0x0F`, `0x02 -> 0x55`, `0x04 -> 0xFF`, `0x08/0x0F -> 0xAA`), **even with `TXLENGTHSRC=1`** (`0x4820 -> 0xAA`). **Gate C (`INFINITETX=1` EM ping-pong) is NO-GO on `FORMAT=28`**, and `c3_bis_tx_driver.c` (Auracast BIS Broadcaster) must also migrate off `FORMAT=28` to `FORMAT=2`.
  - `FORMAT=2` (`CONN MASTER`) characterization (TX ELF `f3ac92b2242c15eff4b4061445e8f7d599aff7845159abc5b8748bb1239f4ae7` -> RX ELF `05cf899db81468baf105b677fbda30fb250139b23721e14f40ac3d09d17a576b`): transmitted exact EM payload (`1112131415161718...`, `CRC OK`), **auto-ended without `RFTEST_ABORT`** (`375–406 µs` for `32 B`, `1238 µs` for `248 B`), and confirmed header mask `0x02 -> 0x02`, `0x21 -> 0x21`, `0x3D -> 0x31` (clears bits `[3:2]`, passes `[5:4]` and `[1:0]` verbatim).
- **C3-to-C3 Mode A IEEE 802.15.4 OTA (`FORMAT=2 -> FORMAT=29`, ch 20 / `CS+22=22`, `POS_DF`) — CONFIRMED PASS**:
  - `W1_154_RX ok=11 raw=11 drop=0 crc_err=0 decoded=11` out of `12` transmitted frames (`-88..-90 dBm`): `5 B Imm-ACK` (`020001`), `18 B Beacon` (`C3154`), `20 B Data` (`DATA01234`), and `25 B Data` (`HELLO_802154!!`). *(Self-consistent C3↔C3 MSK confirmed; absolute `+df`/`-df` polarity vs. standard IEEE 802.15.4 hardware still awaits an external 802.15.4 radio.)*
- **`examples/i154_bench` (`FORMAT=2`) & RT closure (Board 2, ELF `eb9f310e7ffe2af68248c9549ec9c84dbe18b79b3d5a9ebd94e137ca3de20e4a`, `0x645b0` B)**:
  - `tx[0..3]` (`5/18/20/25 B`): all `ESP_OK`, `done=4 fail=0 ch=20` in `14 ms`, live `set_channel(22)` in `RECEIVE` (`ch=22 state=3`). *(Initial `FORMAT=28` 4-TX check `a15f6325...` with `5/18/20/57 B` also passed `done=4 fail=0 ch=22 state=3` prior to discovering `FORMAT=28` ignores `EM[TXDATAPTR]`.)*
  - `check_scheduler_rt_closure.py` (14 linked roots incl. `i154_*`, `c3_i154_mac_rx_alloc/release`): **PASS** (`direct_code_placement_pass: true`, `60` funcs / `13,474` B, `failures: []`).
  - `audit_scheduler_direct_calls.py`: **PASS** (`{'app': 2, 'rom': 39}`, `unapproved_app_transfers: []`, `rom_ip_0x860_loads: []`).

## BIS Broadcaster Phase 3 Continuous 3-Copy + Ping-Pong Silicon Soak (2026-12-24)

- **Target & build provenance**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, BT MAC `3c:84:27:af:3d:e8`, controller `[51d9dfd]`). Temporary bench built in `/tmp/c3_bis_tx_soak` (deleted after capture), `c3_bis_tx_soak.bin` `0x83500` B (`49%` free), ELF SHA-256 `ce76d754f837afc7206adc906cc34d0702d3b0ee46c477d87e137455424b1128`.
- **Architecture changes verified**: Replaced single-node ISR chaining (which skipped ~50% of subevents due to `c3_rt_sched` earliest-insert lead `1437.5 µs`) with fixed 12-node ping-pong pre-queuing (`g_tx_nodes[2][2][3][9]`, `432` B static DRAM, zero heap) and `sub_interval_us = 1600`, `bis_spacing_us = 4800` (giving `~260–330 µs` abort-to-`PREP_DUE` margin; 2-BIS spans `0..8329 µs < 10000 µs`).
- **On-chip concurrent soak receipts (alongside live NimBLE ExtAdv + PerAdv on `act_id=1`)**:
  - `SOAK_1BIS` (`num_bis=1, nse=3, len=60, 10 ms, 1600/4800 µs, 2000 ms`): `pass=1 staged=201 started=599 ended=599 skipped=0 ok=599 miss=0 ovr=0 abrt=599 flips=199 efault=0 sfault=0`.
  - `SOAK_2BIS` (`num_bis=2, nse=3, len=60, 10 ms, 1600/4800 µs, 2000 ms`): `pass=1 staged=402 started=1196 ended=1196 skipped=0 ok=1196 miss=0 ovr=0 abrt=1196 flips=199 efault=0 sfault=0`.
  - `BIGINFO_HOOK`: `inst=1 cfg=1`, `uninst=1` (in this final run `BIGINFO_STATS inj=0` because `act_id=1` PerAdv did not fire during the soak window; earlier soak runs confirmed live injection alongside BIS TX with `inj=19..20, sk=0/0/0/0`).
  - `RT_RETIRE` (after stopping NimBLE PerAdv + ExtAdv): `ok=1 ins=3112 push=1853 end=1853 skip=0 fault=0 max_us=60/60/79` (`1853 = 599 + 1196 + 58` ExtAdv/PerAdv events, zero skips and zero faults).
- **Pending external radio**: C3-to-C3 over-the-air (OTA) soak awaits a 2nd ESP32-C3 (only `/dev/cu.usbmodem13201` was connected).

## IEEE 802.15.4 Software PHY/MAC, Official API & Silicon Bench Gates A–D (2026-12-24)

- **Target & probe provenance**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, BT MAC `3c:84:27:af:3d:e8`, controller `[51d9dfd]`, `phy_version 1235,8bd8c6fc`, `esp_idf v6.1-dirty`). Temporary bench built in `/tmp/c3_i154_gates` (deleted after capture; `C3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON`, `C3_CIS_RE_RT_SCHED=ON`, `C3_CIS_RE_IEEE802154=ON`, `CONFIG_C3_IEEE802154_ENABLE=y`, `CONFIG_C3_IEEE802154_BENCH_PROBES=y`), Run 1 ELF SHA-256 `0bc6952177daddf9f35ee056f8f753fb14ac2237ae42ac01897cf7d6bfb7e0da` (`0x63f60` B), Run 2 (`rxdesc_check(0)` recheck) ELF SHA-256 `ff33bb2948cb33f50166d5f1b587ef3d2c4fd15592daf9592990a70a0eeaa528` (`0x640d0` B).
- **Gate A — `FORMAT=29` RX descriptor & `act_id` check**:
  - `1M ch37` (`AA=0x8E89BED6`, forced bad `CRCInit=0x123456`, `WHIT_DSB=0`, `INFINITERX=1`, `600/1200 ms`): `rx_hi=7923667/7947793` (`99.7%`), `rxint=1, raw=1, chk0=1, chk7=0, ok=1, crc_err=0, cs74=1, d8=1, fault=0`. Run 1 captured `d1=0x0040, d2=0x0000 (len=0), d3=0x25ce (ch=37, RSSI=-50 dBm), d6=0x0245, d9=0x7805`.
  - **Key finding**: `FORMAT=29` stamps `RXDESC` with **`act_id=0`** (`chk0=1, chk7=0`) even when scheduled on `ACT_ID=7`; updated `c3_i154_radio.c` to call `rxdesc_check(0u)`.
  - `2M ch22` (`AA=0x9B464C50`, `WHIT_DSB=1`, `100 ms` abort): `done=1 abrt=1 st=0 rxint=1 raw=1 rw_aft=0x0010070f rf_aft=0x00000000 fault=0`.
  - *PENDING EXTERNAL RADIO*: `len>0` `CRC_ERR` (`d[1] & 0x0008`) EM payload retention requires an external transmitter sending a non-zero packet with mismatched CRC.
- **Gate B — Real encoded IEEE 802.15.4 TX on ch 20 (`CS+22=22`, `WHIT_DSB=1`, `TXLENGTHSRC=1`, `c3_i154_phy_encode_tx()`)**:
  - `psdu=5` (`enc=88`, ACL `0x9c00`): `bgt=496 done=1 abrt=1 pulses=1 pw=496us cs68=1 d4=1 rw_aft=0x0010070f rf_aft=0x00000000 fault=0`.
  - `psdu=20` (`enc=208`, ACL `0xa000`): `bgt=976 done=1 abrt=1 pulses=1 pw=976us cs68=1 d4=1 rw_aft=0x0010070f rf_aft=0x00000000 fault=0`.
  - `psdu=57` (`enc=504`, ADV `0x2400` via `r_ble_util_buf_adv_tx_alloc(504)`): `bgt=2160 done=1 abrt=1 pulses=1 pw=2160us cs68=1 d4=1 rw_aft=0x0010070f rf_aft=0x00000000 fault=0`.
  - *PENDING EXTERNAL RADIO*: over-the-air `+df` vs `-df` polarity lock, CER, and real 802.15.4 receiver CRC-16 decode require an external 802.15.4 radio or 2nd C3.
- **Gate C — `INFINITETX=1` continuous 500 B ADV TX EM (`0x2c00`, mid-burst overwrite at `600 µs`, abort `2500 µs`)**:
  - `done=1 abrt=1 overwrote=1 pulses=1 pw=2603/2605us rw_aft=0x0010070f rf_aft=0x00000000 fault=0` — single gapless burst survived live mid-burst overwrite of `EM[0x2c00..0x2cf9]`.
  - *PENDING EXTERNAL RADIO*: over-the-air confirmation that hardware dynamically re-fetches overwritten bytes on pass 1+.
- **Gate D — `BLE_DIAGCNTL2 (0x60031058)` + `bank = 0x3f` + `GPIO_LC_DIAG0..2`**:
  - During `FORMAT=29` 2M ch22 RX (`rx_hi=2425/3329`): `diag_or=0xbf diag_and=0x80 tog=0x3f d2_rb=0xbfbfbfbf smp=3329 e=[1138,1130,1088,864,250,218,0,0] lc_diag=[0,0,0] fault=0`.
  - Confirms `BLE_DIAGCNTL2` does not un-gate `GPIO_LC_DIAG0..2`, while `BLE_DIAGSTAT` `bank=0x3f` continues toggling pre-sync on 2M ch22.

## BIS Broadcaster Phase 1 Silicon Gates #1–#5 (`FORMAT=28` timed abort + `BIGInfo` ACAD) (2026-12-24)

- **Target & probe provenance**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, BT MAC `3c:84:27:af:3d:e8`, controller `[51d9dfd]`, `phy_version 1235,8bd8c6fc`, `prog_delay=3`). Standalone bench built in `/tmp/c3_bis_tx_gates` (deleted after capture; `C3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON`, `C3_CIS_RE_RT_SCHED=ON`, `C3_CIS_RE_BIS_BROADCASTER_RF=ON`, `CONFIG_BT_CTRL_MODEM_SLEEP=n`, `CONFIG_ESP_COEX_SW_COEXIST_ENABLE=n`), binary `0x837c0` B (`49%` free), ELF SHA-256 `c8111418233f54e20a0afd4c15c0d6f2a0247b99029a25becce46fab85847899`. Direct scheduler audit PASS (`{'app': 2, 'rom': 39}`, `unapproved_app_transfers: []`, `rom_ip_0x860_loads: []`).
- **Two `c3_rt_sched` fixes uncovered during bring-up**:
  1. `r_sch_prog_push` wrap baseline: under `-Wl,--wrap=r_sch_prog_push`, `r_ip_funcs_p[0x6c8 / 4]` relocates to `__wrap_r_sch_prog_push` (`0x40382ebe`). Added `C3_CIS_RE_SCH_PROG_PUSH_WRAPPED` in `CMakeLists.txt` and pinned `table[0x6c8 / 4] == (uintptr_t)r_sch_prog_push` plus `RT_REAL_PROG_PUSH_ADDR == 0x40001540u` so `stock_prog_push` always invokes the unwrapped ROM entry (`0x40001540u`) without recursion.
  2. `-Og` register-pinned `em_a0` clobber: in `c3_rt_sched_activate()`, GCC kept `register uintptr_t em_a0 __asm__("a0")` live across `rt_v3_baseline()`, clobbering `em_a0` with return value `1` (failing `!(em_a0 & 1u)`). Copied `em_a0` into `const uintptr_t em_base = em_a0;` immediately after `r_emi_get_mem_addr_by_offset`.
- **Gate #1 — Single-shot `FORMAT=28` TX & `RFTEST_ABORT` (`C3_BIS_TX_ABORT_MARGIN_US = 45`, 2M PHY, ch 22, `RW_TX_ON` GPIO2 capture)**:
  - Calibration (`G1A`): `len=16` (`bgt=450 µs`) -> `pw=209 µs` (`exp=208 µs`); `len=100` (`bgt=580 µs`) -> `pw=545 µs` (`exp=544 µs`), both `pulses=1, cs68=1, d4=1, txdone=0, txptr=0x0000`.
  - Sweep (`G1B`, `c3_bis_tx_abort_budget_us(len, 1)`):
    - `len=0` (`bgt=89 µs`): `pass=1, pulses=1, pw=145 µs (exp=144 µs), cs68=1, d4=1, fault=0, prog=0`
    - `len=16` (`bgt=153 µs`): `pass=1, pulses=1, pw=209 µs (exp=208 µs), cs68=1, d4=1, fault=0, prog=0`
    - `len=60` (`bgt=329 µs`): `pass=1, pulses=1, pw=391 µs (exp=384 µs), cs68=1, d4=1, fault=0, prog=0`
    - `len=100` (`bgt=489 µs`): `pass=1, pulses=1, pw=545 µs (exp=544 µs), cs68=1, d4=1, fault=0, prog=0`
    - `len=120` (`bgt=569 µs`): `pass=1, pulses=1, pw=625 µs (exp=624 µs), cs68=1, d4=1, fault=0, prog=0`
  - Confirms `txdone=0`/`txptr=0x0000` on every shot, `rw_aft=0x0010070f` (`WHIT_DSB=0`), `rf_aft=0x00000000`, and `CS[act_id]+68 == 1 && RFTESTTXSTAT (0x600310d4) == 1` is the exact single-shot completion criterion.
- **Gate #2 — Header byte 0 vectors (`0x05`, `0x21`, `0x3D`, 2M PHY, ch 22)**: `3/3` PASS on-chip (`txphce=0x1005/0x1021/0x103d`, `pulses=1`, `pw=209 µs`, `cs68=1`, `d4=1`, `fault=0`). *On-air bits `[7:4]` passthrough awaits a 2nd BLE 5.2+ receiver/sniffer.*
- **Gate #3 — Whitening (`WHIT_DSB=0`) + custom BIS AA (`0x9cbda9ae`) / CRCInit (`0x5a3c01`)**: PASS on-chip (`rw_arm=0x0010070f`, `rw_aft=0x0010070f`, `rf_aft=0x00000000`, `pulses=1`, `pw=209 µs`, `cs68=1`, `d4=1`, `fault=0`). *On-air CRC24 lock verification awaits a 2nd BLE 5.2+ receiver/sniffer.*
- **Gate #4 — Non-zero `act_id = 7` isolation alongside live NimBLE ExtAdv + PerAdv (`act_id=1`)**: `10/10` shots returned `pass=1, end=1, abrt=1, cs68=1, d4=1, fault=0, prog=0`; `CS[0]` and `TXDESC[0]` stayed untouched (`cs0_fmt=1030->1030`, `cs0_cs68=1->1`, `td0_hdr=0x0727->0x0727`), while ExtAdv + PerAdv advanced cleanly (`ends=21->42`, `adv=6->13`, `per_adv=6->11`, `fault=0`). Note: the bench's strict `pulses == 1` software count printed `7/10` because global `RW_TX_ON` also captured concurrent ExtAdv/PerAdv pulses during the 5 ms window (e.g., `S1: pulses=2`, `S6: pulses=5`, `S8: pulses=2`).
- **Gate #5 — Live `BIGInfo` ACAD hook (`IP+0x798`) on stock NimBLE PerAdv (`act_id=1`, `phy=1, b89=1, b90=2, b91=8`)**:
  - `ip798_pre=0x40001b7c -> ip798_now=0x4038af14 -> ip798_post=0x40001b7c` (`install=1, uninstall=1, fault=0`).
  - Across `24` consecutive periodic events (`evt=14..34`): `inj=24, sk_h=0, sk_a=0, sk_o=0`, `td12=0x204b` (`0x2000 + 75`), `td6=0x4025` (`TXAELENGTH=37`), `td2=0x2e27` (`TXADVLEN=46`), idempotent `dur=928` HUS / `cs32=2` slots (zero drift).
  - `c3_biginfo_decode()` on live EM bytes returned `C3_BIGINFO_OK` (`ad=22,2c`, `seed=0x9cbda9ae`, `crc=0x5a3c`, `intv=8`, `bis=1`, `off=218, u=0`, `pcnt=129, 169, 209, 249, 289, 329` — exact `+10`/event). *Over-the-air scanner decode awaits a 2nd BLE 5.2+ receiver/sniffer.*

## CEVA cross-reference silicon probes (`TXLENGTH` cutoff, `PERCOUNT_MODE`, `BLE_DIAGCNTL` sweep) (2026-12-23)

- **Target & probe provenance**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, BT MAC `3c:84:27:af:3d:ea`, controller `[51d9dfd]`, `phy_version 1235,8bd8c6fc`, `prog_delay=3`). Standalone probe built in `/tmp/c3_ceva_probes` (deleted after capture; zero tracked C/Kconfig files modified), ELF SHA-256 `cba808758ef89b8e5a46d41188734e91163f0969ffbeeb6b4362dc833e75da68`.
- **Probe 0 — Idle readbacks**: `DIAGCNTL (0x60031050)` = `0x00000000` (RW mask `0xffffffff`); `DIAGCNTL2 (0x60031058)` = `0x00000000` (RW mask `0xffffffff`); `DIAGSTAT (0x54)` / `DIAGCNTL3 (0x5c)` / `RFTESTTXSTAT (0xd4)` / `RFTESTRXSTAT (0xd8)` = `0x00000000`.
- **Probe 1 — `TXLENGTHSRC=1` `625 µs` cutoff (`FORMAT=28`, 2M PHY, ch 22, 5 ms)**:
  - `TXLENGTH = 0, 32, 60, 100, 110, 115` (`pw = 144, 272, 384, 544, 584, 604 µs`): `pulses=7`, `per=625 µs`, `cs68=7`, `d4=6..7/7`.
  - `TXLENGTH = 118, 120, 122, 125, 130, 150, 200` (`pw = 616, 624, 632, 644, 664, 744, 944 µs`): `pulses=1`, `per=0 µs`, `cs68=1`, `d4=1/1`.
  - Confirms `cs68=1` is a `625 µs` slot-overrun effect (not single-shot mode) and `0x600310d4` (`RFTESTTXSTAT`) mirrors `CS[0]+68`.
- **Probe 2 — `RFTESTCNTL[25:24]` (`PERCOUNT_MODE`) & `0x600310d8` (`RFTESTRXSTAT`) (`FORMAT=29`, ch 37 1M)**:
  - `mode=0` (good packets): ambient `ok=5, crc=2 -> cs74=5, d8=5/5`; forced CRC `ok=0, crc=3 -> cs74=0, d8=0/0`; dummy AA `-> cs74=0, d8=0/0`.
  - `mode=1` (AA/sync misses): ambient `cs74=2738, d8=ab1/ab2`; forced CRC `cs74=2711, d8=a96/a97`; dummy AA `cs74=1374, d8=55d/55e`.
  - `mode=2` (CRC errors): ambient `ok=8, crc=2 -> cs74=2, d8=2/2`; forced CRC `ok=0, crc=5 -> cs74=5, d8=5/5`; dummy AA `-> cs74=0, d8=0/0`.
  - `mode=3` (all RX errors): ambient `cs74=2749, d8=abc/abd`; forced CRC `cs74=2665, d8=a68/a69`; dummy AA `cs74=1374, d8=55d/55e`.
  - Confirms RSL15 `PERCOUNT_MODE[1:0]` semantics and live `0x600310d8` mirroring `CS[0]+74`.
- **Probe 3A — Direct RX GPIO Matrix signals**: Pre-sync `2M ch22` (`2 ms`) showed `DATA_EN(105)=0`, `DATA(106)=0`, `CLK_GPIO(121)=0`, `SYNCFOUND(102)=0` (`RW_RX_ON` high `70%`). Ambient `1M ch37` (`150 ms`, `rxint=4, desc=5, ok=3`) showed `CLK_GPIO(121)=3552` edges (`~11 kHz`) with `DATA_EN=0`, `DATA=0`, `SYNCFOUND=0`.
- **Probe 3B — `BLE_DIAGCNTL` `0x00..0x3F` bank sweep (`BLE_DIAGSTAT[7:0]`)**: `41/64` active banks in both RX & TX (`GPIO_LC_DIAG0..2` stayed `0`). High-rate toggling banks: **`0x3f`** (RX-only, `tog=0x3f`, `e=[320,308,276,254,76,76,0,0]` in `709` samples; static `0x9b` in TX), **`0x04`** (RX & TX binary dividers `tog=0x6f`), **`0x07`** (`tog=0x08`/`0x18`), **`0x08`/`0x34`** (`tog=0x08`), and TX-only **`0x12`** (`tog=0xf0`), **`0x25`** (`tog=0x30`), **`0x35`** (`tog=0x1c`). `0x00..0x03`, `0x15`, `0x28` were static control snapshots.

## `RFTESTCNTL` (`0x600310d0`) silicon verification (2026-12-23)

- **Target & probe provenance**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem13201`, BT MAC `3c:84:27:af:3d:ea`, controller `[51d9dfd]`, `phy_version 1235,8bd8c6fc`, `prog_delay=3`). Standalone probe built in `/tmp/c3_rftestcntl_probe` (deleted after capture; zero tracked C/Kconfig files modified), ELF SHA-256 `1e5b0761001c3837d487a6e28c9a2f72718eb2a4f9962deecd61185e06dc362a`.
- **Task 1A — Readback mask**: `reset=0x00000000`, `rwblecntl=0x0010070f`, all tested fields (`0x1ff`, `0x800`, `0x1000`, `0x2000`, `0x4000`, `0x8000`, `0x08000000`, `0x80000000`) read back verbatim; `write=0xffffffff -> readback=0x8b00f9ff`.
- **Task 1B — `FORMAT=28` `bit 11` (`TXPKTCNTEN`) vs single-shot**: Over 5 ms (`RW_TX_ON` GPIO edge capture, `1 µs` resolution, `err=0`, `txint=0`, `txptr=0x0000`, `txdone=0`, `abrt=1`), both `0x00000800` (`cs68=7`) and `0x00000000` (`cs68=0`) emitted `273 µs` HIGH pulses repeating every `625 µs` until `RFTEST_ABORT`. `bit 11` exclusively gates `CS+68`; `FORMAT=28` with `TXLENGTHSRC=0` does **not** auto-stop.
- **Task 1C — `FORMAT=29` `bit 27` (`RXPKTCNTEN`) vs `bit 31` (`INFINITERX`)** (ch 37, 1M PHY, 200 ms ambient): `0x08000000 -> rxint=16, rxdesc=16, cs74=16`; `0x00000000 -> rxint=16, rxdesc=16, cs74=0`; `0x88000000 -> rxint=1, rxdesc=1, cs74=1`; `0x80000000 -> rxint=1, rxdesc=1, cs74=0`.
- **Task 2A — 9-bit `TXLENGTH` (`TXLENGTHSRC=1`, `INFINITETX=0`)**: Exact `(11 + len) * 4 + 100` µs on 2M PHY (`TXDESC=32 B`): `TXLENGTH=0 -> 144 µs` (`cs68=7`, `625 µs` repeat); baseline `32 B -> 272 µs` (`cs68=7`); `200 -> 945 µs` (`cs68=1`); baseline `255 B -> 1,165 µs` (`cs68=3`); `400` (1652 B ADV TX EM buffer `0x2400`) `-> 1,744 µs` (`cs68=1`); `400` PRBS9 `-> 1,744 µs` (`cs68=1`); `511 -> 2,188 µs` (`cs68=1`).
- **Task 2B — Gapless `INFINITETX=1` (`bit 15`)**: Single uninterrupted `RW_TX_ON` pulse across every variant: `5 ms` abort -> `4,186 µs` (`em240`, `txlen0`, `desc32`, `desc32_b11_0`) / `4,185 µs` (`prbs9`, `nocnt`); `10 ms` abort -> `9,186 µs` (`em240`, exact `+5,000 µs`).
- **Task 2C — Dynamic EM ping-pong re-fetch**: Single-board `DATA_IDX (106)` loopback captured `0` edges during TX; over-the-air verification on a **second ESP32-C3** remains pending.

## BIS Broadcaster RF foundation (`FORMAT=28` + `BIGInfo` ACAD) (2026-12-23)

- **Host & API gates**:
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py`: **PASS** (`Receiver host gate: PASS (radio not tested)`, including new `biginfo_acad`, `bis_tx_driver`, and `C3_RT_PER_ADV`/BIS TX cases in `rt_sched_v3`).
  - `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_iso_api.py --idf /Volumes/Projects/esp-idf-v6.1`: **PASS** (`21/21 functional, 21 definitions; source check only`).
- **ESP32-C3 build matrix & broadcaster-RF audits**:
  - `python3 tools/check_examples_build.py`: **PASS** (`9/9` ESP32-C3 example targets built cleanly: `auracast_speaker_mono`, `auracast_speaker_dual`, `auracast_speaker_sched`, `auracast_speaker_v3`, `auracast_speaker_payload`, `bis_player_v3`, `bis_player_continuous`, `iso_receiver_default`, `iso_receiver_bap`).
  - `examples/bis_player` with `-DC3_BIS_PLAYER_SCHED_V3=ON -DC3_CIS_RE_BIS_BROADCASTER_RF=ON` (temp dir, artifacts outside Git): compiled and linked cleanly (ELF SHA-256 `bad2a6676703bcb46b1fbf51ab001c327d21092fb976c40edabfca93469d4d9e`).
    - `audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: **PASS** (`Direct scheduler transfers {'app': 2, 'rom': 39}`, zero unapproved app transfers).
    - `check_scheduler_rt_closure.py`: all 5 linked V3 scheduler roots (`rt_arb_insert`, `rt_arb_event_start_isr`, `rt_prog_end_isr`, `rt_prog_skip_isr`, `c3_rt_sched_standalone_cutoff`) passed with zero flash placement leaks (`23` ELF functions / `6,822` B; `rom_targets`: `__call_r_rwip_timer_hus_set`, `__call_r_rwip_time_get`, `__call_r_rwip_sw_int_req`). The 3 broadcaster-specific roots (`c3_per_adv_biginfo_stamp`, `c3_bis_tx_engine_on_end`, `c3_bis_tx_engine_on_skip`) were GC'd as absent because `examples/bis_player` does not yet call them.
- **Static RE corrections applied**: Verified against `esp32c3_rev3_rom.elf` (`r_lld_per_adv_ext_pkt_prepare` `0x4002227a..0x400225d0`) and `c3_bis_player.elf` that `ext_hdr_buf` does not store `ExtHdrFlags` (hardware synthesizes it from `TXDESC+6[15:8]`; write ACAD at `env[89] + (chm_upd_ind ? 9 : 0)`) and that `r_ip_funcs_ro[0x798 / 4]` holds jump trampoline `0x40001b7c` (not `0x40022a24`).
- **Pending silicon verification**: Phase 1 Gates #1–#5 and live C3-to-C3 broadcast soak were **not executed** because no ESP32-C3 board was attached (only the Zephyr `"Mac BIS Broadcast"` dongle was connected).

## BIS player — per-burst attribution, `on_foreign_idle` wake & `defer=6` bench (2026-12-23)

- **Bench & image**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem1301`, MAC `3c:84:27:af:3d:e8`), `examples/bis_player` built with `-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON` (`c3_bis_player.bin` `0x97890` B / `41%` free, ELF SHA-256 `48a81e2ed1a9740ab1e9fc7b7bee38bcb71dc9edd738ea05cb22ab9fb891727f`, artifacts outside Git), 4 × 12 s macOS CoreBluetooth `bleak` connects (`2 s` gap).
- **Unit note**: `AIR` and `PLC_BURST air=` values are in half-microseconds (`1 hus = 0.5 µs`): `21,544 hus = 10.77 ms`, `10,284–19,281 hus = 5.14–9.64 ms`.
- **Measured comparison** (same board, same 4 × 12 s bench):

| Metric | `879e633` baseline | Pass 1 (`2M+DLE+thresh=10+defer 1/2→4`) | Pass 2 (`2M+DLE+thresh=10+defer 4→6`) | Attributed baseline (`879e633` + tags) | `on_foreign_idle` + `defer=6` |
| --- | --- | --- | --- | --- | --- |
| Connects succeeded | `4/4` | `3/4` (#4 scan timeout) | `4/4` | `3/4` (#4 scan timeout) | **`4/4`** (`reason=531`) |
| `fault` / `hw_u` / `sw_u` / `eof_late` / `drop` / `restarts` | `0/0 / 0 / 0 / 0 / 0 / 0` | `0/0 / 0 / 0 / 0 / 0 / 0` | `0/0 / 0 / 0 / 0 / 0 / 0` | `0/0 / 0 / 0 / 0 / 0 / 0` | **`0/0 / 0 / 0 / 0 / 0 / 0`** |
| `frames=3000` `PLC` | `4/9` (`13`) | `8/11` (`19`) | `5/9` (`14`) | `5/5` (`10`) | **`5/4` (`9`)** |
| `frames=6000` `PLC` | `7/13` (`20`) | `19/20` (`39`) | `8/13` (`21`) | `9/10` (`19`) | **`8/8` (`16`, `99.73%`)** |
| Handshake `PLC_BURST`s per connect | `2/3/3/5` (`13`) | `14/8/9/—` (`31`) | `6/4/2/3` (`15`) | `2/3/2/2` (`9`) | **`2/2/2/2` (`8`)** |
| `late` / `miss_all` at Connect #3 | — | — | — | `2/1` / `2/0` | **`0/0` / `0/0`** (`1/0` at #4) |
| `rt_max` (`ins/start/end` µs) | `16 / — / —` | `16 / 50 / 67` | `16 / 50 / 94` | `18 / 50 / 94` | **`20 / 50 / 94`** (`17/49/47` on #1) |

- **Pass 1/2 conclusion**: Lowering handshake `acl_defer_max` (`4→1/2`, `6→4`) starved BIS during `itvl=9` (`astreak` `59 → 257`, handshake bursts `13 → 31`). `phy=2/2` was already negotiated by macOS CoreBluetooth without explicit app requests, so Pass 1/2 knobs (`DLE 64/620`, `2M PHY` request, `thresh=10`) were reverted.
- **Root-cause attribution**: All 8 connect-time bursts in the attributed baseline had `rf=0/0`, `late=0/0`, `prog=3..10`, `acl=2..3` (`CONNECT_IND` holding air `10,284–19,281 hus` while declaring `2,658–2,862 hus`, followed by `as=2..6`). Post-connect/idle `both=1` bursts had `rf=1/2`, `late=1/0`, `plan=3f`, `acl=0` (external RF fades/interference).
- **Audits & gates**:
  - `check_scheduler_rt_closure.py` (`rt_prog_end_isr`, `rt_prog_skip_isr`, `c3_acl_controller_noop_notify_radio_idle_isr`, `rt_arb_insert`, `rt_arb_event_start_isr`, `c3_rt_sched_standalone_cutoff`): PASS (`direct_code_placement_pass: true`, `failures: []`, `30` ELF functions / `8,908` B).
  - `audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`: PASS (`Direct scheduler transfers {'app': 0, 'rom': 39}`).
  - `check_examples_build.py`: PASS (`9/9` ESP32-C3 targets built cleanly).
  - `check_receiver_host.py`: PASS (`Receiver host gate: PASS (radio not tested)`, incl. new `test_foreign_idle_callback()`).

## BIS player — BLE connect & hardware I2S/GDMA dropout bench (2026-12-10)

- **Bench & target**: ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem1101`, BT MAC `3c:84:27:af:3d:e8`), `examples/bis_player` built with `-DC3_BIS_PLAYER_CONTINUOUS=ON -DC3_SAMPLE_BLE_CONSOLE=ON` (`c3_bis_player.bin` `0x96ca0` B -> `0x97390` B with `AIR` telemetry, directional guard, and `c0_pair`; artifacts outside Git), nRF52840 2-BIS 48 kHz / 10 ms / 120-byte stereo source (`BIG_sync=7038us`, `pres=30000us`), macOS CoreBluetooth `bleak` central (4 repeated connect/subscribe/log-stress/disconnect cycles).
- **Host gate**: `IDF_PATH=/Volumes/Projects/esp-idf-v6.1 python3 tools/check_receiver_host.py` -> **`Receiver host gate: PASS`** (radio not tested; includes `test_rt_sched_v3` `acl_defer_max` `1..8` bounds and `ADV` + `c0_pair` Gap-#1 directional guard regression tests).
- **Before / after live 4-connect comparison** (logs/captures excluded from Git):

| Metric | Even ACL `itvl=226, lat=0`, `acl_defer_max=4` | Odd ACL `itvl=115, lat=0`, staged `acl_defer_max=4->7` | Trimmed directional guard + `c0_pair` + `itvl=59`, defer `6->8` |
| --- | --- | --- | --- |
| BLE connects / disconnects | `4/4` (`MTU=256`, `reason=531`, 0 `BleakError`) | `4/4` (`MTU=256`, `reason=531`, 0 `BleakError`) | `4/4` (`MTU=256`, `reason=531`, 0 `BleakError`) |
| `hw_u` / `sw_u` / `eof_late` | `0 / 0 / 0` (`eof=3992..6010(0)`) | `0 / 0 / 0` (`eof=3926..6080(0)`) | `0 / 0 / 0` (`eof=3900..6100(0)`) |
| `fault` / `restarts` / `drop` | `0/0 / 0 / 0` | `0/0 / 0 / 0` | `0/0 / 0 / 0` (`wclose=0`, `planned=03` verified) |
| `[I2S]` phase range | `52..2192 us` | `45..2017 us` | `42..2016 us` |
| Total PLCs at ~`60.6 s` (`3` connects) | `PLC=24/17` (`frames=6003`, `dPLC=2/0`) | `PLC=15/12` (`frames=6001`, `dPLC=2/0`) | `PLC=5/9` (`frames=6000`, `dPLC=0/0`, `14` total; `30 s` `PLC=3/7`) |
| `[STAT]` near `~66–68 s` | `valid=6544/6550 plc=27/21` (`frames=6571`) | `valid=6778/6782 plc=21/17` (`frames=6799`) | `valid=6715/6708 plc=6/13` (`frames=6721`) |
| Connected `PLC_BURST`s & `AIR` | `astreak` `+14..+66` / `fail` `+5..+17` (periodic `1130/1412.5 ms` misses) | `astreak` `+8..+28` / `fail` `+4..+9` (`2–4` single-ch `len=1` PLCs per connect) | `0` (#3), `1` (#1), `2` (#2), `7` (#4) — all `len=1`; `bis_air=1625..2151 hus` (typ `~1650`), steady `acl_air=926..5615 hus` vs `NODE_DUR(ACL)=3258..6582 hus`, initial connect `acl_air` up to `10.3–13.1 ms` (`21.5–25.0 ms` node window) |

- **Outcome**: Hardware DMA/I²S starvation (`hw_u=0`, `sw_u=0`, `eof_late=0`, `drop=0`) is ruled out across all connects. Over 60 s across 3 connects, total single-channel PLCs dropped from `24/17` (`41`) -> `15/12` (`27`) -> **`5/9` (`14`)** (~66% reduction vs even `itvl=226`, ~48% vs odd `itvl=115`) with zero faults/underruns/restarts and all bursts reduced to single 10 ms frames (`len=1`). However, **audible dropouts are much less frequent than earlier attempts, yet remain audible and are NOT completely eliminated yet**: initial `itvl=9` connect handshakes hold `10.3–13.1 ms` RX windows and occasional connected BLE-console bursts still hit single `len=1` `PLC_BURST`s.

## V3 flat scheduler — `auracast_speaker` (2026-12-08)

ESP32-C3 rev `v0.4` (`/dev/cu.usbmodem1101`, controller `[51d9dfd]`), nRF5340 open 2-BIS 48 kHz / 10 ms / 120-byte stereo source (`NSE=3`), MAX98357A I2S amp (`WS=1, BCLK=2, DATA=3, GAIN_SLOT=4 LOW +12 dB`), built with `-DC3_AURACAST_SCHED_V3=ON` (`auracast_speaker.bin` `0xb3cb0` B / `30%` free, DRAM `205,765 / 321,296` B = `64.04%`, ELF SHA-256 `a9bce3abdf4df6cefa56ca65a227600bc45e84cb589ac74c3d658c2c08f80dce`).

- **RT IRAM closure (`check_scheduler_rt_closure.py`)**: 16 `rt_*` / `c3_rt_sched_*` roots PASS (`direct_code_placement_pass: true`, `31` ELF functions / `7,314` B, `failures: []`, ROM targets limited to `r_rwip_time_get`, `r_rwip_timer_hus_set`, `r_rwip_sw_int_req`). Also passes with `speaker_rt_begin` / `speaker_rt_end` included (`18` roots, `77` functions / `16,062` B, `failures: []`; `c3_acl_controller_rx_end_*` contains pre-existing ROM libc/64-bit modulo calls).
- **Live 35 s hardware capture (`auracast_v3_acldefer_capture.log`)**:
  - `acl=0` (`0..20.8 s`): `bis_state=2`, `frames_ok=2285`, `plc=3`, `dec_err=0`, `i2s_u=0 d=0`, `fault=0`.
  - iPhone `nRF Connect` connect & SC encryption (`20.79 s`, `itvl=24 lat=0 to=72`, updating to `itvl=228 lat=3 to=500`, `con=4 -> 44`): `frames_ok=2285 -> 3298`, **`1` new PLC** (`plc=3 -> 4`), `i2s_u=0 d=0`, `dec_err=0`, `fault=0`.
  - Steady connected (`25.9s -> 30.9s`, `con=44 -> 59`): `frames_ok=3298 -> 4299`, **`1` new PLC** (`plc=4 -> 5`), `i2s_u=0 d=0`, `dec_err=0`, `fault=0`, `ppm=27`.
  - Bounded 1-event ACL deferral (`acl_skip_streak == 0` in `c3_rt_sched.c`, Apple interval `204..228` slots) reduces ACL blackout collisions; remaining rare single-frame PLCs (~1 / 5 s) occur when a forced consecutive ACL event, `ExtAdv` `AUX`/`4u` overlap, or RF CRC miss hits all copies of a BIS frame.

## V3 flat scheduler — BIS player (2026-12-03)

ESP32-C3 rev v0.4, controller `51d9dfd`, two unencrypted BIS, 10 ms ISO interval, NSE 3, 120-byte frames at 48 kHz. The player discovered the transmitter using stock periodic sync, installed V3 after handoff, decoded stereo LC3 and drove I2S. The final firmware ELF SHA-256 was `899e1394229b1fa479624ab6a1fbafac8d6db6fde3e87ba458a5d55afee04500`.

| 20-second playback measurement | Standalone, before advertising startup reorder | Final build, Mac ACL connected during playback |
| --- | ---: | ---: |
| Radio events | 3,961 | 3,856 |
| Good packets, left / right | 1,968 / 1,958 | 1,924 / 1,927 |
| PCM frames queued / consumed | 2,001 / 2,001 | 1,999 / 1,999 |
| Stereo frames with both channels valid | 1,929 | 1,887 |
| Concealed frames, left / right | 33 / 43 | 76 / 73 |
| Decoder errors / output drops | 0 / 0 | 0 / 0 |
| Maximum insert time | 8 µs | 8 µs |
| Scheduler pushes / ends | 4,066 / 4,066 | 3,980 / 3,980 |

Both capture checks passed with the default 5% worst-channel concealment limit. In the concurrent run the Mac accepted a 285 ms ACL interval. Receiver lease restoration preceded audio shutdown. The player then disconnected the ACL and retired the scheduler with `fault=0`. These are bounded playback and ownership checks. Acoustic latency, long-duration stability and encrypted reception were outside these runs.

The full receiver host gate passed. The V3 insertion and retained-program regression also passed with Clang ASan/UBSan and audit enabled. On the final ELF, the direct IRAM closure check covered 13 arbiter, programmer and finish roots, reaching 54 functions and 7,580 bytes with zero placement failures. The flat scheduler object and retained interval storage occupied 3,006 bytes of static data by symbol size. Indirect controller callbacks are outside the direct closure calculation.

Earlier runs exposed a live BIS owner being replaced before its native pop receipt and a player applying the timed-I2S startup threshold to immediate playback. V3 now holds the pending head during BIS retirement. The player applies the startup lead threshold only to timestamped I2S starts. One subsequent startup stopped at the first rearm and retained ownership. The final build configures advertising before publishing the BIS source, and distinguishes backing validation failure in the task log. Earlier runs also lost the USB endpoint and restarted with the bench untouched. The captures did not establish the cause. The checker rejects captures spanning disconnects or multiple boots.

An earlier **speaker** V3 image advertised successfully, then hit `lld_scan.c:1029` on scan insertion. Disassembly of the pinned image shows the assertion follows a nonzero return from the arbiter insert route. Movable scan windows now shift around retained programs and pending advertising. Final speaker firmware was built. The player acquires periodic sync before takeover, so its successful runs leave the speaker scan-start case open.

## Live ACL + GATT scheduler takeover — 2026-11-24

Final receipt: ESP32-C3 v0.4 (`/dev/cu.usbmodem1101`) live BLE advertising + peripheral ACL + GATT takeover PASS (`pass=1`, `connects=2`, `disconnects=2`, `gatt_reads=31`, `gatt_writes=30`, `param_upd_req=1`, `param_updates=1`, `upd_status=0` (`itvl=9 -> 36`), `adv_inserts=32`, `con_inserts=261`, `removes=295`, `pushes=293`, `starts=293`, `finish_completed=293`, `frame_returns=293`, `slice_completed=18`, `plan_completed=7`, `runtime_passes=586`, `cb_returns=293`, `fault=0`, `pre_retire_idle=1`, `hs_disabled=1`, `hus_disabled=1`, `queue=5/5/0`, `retired=1`, `can_disable=1`, `restored_exact=1`, `owners=1:3/1:3`, `post_idle=1`, `step=9/9`, `rel=1/1`, `stack_hwm=1384`, zero panics/traps/IWDT/resets); Mac `bleak` central PASS (`LIVE_ACL_CENTRAL PASS sessions=2 reads=31 writes=30`); complete receiver host gate (`tools/check_receiver_host.py`) PASS (radio not tested, including 6 positive/negative in-place ACL duration sync tests in `tests/test_sched_engine.c`); all 3 sibling `examples/scheduler_baseline` CMake configurations (`-O2`, `CONFIG_FREERTOS_ISR_STACKSIZE=3072`) built cleanly; strict direct-transfer audit (`audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`) PASS (`Direct scheduler transfers {'app': 1, 'rom': 39}`, 1 approved transfer `push -> 0x40001540 r_sch_prog_push`, `unapproved_app_transfers: []`, `rom_ip_0x860_loads: []`); 39-root RT IRAM closure audit (`check_scheduler_rt_closure.py`) PASS (`direct_code_placement_pass: true`, 276 ELF functions / 83,134 bytes, `failures: []`, `rom_targets` contains only `__call_memset`, `__call_r_emi_get_mem_addr_by_offset`, `__call_r_sdk_config_get_opts`, zero `__call___udivdi3`/`__call___umoddi3`).

Firmware artifacts (outside Git, IDF `fff9895c82d744c7237be8847347bdd1b07c6643` `v6.1-dirty`, controller `[51d9dfd]`, pinned ROM `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`):
- Live ACL (`C3_SAMPLE_SCHED_LIVE_ACL=ON`): ELF `b3c1c527deb1ce8485a00a2e0f443b57e142720e6c8d854dca6fd9959beb7c93`, `.bin` `7775a6979becd7eb148899a3c13b597d8e747d48c63fa9aa2fab10c206b85173` (`0x95560` / 611,680 bytes).
- Live no-radio (`C3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`): ELF `e02a8c5102106a081105ce164ecedee1e4f6b52ed73d0c4c1ec9e96ec1f8f5cb`, `.bin` `a337c73277202982597787b9eeea6084e996fbe7cba6bd41c11317f55fef64ef` (601,744 bytes).
- Installer preflight refusal (`C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON`): ELF `f83268591a89655f7d4f5faeef8e4ac0c80c37735cfac36e1bb11735c0e20b97`, `.bin` `616d31e684ac56644bb6aa9723ba18046772435bb77cdb7f42c84c9b69049b27` (583,840 bytes).


## Live no-radio scheduler takeover — 2026-11-21

Final receipt: ESP32-C3 v0.4 hardware run PASS (`pass=1`, `installed=1`,
`cb_calls=1`, `cb_in_isr=1`, `delta_hs=2`, `engine_alarms=1`, `runtime_passes=1`,
`cb_returns=1`, `starts=0`, `cancels=0`, `fault=0`, `queue=0/0/0`, `retired=1`,
`can_disable=1`, `restored_exact=1`, `owners=1:3/1:3`, `post_idle=1`, `step=9/9`,
`rel=1/1`, `stack_hwm=1440`, zero panics/traps/resets); `build-installer-next`
(`C3_SAMPLE_SCHED_LIVE_NO_RADIO=OFF`) C3 build PASS; complete receiver host gate
(`tools/check_receiver_host.py`) PASS (radio not tested); strict-warning Clang
ASan/UBSan (`-Wall -Wextra -Werror -fsanitize=address,undefined`) suites
(`sched_route_handoff`, `sched_dispatch`, `sched_alarm_entry`,
`sched_init_entry`, `sched_entry_catalog`) PASS; strict direct-transfer audit
(`audit_scheduler_direct_calls.py --require-no-app-transfers --allow-rom-publisher`)
on both ELFs PASS with 1 approved application transfer (`push -> 0x40001540
r_sch_prog_push`), 0 unapproved application transfers, 39 ROM veneer transfers,
`rom_ip_0x860_loads: []`, and verified `r_lld_con_frm_cbk` `lw t1,860(a5)` =
`IP+0x35c` (`r_lld_con_frm_isr` = `0x400010d0`) for statuses 0 and 1; ISR/callback
RT direct placement closure (`check_scheduler_rt_closure.py` across 21
IRAM/callback roots) PASS (`direct_code_placement_pass: true`, 236 ELF
functions / 48222 bytes, 0 failures; task-only `c3_sched_bootstrap_timer_capture`
and `check_installer_live_startup` run cache-on under `vTaskSuspendAll()`;
indirect sites/data residency/ROM internals remain open bounds).

Firmware artifacts (outside Git, IDF `fff9895c82d744c7237be8847347bdd1b07c6643`
`v6.1-dirty`, controller `[51d9dfd]`, pinned ROM
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`):
- Live no-radio (`C3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`): ELF
  `d5f1bdfd4b5078fb37e67b352e474a4fb458b0e75463631f590556a8f4b43d2b`, `.bin`
  `a4ac9350d89497d244d4a612b3fa2eefe27f91990f1f2c437d07a529a4ece3c4` (`0x94920` bytes).
- Refusal build (`C3_SAMPLE_SCHED_LIVE_NO_RADIO=OFF`): ELF
  `3ffb72c41be6cb66e678d7622931fccf651f05fb53b217d07991259761213cb7`, `.bin`
  `3affe0c395b125443217b9cef57f76654d72bc641d0ee4bf875f9ff58b6fa981` (`0x908f0` bytes).

Fixes landed and verified:
- `c3_sched_runtime_native.c`: clear/restore `MSTATUS_MIE` in `entry()` around
  `guard()` / `c3_sched_runtime_native_run()` (IDF `_interrupt_handler` sets
  `MIE=1` before C ISRs); add `disarming` flag in
  `c3_sched_runtime_native_disarm()` around `c3_sched_runtime_pause()`.
- `c3_sched_bootstrap_services.c`: add `IRAM_ATTR` on ESP target
  `c3_sched_bootstrap_services_prepare` (`0x4038225c`).
- `examples/scheduler_baseline/main/main.c`: move `live_after_routes` /
  `live_after_receipt` off the 3584-byte main stack to static DRAM and guard
  refusal-only helpers under `#if !C3_SAMPLE_SCHED_LIVE_NO_RADIO`.

## Frozen route-publication mechanism — 2026-11-16

Final receipt: focused strict-warning Clang ASan/UBSan handoff and INIT/idle
fixtures PASS; full receiver host gate PASS (radio not tested); normal C3 build
and enabled/retained handoff build PASS. The enabled build has no player caller
and was not flashed. Pinned-GCC object inspection of `.text.native_publish`
shows exactly one `R_RISCV_LO12_S r_ip_funcs_p` store relocation (`sw`) between
two `fence rw,rw` instructions. This verifies generated publication code, not
actual exclusion, timing or silicon execution. Own static stack frames reported
by pinned GCC: transaction run16B, native prepare96B, native install16B, native
publish16B; these exclude transitive qualification/bootstrap calls and are not
aggregate stack budgets. Task-only installer code is intentionally FLASH/cache-on.

Retained ELF SHA256: `1f7d891aac1ac6b8ccfbbc10706063ed175fab7fe22444a5fc7b969db53cb717`.
Existing eleven runtime/slice/planner/alarm/init/retry/timer roots still pass
direct code placement (344 reached functions, no placement failures); the audit
reports not fully closed. Installer roots are not ISR-placement roots. Native
provider, callback/data/ROM closure, aggregate stack, exclusion duration and
reset/wake remain unqualified. No native store, activation, trap or chip-revision
query was executed. Temporary builds/configuration/assembly/logs are outside Git;
IDF commit remains `fff9895c82d744c7237be8847347bdd1b07c6643`.

Implemented a full-image handoff transaction and default-OFF native task pointer
publisher. New-table readback precedes explicit frozen activation (timer-owner
completion and entry binding), resolving the bootstrap ordering dependency.
Every post-store failure retains ownership/storage and stops; no rollback or
producer resume. Logical idle staging does not relax existing INIT/runtime owner
checks. Actual lifecycle/activation providers, reset/wake and hardware qualification
remain open; no player caller or flash. See [implementation and limits](reverse_engineering/scheduler_route_handoff.md).


## Full-table route staging and fail-stop integration — 2026-11-15

Final batch receipt: full host gate PASS; focused ASan/UBSan catalog, bundle
and route tests PASS; normal, diagnostic and retained enabled C3 builds PASS.
Enabled build explicitly includes ROUTE_SNAPSHOT and retains capture/build/verify
symbols. Direct closure audit from eleven slice/runtime/planner/alarm/init/retry/
timer roots reaches343 ELF functions with no direct-placement failure; it reports
not fully closed. Indirect/data/ROM/IRQ/timing qualification remains open.
Retained ELF SHA256: `5ba3d110ca9237e9daf0350428cd8c56f1604c024af34ec60d9fc78c81d46100`.
Isolated pinned-GCC `-fstack-usage` reports own static frames: full capture32B,
catalog decode336B, bundle build448B, bundle verify16B. These are individual
frames, not transitive stack budgets. New full-table scratch is2532B only with
ROUTE_SNAPSHOT enabled. An initial enabled compile caught pointer/integer
comparison warnings in capture rechecks; explicit pointer-width casts fixed them
before all final builds. No runtime assert, trap, native read/write or flash was
performed. Artifacts/logs remain under `/private/tmp`, outside Git.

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


2026-10-14, ESP-IDF commit fff9895c82d744c7237be8847347bdd1b07c6643:

- Fresh BIS player project build from the standalone repository: PASS.
- Compile commands resolve controller-extension sources to this repository, not the original investigation component.
- Fourteen host receiver suites: PASS. These do not test the radio.
- Generated firmware/captures are ignored and excluded from the initial commit.
- No hardware flashing performed for packaging; normal BIS2 speaker image remains installed.

Known runtime limitations and diagnostic results are recorded in status.md. A standalone build is not a new interoperability or radio stability qualification.

Delivery observer change: target build and all fourteen host suites PASS. Live single-BIS1 player capture confirmed advancing decoded frames and observation counters; no radio timing or reservation setting changed. Captures remain outside the repository. Advisory snapshots are not ownership/restart receipts.

Asynchronous progress logging: relocated player build and fourteen host suites PASS. Live single-BIS1 run55s, radio/SDU/I2S timing unchanged. Output wait maximum8,741us stayed flat through all reports; previous21,696us was not reproduced. Logs excluded from commit. Two-BIS behavior not tested in this step.

Profile/delivery/run extraction: target player build PASS without compiler warnings; sixteen host suites PASS. Expanded dual-BIS tests cover borrowed payload pointers, common sync/presentation references across controller wrap, matching counters, independent missing views and unchanged outputs on malformed pairs. Profile tests cover matched FL/FR, capacity, subgroup, frame size, presentation delay and unsupported-second-BIS rejection. Native controller run/error-retirement paths are target-build checked, not host or hardware validated. No flash performed.

Packet router/compact acquisition: player target build PASS without compiler warnings; seventeen host suites PASS. New task-side router tests exercise provenance/shape rejection, map filter/publication failure, CSSN acknowledgment, termination latching and fault blocking. Combined native acquisition and metadata bridging are target-build checked only. No flash, live RF, callback/stack or runtime recovery qualification was performed.

Encoded service: player target build PASS without compiler warnings; eighteen host suites PASS. New tests cover selected BIS identity/copy validation, submit backpressure/copying, sequence wrap/gaps, duplicate/stale rejection, unchanged state/output for invalid deliveries and dual loss/recovery across controller wrap. Native official dispatch and worker ownership admission are target-build checked, not live-tested. No flash performed.

Native owner lifecycle: warning-free player target build PASS; eighteen host suites PASS. Added a controlled stop/idle-wait regression requiring the original non-null application context. Native startup/rearm/detach and default20ms wait are target-build checked only, with no flash/live qualification. Failed native completion stays failed even if an application hook returns true.

Stream adapter / encoded-only example, 2026-10-15: fresh `examples/iso_receiver` configuration and target build PASS, linked `c3_native_receiver_stream_run` confirmed in the map; no LC3/ADF dependency. Binary size 0x8eea0 (44% app partition free). Existing player regression target build PASS (0xb84a0, 28% free). Both final builds have no compiler warnings/errors. Eighteen host suites PASS, including pending dual-copy counts before/after wrapped deadline delivery. `git diff --check` PASS. Initial compile/header and wrapper archive-link failures were fixed and rebuilt. The stream adapter itself is target-build checked, not host lifecycle or live RF qualified. No flashing; callback cadence, task stack headroom, cancellation/retained-failure cleanup and continuous reacquisition remain hardware checks.

Codec-independent paired receiver, 2026-10-15: fresh isolated two-BIS encoded example build PASS without compiler warnings/errors; effective native activities8, dual backend/recoveryON, 780/750 windows/deadlines. Compile manifest confirms two application channels, native stream adapter and no LC3/esp_audio_codec sources. Linked image 0x8db00 bytes (45% app partition free). Single encoded example and existing stereo player regression builds PASS; eighteen host suites PASS; diff check PASS. Initial paired build invocation used an incorrect SDK output directory; corrected to explicit build/sdkconfig paths and rebuilt successfully. These are packaging/compile and existing pure-logic checks, not a live paired receiver/lifecycle/stack qualification. No flashing or radio tests performed.

Player stream integration, 2026-10-15: adapterON build with the current experimental two-BIS/three-copy player profile PASS without compiler warnings/errors (image0xb43d0, 30% app partition free); map confirms component stream-run linkage. Final CMake admission guards also build successfully. AdapterOFF original-path regression build PASS (0xb8480, 28% free); local player cache returned toOFF. Single and dual encoded receiver regression builds PASS with the added optional poll hook. Eighteen host suites PASS; diff check PASS. Shared decoder helpers remove ISO re-dispatch from the new playback hooks and retain the original decode/PLC/output logic. No flash/live audio, single-BIS player adapter, restart/stop/cancellation, callback cadence or stack qualification was performed. Build/host success is not evidence of runtime audio equivalence.

Built-in native stream ownership, 2026-10-15: warning-free target builds PASS for single encoded receiver (0x8f080), dual encoded receiver (0x8dbc0), adapterON two-BIS player (0xb4440) and adapterOFF original player (0xb8cb0). Both examples now use the owner's embedded stream configuration; original custom-run mode still builds. Eighteen existing host suites PASS; diff check PASS. Host suites cover the existing pure receiver/queue/service logic, not the new native-owner branch/preflight or advertising-after-detach ordering. No live/error-injection/stack or RF qualification, no flashing. Player cache restored toOFF. Specific terminal stream errors in the encoded example are preserved rather than overwritten by its generic service-failure fallback.

Native-owner host failure injection, 2026-10-15: added a nineteenth host suite compiling production native-owner, stream-configuration and generic lifecycle/service code against the real pinned IDF ISO/NimBLE headers. Sixteen isolated process scenarios cover admission rejection without owner mutation/initialization/scan, ISR rejection, two-session clean run, controlled idle/restart, explicit/default reasons, custom/built-in runs, initialization/prepare/discovery errors, failed/unclean stream receipts, path failure, detach failure, permissive application completion, acquisition disable failure and rearm failure. Host OS services and discovery/stream/retire boundaries are mocked; no controller/radio structures are copied or emulated. Actual radio retirement, RTOS concurrency and RF/timing are not tested. Host RTOS substitute headers are excluded from firmware builds. The shape validator moved into its own small component source so the test executes production validation without linking a radio implementation.

The test also requires callback information initialized by the application initialization hook to be visible at discovery: checking those populated fields before initialize would reject valid existing applications. No new production failure was reproduced by these scenarios; all native failure receipts remain failures. Nineteen suites PASS on the local Mac. This supersedes the earlier native-owner-branch host-coverage limitation only for the mocked lifecycle/admission contracts, not physical controller/advertising/stack behavior.

After the validator extraction, encoded receiver and original player target builds PASS without compiler warnings. Both compile manifests include the production validator and exclude host fixture includes. The configured player remains adapterOFF; no flashing.

Stream adapter host failure injection, 2026-10-15: added suite20, using the production stream adapter, shape validator, encoded queue/sequence/views and source/control stop policy against the actual IDF headers. Native acquisition/profile/router/encoded bridges, worker delivery and radio run/retire services are mocked. Twenty-five isolated scenarios PASS: clean/reuse/budget/duplicate, dual tail drain, cancellation, ownership/worker admission, startup stages, native run/service, route/offer/delivery/pair errors, output failure, cancellation failure, frozen clock timeout, backpressure and rejection liveness. Successful reuse follows a confirmed clean receipt; failures cannot start another stream object. Final callbacks are checked after mocked retirement, and bridge dispatch counts precede playback hooks. These checks do not execute actual public ISO relay callbacks or RF/RTOS concurrency.

Regression initially failed on invalid encoded metadata refreshing liveness. After fixing REJECTED handling, the suite verifies no audio/liveness credit and silence expiry, while valid backpressure retains liveness. All twenty suites PASS. Target builds: single encoded0x8f090, dual encoded0x8dbd0 and adapterON player0xb4450 PASS without compiler warnings. Original player regression and local adapterOFF restoration recorded after completion below. No flashing.

Original player regression PASS without compiler warnings (0xb8cc0); local cache restored to adapterOFF. All four target builds passed. No flashing performed.

## Native relay observations, 2026-10-15

Twenty-one host suites PASS. The new native-relay suite compiles the actual relay,
public parameter validator and BIG callback registry against the pinned SDK
headers. Host task/time/critical-section services are test substitutes, never
firmware ABI definitions. Checks cover callback-visible statistics/ISO metadata,
sequence wrap, duplicate/stale rejection, missing SDUs, later-copy recovery
counts, disabled paths, foreign-task/ISR rejection, unchanged error output,
disconnect visibility and reset after reattachment. It does not simulate RF,
controller ownership, concurrency or paired-channel scheduling.

Target builds PASS: single encoded receiver, dual encoded receiver and original
player (adapterOFF retained). No flashing performed.

## Paired public ISO relay, 2026-10-15

Twenty-two host suites PASS. Added a dual-channel test compiling the actual ISO
relay, public request validator and BIG callback registry against pinned SDK
headers. Its dual-backend option is explicitly enabled for this host case,
independently of the configured player's option. No firmware options are changed.

The test submits a two-channel request via `esp_ble_iso_big_sync`, establishes
connection on the first valid BIS2 frame, and checks both channel callbacks
precede BIG-start notification and receive delivery. Per-channel information
reports the correct BIS identity. Both channels share timestamps across controller
wrap and maintain independent sequence/rejection/recovery counters. A missing
BIS1 SDU does not affect valid BIS2 delivery. Removing either output path leaves
the other channel delivering; reinstalling resumes without resetting sequence
or clock state. BIG termination requests stop but emits no premature completion;
backend disconnect notification completes both channels then BIG exactly once.
Statistics remain readable in disconnect callbacks and become unavailable after
detach; frames after disconnect emit no callbacks.

These are deterministic task-side checks with simulated RTOS/time services, not
RF, baseband, scheduler or concurrency qualification. No production code changed;
no firmware rebuild or flashing was needed for this test/documentation change.


## Coverage guard and encoded example statistics, 2026-10-15

The host gate now includes a source-level official API check: all 21 pinned
functions have exactly one component definition, declaration tokens match the
saved reviewed baseline, functional/unsupported classification matches source
placement, and README names/counts match. Six checker tests cover clean/whitespace
input, missing/duplicate definitions, SDK additions/removals/signature changes,
stale documentation/classification and nested callback parameters/comments.
These checks do not validate public type layouts, preprocessor branches, semantic
implementation coverage or binary ABI compatibility.

CONFIRMED: six checker tests, the real-tree coverage check (8/21 functional) and
all 22 receiver host suites PASS. Single/dual encoded example builds PASS without
compiler warnings. The encoded example now snapshots component statistics from
the owner poll and disconnect callback into a static one-item overwrite queue;
the logger peeks copied records, with no owner-only query from another task.
Per-SDU duplicated application counters were removed. No flashing or live stack,
logging-load, scheduling or RF qualification performed.

## Reusable player startup live check, 2026-10-15

Flashed player source7e4bc52 with `C3_SAMPLE_STREAM_ADAPTER=ON` to the C3 revision0.4
on USB JTAG/serial. Controller51d9dfd; runtime identifies IDFv6.1-dirty (local SDK).
Retained dual-BIS recovery,9ms reservation,12dB amplifier gain/unity PCM,
one-frame prebuffer and two5ms DMA buffers. App SHA256:
`41a9bf13da2152268bae18530c36e59284f77fc8ed36e579571f70cc96d3b56c`.
Esptool verified flash hashes. Initial capture with console control lines inactive
was empty; a normal reset with console DTR asserted yielded a30-second capture.
Serial closed afterward; the adapterON player remains installed/running.

CONFIRMED in this bounded run: initial acquisition timed out (BIG stopped08),
returned a clean stream receipt and automatically reacquired the source. Both
public channel data paths and BIS identity queries succeeded; BIG started and
48kHz stereo decoding progressed. At29.6s: valid2596/2597, lost5/4 (unchanged
from the first successful-stream progress), recovered13/50, decode_errors0.
SDU input/output drops0; PCM drops1 and underruns1 at final progress. No observed
assert/panic/watchdog/reset after startup. These counters do not establish zero
steady-state playback artifacts: one PCM drop occurred during the capture.
Logger minimum observed free stack572bytes. No source interruption or final
active-stream retirement test was performed. Timestamp accuracy, long-run behavior
and tighter reservations remain unqualified. Raw captures stay outside Git.


## BAP compatibility boundary audit, 2026-10-15

SDK source and H4 archive inspected read-only with ar/nm/objdump/readelf.
`audit_bap_boundary.py` reproduces extraction/attributes/call-relocation inventory
for sink, ISO and stream objects using temporary files; generated evidence stays
outside Git. SDK and archive hashes are recorded in the integration audit.
Confirmed receiver dependencies: internal BIG register/sync/terminate and path
setup/remove, rather than the corresponding public esp_ble_iso_* symbols.
A relocatable link probe combining the actual C3 main object and H4 BAP sink object
failed as expected: single-float versus soft-float ABI. No device code executed,
no crashes/asserts, no firmware edits/build/flash. This does not qualify a shim,
prove full call-graph reachability or establish hardware incompatibility.

## BAP path compile probe and SDR evidence, 2026-10-16

`check_bap_layout.py --idf <pinned SDK>` PASS: real C3 compiler/header layout
assertions agree with recovered H4 codec/path accesses and public constants.
The probe preserves the manifest's toolchain response file, uses temporary output,
and is not part of firmware sources. No opaque BAP layout or runtime qualified.

Read-only nm/objdump of local C3 librftest adctrig corroborates external SDR
capture-control/SRAM-owner addresses; link-map comparison confirms capture SRAM
would overlap the player's live data. External SDR code was not executed.
No device interaction, new asserts/crashes, RF/PHY changes or firmware flashing.

## Source-level BAP mask/path helpers, 2026-10-16

CONFIRMED: all 23 receiver host suites plus six API-checker tests PASS. New helper
checks cover BAP/ISO mask conversion, ascending stream order, deterministic
NO_PREF selection, explicit overcapacity/unavailable/unsupported rejection and
unchanged error outputs. Path tests use actual SDK codec/path types: codec LTV
is not copied into a transparent controller path; controller transcoding/vendor
paths are rejected. The actual paired ISO relay test now builds its request and
path through these helpers before running existing lifecycle/timestamp checks.

Single and dual encoded firmware builds with C3_CIS_RE_BAP_RX_CONTRACT=ON PASS
without compiler warnings; player regression with option OFF PASS. Default stays
OFF, player local stream-adapter option remains ON, no flash. No BAP sink creation,
stock object adaptation, PA/ACL coexistence or library execution was tested.

## Fixed source-level BAP sink state, 2026-10-16

CONFIRMED: all 24 receiver host suites and six API-checker tests PASS. New tests
exercise parsed-profile admission and rejection, metadata freshness, explicit
paired-profile mismatch, stable distinct unbound stream objects, selected BIS2,
armed local PA handoff versus real loss, connection gating, stale generations
across reused PA handles, generation exhaustion, retained failed retirement and
blocked reopen. The state model emits no callbacks or radio operations.

Initial header compilation exposed the SDK's unconditional BAP subgroup-bound
prototypes and audio common-header dependency. The experimental option now exports
those actual include directories and supplies the pinned Kconfig default 1 only
when undefined; it does not enable stock Audio/ISO or a BASS service. Both single
and dual encoded target builds with the option ON PASS without compiler warnings.
No live backend wiring, firmware flashing or BAP interoperability qualified.

## BAP stream binding through the native relay, 2026-10-16

New bridge suite uses actual SDK BAP/ISO types, the real native ISO relay and
fixed sink state, with simulated OS/time services and no radio. Nine isolated
scenarios cover clean paired reception, pending cancellation, path failure,
wrong SDU length, foreign-task/ISR callbacks, refused BIG sync, pointer-ownership
violation, clean reuse and single selected BIS2 at24kHz/60bytes. Generated codec
LTV round-trips through the independent BASE parser. Paired lost/valid data,
sequence wrap and matching timestamps are forwarded unchanged; selected BIS2's
synchronization reference normalizes to the common BIG time.

Failures request retirement without early stopped callbacks. Accepted pending
cancellation notifies disconnected then stopped for every stream, even without
started. Release during callbacks, before native detach, after pointer ownership
changes or with a failed cleanup receipt is refused; storage/pointers remain
retained. Successful release restores original application codec/QoS pointers.
Tests cover reuse and no premature release, not actual RTOS concurrency or RF.

Review found and removed a timeout-based ownership inference: the bridge now
uses an explicit native owner query. Its suite compiles with fallback silence0
to ensure that valid configuration does not prevent owner-side BIG sync. No
controller layouts or undocumented ABI declarations introduced.

Final gate: all 25 receiver suites, nine bridge scenarios and six API-checker tests
PASS. Single/dual encoded builds with the experimental bridge enabled and player
regression with it disabled PASS without compiler warnings. Installed firmware
was not changed. These are host/build checks, not live BAP startup, callback-load,
stack-headroom, PA handoff or interoperability qualification.

### 2026-10-16: BAP event admission

CONFIRMED (host): mismatched generation, PA handle, Broadcast_ID, advertiser
address/type/SID and out-of-range ID cannot mutate the sink model. Unknown event
kinds and metadata attached to a release are rejected. Confirmed armed release
preserves pending state, duplicate release is rejected, and real loss stops even
an armed handoff. Existing stream-binding lifecycle scenarios remain passing.
All 25 host suites and six API-checker tests pass. Single encoded C3 target build
with `C3_CIS_RE_BAP_RX_CONTRACT=ON` passes. SDK/controller pin unchanged from the
preceding entry; no hardware test or flash, no new ABI or RF claims.

### 2026-10-16: BAP acquisition handoff and final refresh

CONFIRMED (host/build): existing 25 suites and six API-checker tests pass. Binding
suite now has eleven scenarios; BIS2 exercises the callable acquisition bridge
with simulated release/refresh receipts and real ISO relay delivery. Foreign-task
and duplicate handoff are refused. Simulated release failure retains armed PA;
selected-profile refresh failure retains released pending state. Both retire via
normal accepted BIG disconnect and native detach, with no started callback.
State tests reject changes to selected frequency/frame size/presentation delay/
location/subgroup/topology, missing BIS2, changed transport and backwards count;
rejections preserve state. Advancing count/offset is accepted.

Single encoded C3 build with BAP option enabled and player regression build with
it disabled pass without compiler warnings. SDK/controller pin unchanged; no
silicon experiments, firmware flash or new ABI evidence. The optional final
acquisition callback runs before controller preparation; NULL preserves current
callers. Live frontend adoption, RF timing and callback-load tests remain UNKNOWN.

### 2026-10-16: opt-in encoded BAP frontend

CONFIRMED (host/build): real example frontend + BAP binding + ISO relay exercise
announcement/PA matching, parsed metadata selection, official BIG request,
confirmed local release, encoded delivery, disconnect/detach and pointer release.
Both one/two-channel builds run clean and reused sessions, missing announcement,
wrong advertiser, wrong established handle and real PA-loss-before-release
scenarios (six each). Positive local release drains a simulated queued PA-loss
notification without retiring the logical sink. Real loss blocks handoff and
retains the accepted BIG until normal termination/disconnect/detach. A false
completion receipt retains storage. Generic stream tests verify dispatch through
the new optional acquisition callback and correct context propagation.

All 25 host suites, six API-checker tests, single/two-BIS opt-in target builds and
normal player regression build PASS without compiler warnings. Pin remains IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd; no new ROM ABI,
MMIO or silicon claims. No firmware flashed. Hardware discovery, native ownership
receipts, RF timing and task/stack headroom are not simulated-test conclusions.

### 2026-10-17: bounded encoded BAP hardware investigation (in progress)

CONFIRMED: actual C3 QFN32 revision0.4, MAC3c:84:27:af:3d:e8, 4MB embedded XMC
flash. Saved full4MB original image outside the repository (SHA256
`d17660889a115e7a608dde307d2479ad66fa6282f8c78fb1dc515eab919b90a0`).
Initially visible Espressif board was a C5 running esp_sdr; it was not flashed.
Debian SSH and controller query succeed; nRF broadcaster enumerates over USB.

Two encoded BAP dual-BIS runs found an unencrypted2M/10ms, BN1/NSE3 broadcast
and completed owned PA release/reset. First image (app SHA256
`cb15e3cf195f033457e35f1fac8228cdcf1b6ba3ece68f9b362d61ea2e9252ca`)
returned stream ESP_FAIL, retaining the failed receipt. Added task-side detailed
stage output rather than bypassing the failure. Second run passed profile/radio
preparation and RX startup, then completed radio/worker/native/BAP cleanup
(clean1, retire0, disable1, minimum owner stack1696bytes), returning around2.1s.
No panic/assert observed in either capture. This does NOT qualify sustained
reception: the configured30-second RX limit was not reached, and no positive SDU
statistics were captured. First failure location and second early stop reason
remain UNKNOWN.

LIKELY hypothesis to test: the one-second accepted BIG supervision budget can
expire while verbose acquisition/preparation finishes. Prepared a10-second
budget candidate plus explicit stop-reason/packet/delivery diagnostics; this is
not yet a validated fix. Its flash attempt failed before writing because the
C3 USB port disappeared. User reports reconnection but the USB device still does
not enumerate; requested physical BOOT/RESET recovery. Backup restoration and
further radio comparisons await the port. No failed ownership guard was relaxed.

#### Recovery and positive30-second run

BOOT/RESET recovered the C3 port. The10second supervision candidate was flashed
(app SHA256 `606a471f601d01f76f6a58beece2ea1ad63191961a0a1a6639ce953e5156eb0b`).
CONFIRMED:30second RX time limit reached;17987 admitted audio-packet observations
(including copies),6000 SDU deliveries total, clean1, stream/path/retire0,
disable1, stop reasonCONTINUE (time budget ended), minimum owner stack1696bytes.
Last periodic snapshot at30.7s showed2798valid and1lost per BIS, matching ISO
timestamps, sequence rejections0 and API errors0. The loss counter stayed1 in
subsequent snapshots; these are advisory samples, not final per-channel totals.
No assert/panic observed. This demonstrates bounded two-BIS operation through
BAP streams and full native/BAP retirement, not long-run/interoperability tests.
LIKELY: initial early termination was the1second accepted BIG timeout including
startup; the longer budget admits reception without changing delivery delay.
The first retained ESP_FAIL remains unexplained and must not be erased from the
record by this successful run.

A full-original-image restore had already written flash when the user asked to
skip restoration. It was allowed to finish verification (PASS); serial closed.
Further restoration is no longer requested. Continue on test firmware for the
next extracted-component experiment. Firmware/logs/backups remain outside git.

#### Extracted component qualification

The frontend now resides in `c3_bap_receiver.c` with public internal header
`c3_bap_receiver.h`; runtime BIS count/mask/timeout and persistent owner checks
replace example compile-time state. Prepare also refuses a retained native
attachment before clearing discovery cache. All25 host suites and six API checks
PASS, including single BIS2 selection, invalid count/mask/timeout, foreign owner,
retained attachment, source/handle mismatch, PA loss and reuse. Single/two-BIS
target builds PASS without compiler warnings. No controller ABI/RF changes.

First live extracted-image run (app SHA256
`4969aa4bef395af46f94cd39bafcc9ffc9bf71680ff66b0396d534c9a493e782`)
passed startup/profile/RX and full cleanup but received0packets/0SDUs, stopping on
pending BIG supervision at about11.4seconds (stopAPPLICATION reflects the native
retirement request). Minimum owner stack1680bytes; no assert/panic observed.
This is NOT a successful reception test. Compared with the earlier positive run,
AA/CRC/profile/map match; final snapshot progressed54events rather than24 and
handoff/reset completed later. Timing/phase versus extraction regression remains
UNKNOWN. One unchanged-image fresh-boot comparison is in progress. No further
restoration will be done, per user direction; encoded test firmware remains.

The unchanged extracted image was rebooted once through esptool run (no reflash).
It again reached RX and clean teardown, with0packets/0deliveries and pending sync
timeout at11.37seconds, minimum owner stack1680bytes. Thus a fresh boot alone did
not recover reception. Source/AA/profile remain consistent with the earlier
positive run. This narrows the current blocker to repeatable packet acquisition
or an extraction/layout/timing regression; it does not justify a hardware-support
no-go conclusion. Test image remains installed and serial is closed. No further
restoration, as requested. RF/scheduler guards remain intact.

### 2026-10-17: matched frontend comparison and early-RX experiment

CONFIRMED: recompiled original frontend with the same10second timeout and detailed
post-retirement diagnostics. One run again delivered6000 SDUs cleanly. A second
original-frontend run caught only4audio packet/copies, then timed out on silence
with2006valid/lost deliveries. Therefore zero/poor reception is not exclusive to
the extracted component. Source console yielded no additional evidence; no nRF
firmware/configuration was changed.

Extracted comparison:952groups/6664jobs completed, no rejected backing, no queue
retirement errors,108RX descriptors all with low-level errors and no valid SDUs.
Original poor run measured first valid packet phases of-27/-29half-microseconds
against its estimated anchor. LIKELY: margin0 can open too late for acquisition;
this is not a recovered hardware constant or proof of a new ABI defect.

Added explicit default-OFF `C3_CIS_RE_RX_EARLY_ADJACENT_PROBE`, admitted only with
dual-BIS recovery, adjacent jobs and exactly50us early margin. Existing grouping,
window/deadline, native ownership/retirement and other timing gates remain.
The existing early-RX arithmetic preserves the logical anchor in metadata. No
MMIO/PHY changes.9ms reservation,780us occupancy and750us deadline remain.

CONFIRMED bounded hardware: extracted image SHA256
`8f4a3157cb4be2358e187520321adb19d7b660d75b71abd2ec92680f87f9254e`
passed two30second runs. Combined SDU deliveries6002/6000; audio packet/copy
observations18006/18000. Periodic per-BIS samples showed zero lost SDUs and zero
sequence/API errors. Both reached the configured limit, radio/native/BAP cleanup
clean1, minimum owner stack1688bytes, no assert/panic. Second run clock phase
samples6000, min/max-30/+27HUS, no deadline-arm errors; all21000 native jobs retired.
This supports early acquisition as the correction, but does not qualify long-run
playback/interoperability or exclude every other startup failure.

Host gate25suites plus six API-checker tests PASS. Single baseline encoded build
and explicit dual early-profile build PASS without compiler warnings. Bounded
example logging now drains existing compact records only AFTER confirmed clean
retirement, providing packet-error/backing/scheduler evidence without ISR logging.


### Continuous BAP player follow-up, 2026-10-17

The bounded player completed 30 seconds: 3001 valid SDUs per BIS, zero losses,
zero decode errors and clean BAP/frontend teardown. PCM peak was zero, so this
run verified reception/output lifecycle, not audible content.

Built and flashed the same player with RX_RUN_SECONDS=0 and RX_SESSIONS=0.
The subsequent capture showed 1399 valid frames per BIS, no missing frames or
decode errors, PCM peak 30376 and I2S consumption advancing without drops.
Two startup underruns did not increase during the capture. Serial was closed
and the continuous image left running. This is a short live check, not a long
playback or interoperability qualification.


### Public BAP stream registration, 2026-10-17

CONFIRMED source/disassembly: pinned SDK wrapper checks null inputs; H4 core
registration stores the ops pointer in the public stream object. Added a C3
source implementation with explicit normal-task/unattached lifetime restrictions.
The real ISO-relay/BAP binding host fixture now registers callbacks through the
official symbol before exercising connection, receive, loss and teardown paths.
It checks null rejection, unattached replacement, preservation of user_data,
attached ISO/group rejection, ISR/no-task rejection and no pointer mutation on
failure. The reusable frontend also uses the symbol.

Host gate PASS (25 suites and six API-checker tests). Existing configured
continuous dual-BIS BAP player build PASS; no new compiler warnings observed.
No device was flashed, no radio test added and no crashes/asserts observed on
hardware because this change was not executed there. Next experiment: public
sink lifecycle/provider integration with the same retained-ownership boundaries.
Speaker discovery documentation records current behavior and future work; no
BASS/GATT service or advertising claim was added to firmware.


### ACL/BIS read-only audit and timing model, 2026-10-17

CONFIRMED from existing code: idle ACL admission, possible stock startup/reset,
shared mode/control writes during RX construction and zero-control writes during
completion. No coexistence ABI or register meaning inferred. Existing C3 player
short capture: 1199 valid frames per BIS, zero lost/decode errors, copies recovered
11/5, PCM peak 23876, I2S drops zero and startup underrun count one. Debian SSH,
hci0 and short LE scan worked; no C3 advertisement seen and no ACL connection
attempted. Scan stopped, serial closed; firmware unchanged. NOT a live ACL/BIS test.

New ideal phase model: 30 ms ACL interval / 500 us hypothetical occupancy yields
501 feasible starting phases with 9 ms/10 ms reservation, zero guards; 48.75 ms
yields none when every ACL event must fit. Three Python test cases PASS, including
exhaustive small-period comparison against direct event enumeration and invalid
inputs. This is scheduling arithmetic only; jitter, drift, actual event occupancy,
LL procedures and negotiated anchor control remain unqualified. See the separate
coexistence audit for evidence and next safe experiment sequence.


### No-reset handoff policy and shared-state comparison, 2026-10-17

CONFIRMED static evidence: archive test-frame ISR hack +0x36/+0x3a clears
0x600310d0; ROM common BLE programmer 0x40030d78..0x40030d88 fills/launches the
mapped queue through 0x60031100. ACL start uses mapper-selected per-link records.
No full transitive shared-register dependency or live coexistence claim. Hashes
and narrower evidence are in the ACL/BIS coexistence audit.

Added normal-task prepare entry ACL check and default-OFF no-reset policy. Actual
handoff source host fixture PASS for both policy values: busy ACL refused before
wait/reset/plan work, idle manager success, bounded non-idle wait followed by
no-reset refusal with unchanged plan/clock outputs, default reset branch retained.
Host stubs are isolated under tests and never compiled into device firmware.
The first fixture compile selected an older task stub without typedefs; correcting
include precedence to the existing host task header resolved it. No target ABI
was inferred from the fixture.

Full receiver host gate PASS, including the two new policy configurations and
existing 25 suites/six API-checker tests. C3 player builds PASS with option ON
and OFF, no compiler warnings observed. Final local build cache has option OFF.
No flash or hardware execution for this change, no hardware crashes/asserts
encountered. Next experiment remains shared-state/activity ownership recovery;
this switch alone cannot run simultaneous ACL/BIS.


### Explicit mapped radio-job preparation, 2026-10-17

CONFIRMED static: current recovery backing0..7 exhausts its eight configured
records; ACL link1 uses the same per-link record namespace. Native allocator IP
relocations+0x4ac/+0x4b0, ROM get/free-set, and PA-sync caller publication inspected.
The selector mutates logical fields/MMIO but does not itself publish a nonzero
state64; no callable allocator ABI or custom state value introduced. SDK C3
Kconfig admits1..10; allocating higher backing records remains unqualified.

Added component-only mapped-job prepare entry point; no live callsite. Default
prepare/set/adjacent retain original1..N identity restrictions. Host seven-job
fixture validates noncontiguous namespace use (records2..8), program byte24,
wrong identity rejection, exact RX claim/cursor retirement, blocked premature
release, EOF/native retirement and complete group release. Invalid masks,
duplicate/out-of-range IDs and legacy mismatch leave the pool unchanged.

Full receiver host gate PASS; focused updated seven-job test also PASS under
AddressSanitizer/UndefinedBehaviorSanitizer and warnings-as-errors. C3 default
continuous BAP player build PASS, no compiler warnings observed. Hardware not
flashed/executed for this change. No claim of mapped hardware record allocation,
ACL/BIS coexistence or improved playback loss. Next experiment is serialized
native activity publication/release before activating this metadata path.


### Legacy task-offload coexistence conflict, 2026-10-17

CONFIRMED archive controller-task branch registers coex_schm_process on signal1;
SDK wakeup uses signal0. The archive registration implementation overwrites the
selected table pointer without checking a prior owner. Current player probe is
disabled; no runtime conflict has been observed. The first two raw pointer words
are instruction-backed; the rest of the12byte native table remains uninterpreted.

Fixed the optional diagnostic: exclude coex-enabled builds via Kconfig plus
explicit preprocessor error for manually forced conflicting flags. In admitted
profiles, refuse ISR/no-task/repeated/occupied-slot startup before registration,
serialize the read/register store in a short C3 critical section and start the
logger only after successful registration. No native callback replaced in this
investigation and no new controller-extension ABI introduced.

`check_task_handoff_guard.py` PASS: real C3 source compile in disabled/coex and
enabled/no-coex profiles; enabled/coex fails with the intended diagnostic.
Host runtime substitutes PASS for empty, occupied and ISR cases, including
repeated-start refusal, adjacent-word preservation and no registration/post/logger
on rejection. The fixture does not execute controller code or emulate interrupts.
Integrated these checks into the full receiver host gate, which PASSed alongside
existing suites/API/policy checks. Player firmware build PASS; no C compiler
warnings/errors. SDK configure emitted include-validation/gdbinit warnings;
they did not prevent configure/build. No flash or hardware execution for the fix.

Next: serialized custom command/activity publication boundary, preserving both
coexistence and wakeup owners; do not use signal1 as a generic mailbox. ACL/BIS
coexistence and controller allocation for mapped records remain untested.


### Controller scheduler context observer, 2026-10-17

Added optional default-OFF `C3_CIS_RE_CONTROLLER_POLL_PROBE`: bounded eight-record
write-once trace after native r_rwip_schedule dispatch. Stock is called once;
no commands/allocator/LLM-state/MMIO writes, offload registration or reset added.
Real task snapshot helper wraps the existing raw manager reader; it is not an
atomic allocation/ownership receipt. ISR/cache-disabled/null/foreign-task cases
skip observation. Atomic request states prevent consumer rearm during writing.

Initial target compilation exposed FreeRTOS header include ordering, corrected.
Added explicit private spi_flash dependency for the SDK cache-enabled guard.
Initial rw_schedule symbol wrapper retained in ELF but same-object caller still
called the original; final disassembly caught this before any flash. Corrected
to the relocation-backed module+0x284/r_rwip_schedule entry. Link checker verifies
actual r_modules_funcs_ro bytes equal wrapper0x40381cf0, distinct from stock ROM
0x400014a4. This tests installation, not runtime context by itself.

CONFIRMED hardware: verified C3rev0.4/40MHz/MAC3c:84:27:af:3d:e8, flashed image
SHA256 `16944ce85caac1d53e20785f14b4c73819d2bcf45c110332e7e2411fa6ec4cfc`.
All8 startup samples came from task3fcbc6f0 named btController, count8 and table
3fcb7178. Vector first allzero, then07/zeroes; no state7 semantic inferred. Samples
finished before BIS takeover, so no live activity-publication/coexistence claim.
Subsequent short installed-image playback reached1800valid per BIS, lost0/0,
recovery15/12, decode_errors0, I2S drops0/errors0, one unchanged startup underrun.
Nonzero PCM; no assert/panic observed. Serial closed, continuous probe image left
running with sampling quota exhausted. Captures/ELF/bin copies remain outside Git.

Host observer checks plus ASan/UBSan PASS: exact native delegation, contexts,
request gate/rearm during write, record contents and eight-sample quota. C3 builds
PASS with observer ON and OFF; final local build cache OFF, no compiler warnings.
Final full receiver gate PASS including observer, previous policy/registration
checks and API tests. Next: lifecycle-spaced sampling/serialized command receipt
and interrupt interaction, then controller activity publication; not direct use
of a guessed state or signal1 mailbox.

### Lifecycle and retained-scan checks, 2026-10-17

Pinned IDF/controller and C3rev0.4 remain as above. Lifecycle observer image
SHA256 fc37b89196220351d1953247343a97f6b78c5e563709cc650d2cbd5d15e57d02:
24-second capture, all eight tags captured on btController; delays included
286ticks for release and163ticks for reset (1000Hz ticks). These are deferred
observations. Playback2000valid/BIS, lost0/0, recovery3/3, no decode errors,
I2S drops/errors0, one unchanged startup underrun. Raw follow-up capture showed
state6 with scan_env/list heads/active NULL and queue6/6 valid0000 before and
after the200ms wait; ordinary reset then cleared logical state and queue indices.

Pure retained-scan classifier and actual handoff policy tests PASS, including
changed second observation refusing without reset/plan mutation. Full receiver
host gate PASS (26 suites plus API/policy/observer checks); target build PASS.
Candidate10-second, one-session no-reset image SHA256
4d99e7f9e204bdf620a58836d97af11a70917b04da9544a284936c89dce08026.
NOT EXECUTED: esptool identified ESP32-C5 on usbmodem1101 and refused flashing.
No firmware crash or radio result can be inferred. Next: confirmed C3 flash,
positive receive and clean bounded retirement; keep experiment default OFF.

C3 reconnected later on2026-10-17: esptool confirmed rev0.4, MAC
3c:84:27:af:3d:e8 and successfully flashed the candidate above. Captured24s:
normal scan reports, zero broadcast candidates, acquisition timeout after10s,
stream rc263 at stage1, completion retire259/path0 and fail-closed service stop.
No panic/assert/reset observed. The handoff predicate and RX never ran, so this
is neither a no-reset receive pass nor a warm-state failure. Source restart and
board restart required for the next bounded run. Serial capture closed.

Source-present retry2026-10-17: received two-BIS BIGInfo and admitted the
retained-scan predicate (state6, empty scheduler queue15/15). No controller reset
ran. Stream then refused at stage6 before radio RX, rc=-1, SDUs0, unclean
completion; no panic/assert. This is a startup refusal, not evidence of a silicon
limitation or failed over-air receive. Keep the experiment default OFF; identify
the exact downstream open guard before another no-reset run.

Restored established reset handoff, unlimited run/sessions (0/0); C3 build and
flash PASS. Live capture reached1400 valid frames per BIS, lost0/0, recovery2/1,
decode_errors0, nonzero PCM peak13749, I2S drops/errors0 and one unchanged
startup underrun. User confirmed audible playback. Serial closed; continuous
playback left running, 12dB amplifier gain and unity PCM unchanged.

Failure receipt diagnostics2026-10-17: full receiver host gate PASS and C3
player build PASS after adding normal-task failure-only RX-open logging. No
callback/ISR changes or new real-time allocation. No flash or live claim for
these diagnostics; previous working continuous playback remains installed.

Live failure-receipt diagnostic2026-10-17: no-reset/retained-scan ON,10s/one
session, build and flash PASS on confirmed C3. Source present, handoff admitted;
listener and static-owner installation passed. HCI start submit0 confirmed1
result0x810c0000, constructor step0, acquired/released/rejected0, globalNULL,
constructed0/bad0. Stream stage6 rc-1, SDUs0. No panic/assert observed.
This confirms Command Disallowed before constructor entry; no CIS/BIS radio
capability conclusion follows. Raw capture outside Git.

Restored reset handoff and unlimited playback after diagnostic: build/flash
PASS;798valid/BIS, lost0/0, recovery1/1, decode errors0, I2S drops/errors0
and one stable startup underrun. Serial closed; continuous audio left running.

### Scoped scan admission live test, 2026-10-17

Pinned IDF/controller/C3rev0.4 as above. Added focused host checks for single-use
consumption, wrong caller/task, changed quiescence, expiry, native success,
disarm, cache-off/ISR native delegation and failed arming. Full receiver gate
PASS. Target ON build PASS without compiler warnings; link checker verifies
r_ip_funcs_ro+0x50c=wrapper40381e4a, stock ROM trampoline400013c0 and exact
handler bytes. Diagnostic image SHA256
97d67539c79d5ce9bc5e1fa05dd87c62f184e458f3048c8f40fcaab0c5139a43.

Ten-second live run: retained scan quiescent log, no startup/reset log;
998valid/BIS lost0/0 before stop; native radio retirement/frontend completion/
session end clean1, rc0 stage10, SDUs2006. Final1002/1001valid,1/2missing
at drain; no decoder errors. I2S drops/errors0, underruns2 stable during
playback then3 at stop. No panic/assert observed. Not an ACL coexistence test.

Continuous image SHA256
1b14121491b0f44f544e32af7ae34ef3517bd1b8a05c134bb66bf8c02c20f41b
flashed after another successful link check; its artifacts remain outside Git.

Continuous capture24s reached1999valid/BIS, lost0/0, recovery7/3, decoder
errors0; I2S drops/errors0 and one unchanged startup underrun. No panic/assert.
Serial closed, continuous no-reset experimental image left playing. A subsequent
default-OFF build also PASS (not flashed); local build cache now has all three
no-reset/admission flags OFF, while installed firmware retains experimental ON.

### Explicit receive backing targets, 2026-10-17

Host target validator exercises seven destinations2..8 under configured count9,
permuted/noncontiguous identity order, each busy/wrong-ID/unaligned/template-
overlap target, duplicate IDs/overlapping destinations, insufficient configured
count and invalid arguments. Rejection preserves the committed mask. ASan/UBSan
PASS; full receiver host gate PASS with new27th suite. Target default profile
build PASS; helper appears in .iram0.text at4038845e in inspected linked image.
These are software validation checks, not qualification of native record8 or
controller ownership. No flash; installed continuous no-reset image unchanged.

### Allocation guard and no-reset repeated sessions, 2026-10-17

Host guard checks PASS: native delegation, capacity-exhausted output, owner/ISR/
unclean release refusal, already-entered allocator refusal, changed second idle
observation, configured count bounds and reacquisition. Guard ASan/UBSan PASS.
Actual reacquire policy tested in reset/no-reset/retained modes, including changed
second observation refusing without reset or request publication.

Initial two5s-session image80d8eef3acc24603591bb24251adb95826e19cd02bafb0c2e48984835ee0290e
passed both receive/retirement cycles, but exposed an intervening stock reset
at7108ms. State snapshot was06/01/zeroes (stopped scan and advertising config);
this run is NOT evidence of fully reset-free cycling.

After public advertising removal and strict rearm policy fix, image
3bc9974cb7d55a8bd5bb9735d491882095b07249f22ae088897eb5dd47ead7e9
passed two5s sessions in one boot without a controller reset. Each session
ended501valid frames/BIS, lost0/0, decoder errors0, clean frontend/native/session
receipts. Recovery0/0 then1/0; I2S drops/errors0 and one startup underrun each.
Guard reported active_count0 after each clean release, allocations_blocked0
(no competing allocation injected). No panic/assert. Link checks: IP+0x4ac
wrapper40381e86 versus stock40001348; scoped admission caller/table also PASS.
Artifacts/captures outside Git. Not a simultaneous ACL/BIS test.

First continuous guard image
72c5e53c5d543858dbd53c68d48e39eb0a374efa9000e453c6342a87f4447ec4
reached1599valid/BIS, lost0/0, recovery8/1, decoder errors0; I2S drops/errors0
and one stable startup underrun. Default-OFF target build also PASS afterward
(not flashed). Runtime-table identity check added to guard acquisition: read
IP+1196 must equal the installed wrapper, otherwise refuse before arming.

Final continuous image with runtime-table identity validation:
9bbae338a2fb3a0acb0a4961a2c8d480dfd30dc26b8cd25f5dd694c7439b7051.
Build and both final-ELF checks PASS; flash PASS.15s capture reached1198valid
frames/BIS, lost0/0, recovery0/4, decoder errors0, I2S drops/errors0 and one
stable startup underrun. No panic/assert. Serial closed; this experimental
continuous image remains playing. Local build cache has all four research flags
ON; their repository defaults remain OFF. Full receiver gate PASS, including
new allocation/reacquisition policy suites; final guard sanitizer PASS.

### Nine-activity inventory and shifted-map tests, 2026-10-17

SDK max-activity count set9, normal controller initialization. Initial attempted
inventory capture still identified count8 (stale prior build artifact); excluded
from qualification. After completed build and reflash, image
cc7079cb9789a9a2cbf167e63e24342637b327dc20e1d4464c585507d577cec5
reported count9 and slot8 address3fcbd2c8/ID0008/state0. Existing1..7 receive
map:501valid/BIS, lost0/0, decoder errors0, clean1. No panic/assert.

A CMake script-mode target-definition placement error was caught before any
shifted-map flash and corrected. IDF removed its cache after failed configure;
restored the actual prior profile and compared compiler definitions: only new
record base, first ID1->2 and session count1->2 differed. No timing/PCM/profile
change was accepted from cache loss.

Shifted two5s-session image
6d63939307fb017de8a80e5095d5a6ba9cd223b15707ca9de904a86d4713c5d1:
records2,3,8,4,5,6,7, both sessions501valid/BIS, lost0/0, decoder errors0,
clean1, no reset during rearm. Recovery0/4 then1/4. Each record1 comparison
changed_bytes0 across all90bytes. No panic/assert.

Record8 copy-counter follow-up image
4eeb802328dc368dd7b5fb2ca9c94664994162379cb67e794a58f159d04784be:
499 copied record8 payloads at the pre-final-drain receipt, record1 unchanged,
501valid/BIS lost0/0, decoder errors0, clean1. Counter runs in normal drain
task; callback adds only an activity byte to its existing compact ring record.
Both final-ELF admission/allocation entry checks PASS. Host map tests exercise
actual permuted IDs through program generation, claims and release.

Final host gate PASS under shifted-profile compile definitions. The actual
seven-job permuted mapping/program/claim/retirement test also passes ASan/UBSan.
Default base1/first ID1 target build PASS after the new ring metadata/witness
code (not flashed). Shifted base2/ID2 then rebuilt for unlimited playback.
No compiler warnings observed in these target builds. Logs/artifacts remain
outside Git; SDK count9 is local config, required setting documented above.

Final shifted continuous image
f41bc8ec09854c477bc738ffdcd0683be4ac08722deb74c1a63a74fcffba50a0:
C3 build and both table/caller checks PASS, flash PASS.18s capture reached
1398valid/BIS lost0/0, recovery5/4, decoder errors0; I2S drops/errors0 and one
unchanged startup underrun. No panic/assert. PCM peak0 in this capture: receive/
decode succeeded but this capture alone does not establish audible source
content. Serial closed; continuous receiver left running. Local SDK count9,
base2/ID2, unlimited run and research guards ON; repository base defaults remain1.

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

Continuous follow-up installed SHA256
cc7abe84c3d34d15f4362f47d78a042c99ac3dab2891dbd30913bc01aa919019.
Last captured running snapshot1198valid/BIS, lost0/0, decoder_errors0,
I2S drops0/errors0, startup underrun1 unchanged. PCM peak0 in this follow-up
(source silent); earlier bounded runs had nonzero content. Serial closed and
receiver left running. No concurrent ACL test performed.

## Scoped normal RX lifecycle qualification (2026-10-18)

Environment: pinned IDF/controller from README, ESP32-C3rev0.4 over USB,
Mac/nRF two-BIS48kHz/100byte/2M/10ms source, SDK activity count9,
map2,3,8,4,5,6,7, normal constructor, no-reset/admission/allocation guards.
No active ACL; no controller/PHY/RF-library replacement or calibration change.

1. Completion control preservation only: image SHA256
   6888bdb8cb8f600fef693a45ee72b9bed861d6b0c668412612f8890a631f1eef.
   Two5s sessions501/502valid per BIS, lost0/0, decode_errors0, clean1,
   record1 unchanged, actual record8 payloads501/502. Compact control counters
   were not emitted by this frontend yet; qualify receive behavior, not counters.
2. Reconstructed retired stop: image SHA256
   f25edaea37aea6022e35c931ec604794f2b1dcda8187bbb82728475be3a4e520.
   Two5s sessions501valid/BIS each, clean1, stop completed2/bad0.
   Mode0010070f unchanged, control0 unchanged at each stop.1002 omitted
   completion clears; every observed control value0. Record1 unchanged,
   actual record8 payloads501each. Running snapshots lost0/0. Final lost5/5
   then4/4 while new diagnostic logging preceded SDU worker shutdown.
3. First-start writes omitted, exact packet-end queue-token/arbiter guard,
   diagnostics moved after SDU worker stop: SHA256
   9deeaf55b9bd96ec955b959a87d89f1befcde11a945cdf5d147d8a59dc73c6c4.
   Two5s sessions501valid/BIS each, clean1, completed2/bad0, unchanged mode/
   control,1002 omitted clears, record1 unchanged, record8 payloads501/500.
   Final lost0/0 then3/3; running snapshots lost0/0; decode_errors0.
   Startup I2S underrun1 did not grow in running snapshots. Stopped counters
   were5and6 with drops0/errors0: diagnostics still precede the player's final
   I2S close. These are not zero-underrun or zero-total-loss tests. Remaining
   shutdown accounting is distinct from continuous running qualification.

No observed panic/assert/watchdog or HCI completion corruption. Host receiver
gate passed; it does not exercise native radio/assembly. All four linked checks
passed: poll, RX admission, activity allocation and new retired-stop evidence.
The last checks validate actual caller bytes and helper addresses, not runtime
IP-table installation. Completed stop counters establish the exercised target.
Raw logs, ELF and images remain /tmp artifacts, excluded from Git.

CONFIRMED only for this exclusive profile with observed control0. Active ACL,
nonzero shared control values, allocator bypasses and9ms-reservation collisions
remain unqualified. Do not weaken idle admission based on these results alone.

Continuous combined follow-up: SHA256
cc309e914e981d0d677c7b1456950b100fefa07c7bb920fad2737316a38e5750.
26s capture, last snapshot2200valid/BIS, lost0/0, recovered11/0,
decode_errors0, PCM peak3657 (nonzero source content). I2S drops0/errors0,
startup underrun1 unchanged; queue maximum3. No observed panic/assert/watchdog.
Four linked checks passed on this exact ELF. Receiver left running, serial
closed. Debian SSH and bluetoothctl list succeeded read-only; no ACL connection
was attempted during BIS. Global-control observations from stopped sessions
remain exclusive/control0 qualification only. No RF-coexistence claim.

## ACL identity / allocator-only experiments (2026-10-18)

Pinned IDF/controller/ROM, C3rev0.4, SDK count9, same Mac/nRF source.
Each diagnostic image first completed a bounded BIS session cleanly; Debian
connected only after confirmed clean retirement and resumed advertising.

- Initial snapshot image478b1c37ea8473f6aaa6ae7956e067f3cd0cfb03e69987d5a8d9b743f9ac75da:
  one ACL2, LLD mask004, raw backing0802, states6/1/9;186 samples,
  counter6->384 advancing. Initial strict raw-ID check refused the proposal.
- Corrected native-ID/self-ID and public stopped-advertising removal image
  6eba458fe01d6bbee8d9f7c09ace9562725ef49e9852a3777cc434792cf97657:
  remove rc0, self-ID2, states6/0/9, proposal1/3/4/5/6/7/8 mask1fa;
  173 samples, counter9->362 advancing. Logger/sampler minimum1216/420bytes.
- Allocator-only freeze image
  6242c754c84b073f1e8ac1b19ef83b7bab4e748c9d912d8aad1a8f145ef20766:
  two runs, count9 while frozen then0/released; counters9->300 and4->145
  advancing; peer disconnects requested explicitly. No controller assert,
  panic, watchdog or HCI completion corruption observed. Ring dropped0.
  Logger/sampler minimum1184/1316bytes; sampler fixed budget2048.
  Blocked allocations0, so live competing-allocation denial is not qualified.

GATT read NOT qualified: one serial-session transition caused USB_UART_CHIP_RESET
before the scan could find advertising; a synchronized retry connected, but
the CLI read was attempted before BlueZ attribute discovery and returned No
attribute selected. No successful explicit read is claimed. BLE-only freeze
results are separate from these failures. No BIS events ran during ACL tests.

Full receiver host gate includes the new backing planner/job composition and
ACL-only allocation-guard tests; PASS. ASan/UBSan planner/job checks PASS.
All four linked checks passed on diagnostic and final playback builds. A final
pre-mapper pool-bound check was target-compiled as its actual RISC-V translation
unit; it rejects invalid IDs before the asserting native mapper. Valid-ID
capture observations above precede that additional refusal-only check.
Logs, ELF, images and Debian captures remain outside Git under /tmp.

Final continuous image595de4baf244a20af74a860d46c48b8f0b8fd4825cbc73c528522f853abec612
has both diagnostic flags OFF, restoring the normal sampler/ring footprint.
Last complete stereo snapshot2000valid/BIS, lost0/0, recovery7/0,
decode_errors0, PCM peak2360. I2S drops0/errors0, startup underrun1 unchanged.
Later progress reached2200decoded before the capture ended mid-summary. No
observed controller panic/assert/watchdog. Serial closed; unlimited playback
image installed. The firmware still requires ACL idle for actual BIS startup.

Final refusal-only tightening: allocator-only acquisition checks lld_scan_env
NULL both before and after freeze; raw state6 alone is insufficient. Host
active-scan refusal test and actual RISC-V guard translation-unit build passed.
This additional check was not flashed (both probes are OFF in playback).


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

CONFIRMED: new optional RX_OWNED_END replaces the per-request all-ACL-idle
scan with exact owned arbiter/environment, valid nonempty queue head, callback,
current generation token, event, QUEUED state and native-pending receipt.
The shared pure predicate is used by the actual backend and refuses empty or
out-of-range outstanding counts. Final validation, fresh mode read and bit26
write run under the existing local ISR serialization lock. Duplicate event and
changed request-count checks close the intervening nested-interrupt case.
No RF helper or undocumented ABI/layout was added. No heap/logging in callbacks.

Target IRAM placement confirmed for request_end, queue_head_owned and the pure
predicate. Full host gate and ASan/UBSan job lifecycle/predicate tests passed;
cases include unrelated active ACL object, wrong callback/token/event, stale
queue validity with count0, count17, and a FINISHING job.

Two consecutive8s final-image tests on C3rev0.4 / IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd:5614 guarded
end requests each, rejected0, record2 changed_bytes0, both session clean=1.
Last steady snapshot798valid/BIS, lost0/0, decode_errors0 each. Recovery10/0
and1/1 respectively. Shutdown summaries had1/3 missing SDUs in each session;
not a claim of zero loss across teardown. No observed assert/panic/watchdog.
Final bounded-image SHA256:
a194b777c3ee09b2529477f0e72ea0ca0382a8fca99417620e81ed1ae89b0541.
Earlier prototype also passed two sessions before the final counter/recheck change.

UNKNOWN: behavior with a real concurrent ACL. This removes one blanket idle
gate; it does not enable concurrent startup or prove RF/RMA/PTI sharing.
Remaining: ACL-aware allocation scope and fresh identity-bound admission;
template/backing/start/program gates; own-object retirement while other native
work remains; reservation conflicts and controlled actual ACL/BIS overlap.
All those existing conservative guards remain in place.

Unlimited owned-end/map3 image installed, SHA256:
e61cc176ecef032b2e3ef9745e270a8620562920995cf20321e246d952f461f7.
Short regression:998valid/BIS, lost0/0, decode_errors0, recovery0/2,
I2Sdrops/errors0, startupunderrun1 unchanged. PCM was silent at that snapshot;
this is receive/decode/I2S continuity evidence, not an audible-content check.


## 2026-10-18 — ACL shadow command on the real controller path

C3rev0.4, IDFfff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd.
Bounded BIS completed and advertising resumed before Debian connected over
MT7925. A single continuous serial session avoided the USB-open reset race.
Expected reject-only HCI test observed:
`armed=1 verdict=3 started=0 submit=0 confirmed=1 result=810c0000 listener=0/0`.
ACL public/internal2, rawID0802; counter6→363 over175samples; scope frozen3s
then released. Sampler/logger free-stack minima2232/1224bytes, no ring drops,
asserts/panics/watchdogs observed. Explicit Debian disconnect followed.
Image SHA256:f164f9678ad97c312266259e67b96d3f7a0f38c2ef36e4ba2cfacc4a899f6ea7.
BIS was not running during this ACL probe. GATT read and simultaneous radio
operation are not claimed.

Host tests exercise the actual shadow filter: always reject even stock1;
wrong caller leaves token, qualified caller consumes once; changed identity,
failed capture, expiry, wrong task, wrong map and missing scope refuse.
Full host gate now also includes actual radio_group tests. ASan/UBSan group
checks pass, including missing release/no-requeue receipt, stale tokens,
partial masks, remaining native pending and RX ownership.


Scoped retirement final bounded build
0cb5bb3b06a010933183901f60e6b29418cfd08e601cf6878cbfbe8ab44835ef:
two6s sessions, each4214 owned hardware-end requests with zero rejections;
one owned-stop retirement check/session, rejected0, other_acl0. Both record2
witnesses unchanged and both clean1. Second final steady snapshot598/598 valid,
lost0/0, recovery28/3, decode_errors0. Shutdown summaries1/2 then0/2 missing
SDUs remain visible; no full-lifecycle zero-loss claim. No observed native
assert/panic/watchdog. The active-ACL retirement branch was NOT exercised.

Unlimited owned-retirement/map3 playback installed (diagnostics OFF), SHA256
13e91a3cda2c96454344f37389a864d543067d12b82585123196f6085fa388c3.
Short regression1198valid/BIS, lost0/0, recovery7/1, decode_errors0,
I2Sdrops/errors0 and startupunderrun1 unchanged. PCM silent at snapshot.
Final build, four link checks and IRAM placement checks passed; serial closed.


## 2026-10-18 — Live helper inventory and pinned constructor/start checks

Task-only read-only inventory image
abfffb847ab28c3cdc7a228625d909bfc59db19095a8ab7e351c0deacdbb4316
confirmed rwip_rf+28==modules+520==linked IRAM RTP hack, platform+244==IRAM
sdk_cfg_priv_opts_ext getter, all other audited RMA/RTP leaves at known ROM
veneers. Relocations plus disassembly establish the inspected output/table
reads; see receive_constructor_reconstruction.md for raw edges and limits.
No helpers were called by the inventory and no RF parameters were changed.

Final guard image
d67f1ddb689516a8ff52c9d3512e3c51e8f22e9ee06427bb84a788ae7977d348
passed a3s session:302 constructor/start checks, rejected0, mapper188=40000ccc,
record2 changed_bytes0, clean1. A preceding12-target prototype also passed;
the final13-target check additionally includes the qualified EMI mapper.
No observed assert/panic/watchdog. Guard/constructor/start are in IRAM.
Full host gate passed; no live helper-pointer mutations were attempted.
This does not qualify shared programmer/ACL scheduling or another controller
version. C3v0.4, IDF/controller identity unchanged.

Unlimited pinned-helper/owned-retirement playback installed, SHA256
6817185dd30b2cdb96bf7e623bfa8ace7f369bd4cf3a281da40c01bf3cb7d7c9.
Final short regression1199valid/BIS, lost0/0, decode_errors0, PCMpeak6485,
I2Sdrops/errors0, startupunderrun1 unchanged. Host gate, target build, four
controller link checks passed. Serial closed; shadow/identity/freeze diagnostics
OFF. Next: promote the checked identity/map allocator scope into scoped radio
admission and qualify start/program sharing before a bounded actual overlap.

## 2026-10-18 — ACL radio lease and competing allocation

C3 v0.4, IDF fff9895c82d744c7237be8847347bdd1b07c6643 (dirty runtime),
controller51d9dfd; Debian MT7925 peer. Diagnostic app SHA256
9c2e837fb0fc6620e68baf4dc293440f59e6f7761afc51ae9a5e029bb09dd730.
Initial4s two-BIS session retired clean1: valid402/401, lost1/2,
decode_errors0. This short startup run is not a loss-rate benchmark.

Live ACL handle/nativeID2, counter5..386. Identity-bound allocator scope held
for approximately3s: configured activities9, owner generation1/1, claimed0.
Competing non-connectable advertising configuration returned519 as expected,
ready1, allocations_blocked1. Advertising was never started. Reject-only RX
shadow: armed1, verdict3, started0, submit0, confirmed1, result810c0000,
listener0/0. Scope returned to0, existing ACL continued until explicit peer
disconnect (NimBLE531). No observed assert, panic or watchdog. Logger minimum
free stack592bytes. Capture and firmware remain outside the repository.

An earlier connectable trial (SHA256
ba6c26b13aa0c0d315a0578b8d2bd7afa04b9e81550e327a0234c3f4568d10f9)
returned NimBLE ENOMEM6 before HCI: single host ACL capacity was exhausted.
Blocked0, binding ready1; diagnostic retained ownership as designed, ACL kept
advancing. Source analysis identified the host capacity check; corrected trial
above reached the native allocator. This was a test-design failure, not native
allocator or RF instability.

Full host gate passed, including immutable identity changes, barrier failure,
state publication during the barrier, stale-generation stop receipts, wrong
owner/ISR, one-use admission, expiry and contradictory stock results. Native
work is mocked in these tests. Hardware result qualifies the unstarted scope
and reject-only shadow only; actual ACL/BIS radio overlap remains untested.

Final unlimited image SHA256
961309b014e51504db965506b568d6e839e9a479759b57bbddd9e8c64e094540
built and flashed with radio-scope support ON but all ACL diagnostics OFF;
normal idle guards remain. Four linked-controller checks passed. Short playback
capture:2000valid/BIS, lost0/0, recovery4/2, decode_errors0, PCMpeak1963,
SDUinput/outputdrops0, I2Sdrops/errors0. I2S underruns rose1->2 early in this
capture and stayed2 through its end; do not characterize this as zero-underrun
playback. No observed panic/assert/watchdog. Serial closed.

## 2026-10-18 — Passive shared RX ring and exact free context

C3v0.4, same pinned IDF/controller and Debian MT7925. Default-OFF probe records
before/after native check/free using a fixed64-record ring. It never writes
descriptors, calls free independently or changes the activity argument. Native
mapper188 is verified40000ccc and cached in task context. Trace functions and
their range helper were checked in IRAM; an initial flash-resident range helper
was corrected before the first flash. Full host gate passed.

First passive image SHA256
c8c80f961e904ed7a569b390b7015bab678f1a09a72ff42f8ea8ba8a43eb74cc:
4s BIS cleanup clean1, then Debian ACL. Sampled804positive checks and796frees,
all observed frees advanced once, bad0, activity mask1ff. Dropped9949 trace
records: this is sampled evidence, not a complete packet accounting.

An extra-check candidate SHA256
de101e9ee1d5a799731c4d8aff4df9968e57592f9224af54577c480c6c028c08
stopped once at constructor step8 (arbiter insert returned nonzero), status12,
owner retained, no panic/assert/watchdog. No extra-check trial had run.
The same binary passed clean1 after a hardware reset/reflash; no ownership was
force-released. The exact scheduling conflict/timing cause remains UNKNOWN;
this retry is not a fix for it. The extra-check prerequisite env+257!=0 was
never observed for eligible descriptors, so trials remained0. Removed that
unexercised path instead of changing the native flag.

Final passive/owned-free image SHA256
9978d57d2f7efc11e3f56b6f683ee1bf0fb6cbaa38ebc366fbd49bf20964a7d5:
new exact callback/token/cursor free receipt guard; clean4s retirement, checks1,
rejected0, retired stop completed1/bad0. Before shutdown:398valid/BIS, lost0/0,
decode_errors0, I2Sunderrun1. Final shutdown totals401/400 valid, lost4/5 and
I2Sunderruns9 include the bounded stop/drain; do not use as steady loss rates.
Following ACL handle/nativeID2 counter7..362, peer disconnect531. Sampled910
positive checks and910frees, moved910, bad0, maskff, dropped4560, no positive
sample with refill disabled. BIS and ACL were sequential, not simultaneous.
No observed assert/panic/watchdog. Host tests verify foreign callback, wrong
callback token/cursor, null pool, retained claim and EOF FINISHING acceptance.

Final unlimited image SHA256
bace7c8c08032e27ecd351f5ecb93f132d25f230414f811ad18b863e43d6b14a:
ring probe OFF, ordinary ACL diagnostics OFF. Final target build, full host gate
and four controller link checks passed; free-context predicate is in IRAM.
Short regression1799valid/BIS, lost0/0, recovery7/2, decode_errors0,
PCMpeak1094, SDUinput/outputdrops0, I2Sdrops/errors0; startupunderrun1 remained1.
No observed panic/assert/watchdog. Serial closed. No overlapping ACL/BIS RX.

## 2026-10-18 — Insertion floor, native recheck and owned drain

C3v0.4, pinned IDF fff9895c82d744c7237be8847347bdd1b07c6643/controller51d9dfd,
same controller archive/ROM identities as above. Fixed insertion trace image
393595b6c32002c363c03f22f138cd206e328bcdac6c733c0f511aed84c8b078
completed clean1: live programming delay3, first lead16193HUS, next seven
3001..3022HUS, result0. Native reference adds3*625+1000=2875HUS. The previous
startup floor2500HUS was below that reference. This does not retrospectively
identify the exact earlier constructor refusal.

First bounded native-recheck image
b40d7fb02be4aa3006b8645c9cbf1ca00b08f8b88c5f97557dda71a77aa7d2a2:
installed fixed-pool/list-pop/mapper targets qualified. Eight trials on IDs
0/1/3/4/5/6/7/2 returned0 for a different ID; all sampled consumer, producer,
head/status/tag fields unchanged. BIS retirement clean1 and subsequent ACL
continued; no observed panic/assert/watchdog. IRQ only, at most one call per
activity, no descriptor free/store or forced native flag. Normal native refill
is allowed; this is not a side-effect-free API claim.

Combined startup5000HUS floor + owned-drain-only retirement + diagnostics image
1e7012e2bd3a011fb14b96bf94b6ae405d35d1ef2ae28d6df90c5e27e9db224a:
first insertion margin9478HUS, next seven2999..3018HUS, raw result0. Native
retirement checks1/rejected0, retired stop completed1/bad0, cleanup clean1.
Before stop398valid/BIS, lost0/0, decode_errors0. Post-stop totals402/401 valid,
lost2/3 and I2Sunderruns25 include verbose insertion receipts while the radio
has stopped; these are not steady playback statistics. Subsequent ACL2 counter
2..289, peer disconnect531. Eight foreign-ID receipts again result0 and unchanged
sampled fields; passive926positive checks/926frees/moved926/bad0/dropped4580.
Control activity8 received no eligible packet; it is not trial-covered. No
simultaneous ACL/BIS RX was attempted. No observed assert/panic/watchdog.

Full host gate passed after correcting the timing helper's target-only IRAM
attribute for native-host fixtures. Tests cover equality, old-vs-startup floor,
negative lead, multiple event skips,28-bit wrap, invalid fine/coarse/minimum and
ambiguous half-wrap with output preservation. A duplicate forward-declaration
IRAM section attribute was corrected before flashing the owned-drain image.
Target build and four linked controller checks passed. Recheck, timing helper,
owned drain and insertion observer were verified in IRAM in their target builds.

Unlimited image SHA256
2f22f282c8a655d94abe380dbceae87f597241682f9c6db0eb22aeff5873335b
built/flashed with insertion/ring/recheck and ACL diagnostics OFF. Final short
regression1799valid/BIS, lost0/0, recovery23/17, decode_errors0, SDUdrops0/0,
I2Sdrops/errors0, startupunderrun1 unchanged. PCMpeak0 in this capture (source
silence); this is not an audible-content test. No observed panic/assert/watchdog.
Four linked-controller checks passed. Serial closed.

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

The30-second capture showed I2S drops/errors0 and underruns1 during playback;
stopped summary underruns11. Source PCM peak was0, so this run does not certify
audible quality. Shutdown buffering/SDU tails remain distinct from reservation
ownership success.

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

## 2026-10-18 — Native ACL duration calculation audit

CONFIRMED static: recovered base and ECO reservation writers, getter and
preference setter data flow. On getter byte+21==0 the ECO wrapper recomputes
duration and enforces2500HUS(1250us), so a smaller base preference need not
reduce final occupancy. This is software policy, not a hardware impossibility.
Active runtime branch/raw inputs remain UNKNOWN. No native writes, new ABI,
guard changes, flash or RF test. Hardware/source access remains unavailable.
See [evidence and next observation](reverse_engineering/acl_reservation_duration.md).

Validation for this documentation-only step: full receiver host gate PASS;
`git diff --check` PASS. Target sources unchanged; no new firmware build or
hardware qualification claimed.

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

## Pending: one actual BIS opportunity with ACL

The diagnostic build and receiver host gate pass. Added guard tests cover
wrong-task/duplicate publication claims, refusal to abort while claimed, and
release only after a modeled retirement receipt. No actual BIS+ACL result yet:
C3 USB absent; experimental image not flashed. See
[bounded hardware procedure](reverse_engineering/acl_bis_single.md).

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


## Leased RX-record staging across controller batch (2026-10-22)

CONFIRMED on C3v0.4 with dirty pinned IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd:
new default-OFF C3_CIS_RE_ACL_CONTROLLER_STAGE reuses the existing audited
sparse staging code under the explicit-map constructor lease. It stages the
seven free records at2/3/8/4/5/6/7 before controller publication, then restores
only after all no-radio nodes retire. Exactly14 previously qualified halfword
offsets per record are written. Whole90-byte records are verified, preserving
identities and opaque fields. Template0 is read/verified but never written.
Source0's freed advertising data is projected into an RX-shaped component RAM
image using the existing builder/pinned value queries. Synthetic AA/CRC/channel
values are diagnostic only, not a live BIG plan. This projection is NOT proof
of a complete radio-ready constructor. No programmer, MMIO or RF stores occur.

Staging scratch (observation/source/requests/patches/projection) now uses fixed
owner-only component storage; it is serialized by the existing allocator scope.
Object prologues show staging48bytes, observer32bytes, backing_read304bytes;
these are individual compiler frames, not total stack/WCET qualification.

42-second capture with DebianMT7925:
- ACL connected8115ms; lease acquired/stage_ok1 at8180ms;
- batch planned/called/accepted/retired7f, fault0 at8202ms;
- all records verified/restored and lease released8279ms;
- ACL held until requested disconnect27859ms (~19.7s); no observed assert,
  panic/watchdog/reset, retained lease or ownership fault;
-20 reported checks cost40143..78078cycles (250.9..488.0us at160MHz);
 sampler/logger minimum free stack856/808bytes. Controller stack unqualified.

Full receiver host gate and staging-ON/OFF target builds PASS. The host gate covers
pure record projection/validation and scheduler logic; native stores/restores
are qualified by this bounded hardware run, not host substitutes. Stage failure
retains the allocator guard; failed restoration cannot release it. Other native
staging diagnostics must be OFF. No normal two-BIS+ACL guard or public API changes.
Firmware SHA2563e9bf6523623a568cb0f3092ad73a4999713b130eac9588dfac01c69ed2c575b;
serial aea86aa71a56d517ad9642b5c6cd30bada1343df6dbad90943fd2c2c1a88a921;
Debian6b2f39f0570ce97f6eb19a1b3941fce26d0afecd5c8a1dcbc3d3cb99675cf6c4.
Logs/images remain outside Git. Diagnostic installed, all nodes retired, records
restored, lease released, serial closed and Debian disconnected. No playback
restoration. Next qualify one packet-programmer entry and exact native queue
retirement using the existing ACL-preserving one-event RX machinery, before
attempting a complete batch. Actual reception in this new path is UNKNOWN.


## One controller-boundary RX programmer event with ACL (2026-10-22)

CONFIRMED on C3v0.4, dirty pinned IDF
fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd:
default-OFF C3_CIS_RE_ACL_CONTROLLER_RX now uses only slot0 under the explicit
constructor lease. It requires controller staging and excludes the other single
RX diagnostic. All seven records are staged but only activity2 is programmed;
other native nodes are not inserted. The conservative complete modeled event
still bounds admission before the concrete guarded ACL anchor.

The component reuses c3_acl_bis_single's recovered eight-word programmer array,
activity2, token/callback identity checks, native push/remove calls, GPTimer stop
and programmer-end wrapper. Node reservation2300HUS, programmer duration2000HUS,
native RX-window setter(1000+37)/2, deadline budget900us. These are configured
budgets, not measured on-air durations. PHY projection1004 is the existing2M
RX constructor; synthetic AA/CRC/channel come from the staging test, not BIGInfo.
No TX is programmed. The only MMIO write is the already qualified owned-event
end request at60031000 bit26, guarded by active-node and queue-head identity.
Programmer push and matched native end dispatch are bracketed in the observed
lifecycle epoch. A shared mux protects frame/deadline work; ISR callbacks write
fixed compact state only. GPTimer setup/teardown allocates/frees in the normal
owner task before/after publication, never in controller callbacks or ISRs.

The end hook requires the common queue-retirement predicate: valid1->0,
consumer+1 modulo16, unchanged producer, count-1 and consistent before geometry.
Own active object must be absent and the global end-request bit cleared. Only
then does the node become RETIRED. Owner task disarms/deletes the timer, restores
backing and releases its lease. Qualified RX counters74/76/78 may advance on the
first record; opaque86 may preserve its previously qualified0/0100 transition.
Other unexpected record changes prevent restoration/release. Unexpected packet
status2/error callbacks latch fault; this diagnostic does not drain payloads,
reuse state or guess descriptor ownership.

First attempt stopped BEFORE native insertion: called/accepted00, state5 after
the final publication-lead check. No programmer event ran; staged records/lease
were retained until reboot. Initial synthetic lead5000HUS was increased to
5500HUS (250us extra) without changing the minimum3075HUS or ACL guard. This is
a bootstrap margin correction, not an RF/hardware failure. The original image
and capture are retained outside Git:
image0869a3749399a5b4efda6e80d13e0e834a48be44fb71b54e75f10aa1ef42e35a;
serial6af142de6073f66ea8cf9d56f5ff8b9f1e3850f7c7e90d6599982d7626af7ccc.

Two subsequent boots passed one programmed RX event each, without node reuse.
Final39-second capture with DebianMT7925:
- published1, EOF1, retired1, fault0; one frame callback status0, removal0;
- one deadline alarm and one owned end request;
- planned/called/accepted/retired01; publication lead3513HUS;
- active own->0; empty queue000909->000a0a after the exact pop;
- all records restored and lease released; ACL held~19.45s, requested disconnect;
- no observed assert, panic, watchdog/reset, HCI corruption or retained lease;
-20 reported checks42923..66080cycles (268.3..413us at160MHz), not WCET;
 sampler/logger low-water832/836bytes. Controller/ISR stack still unqualified.

Full host gate and RX-ON/OFF target builds PASS. Host gate covers pure queue,
deadline, record and mailbox logic; it does not emulate the new native RX path.
Hardware confirms publication/end/retirement, NOT receipt of a valid PDU.
No matching payload was copied or decoded. Precise physical receive-window and
end latency have not been measured here. This is not continuous BIS+ACL playback.

Final tested firmware SHA256:
26331f44521870f0576ea0e0b1a207a55d4f8536d084648931427b23ec5eac30;
serial167cf69c7f3b93da2c054936d8baf1442d3a79ee87cfe2166c0191b0ee4cdf01;
Debian4fc6fe6b5062b4639fe99f1d9045a3d0b7908df6c97d5899d8ba457f89b0fa26.
Previous passing revision image0d69a03d326c7bbb62eb5c91121c35ceae5aa25f5710a8d25b24293832e1cb25;
serial1f6fba33cf63333bcd158770900113aa21f95c236682bba2c66c42317dd7c490.
Logs/images outside Git; diagnostic stays installed, quota exhausted, timer
retired, records restored, lease released, serial closed, Debian disconnected.
Next: attach a real BIS plan and qualified activity-specific descriptor drain,
receive one known PDU with ACL intact, then expand to repeated/two-BIS events.
Official API and normal playback admission remain unchanged.


## Real BIS packet through controller boundary with live ACL (2026-10-22)

CONFIRMED on C3v0.4, pinned dirty IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd:
new default-OFF C3_CIS_RE_ACL_CONTROLLER_BIS selects one real subevent from the
existing BIGInfo candidate. A diagnostic owner task in the example acquires PA,
cancels acquisition and invokes the existing clock-correlated stock reset
BEFORE starting connectable advertising. No reset occurs with ACL active.
Cached source information is immutable and limited to15s after publication;
this is not periodic refresh/reacquisition during playback.

Controller preflight now explicitly accepts one pending BIS request as well as
the unchanged canonical seven-job model. Unit checks cover one-job admission,
already-published refusal, insufficient lead, guarded ACL overlap and clock wrap.
The actual request carries BIS/copy/payload counter and target time; controller
recomputes the candidate from immutable source data and requires exact counter,
BIS, copy and packet-start agreement before setting activity2 AA/CRC/channel.
The already-held constructor lease plus complete first-record readback precedes
those five qualified halfword writes. No copied H4 addresses or invented native
layout is introduced. Native publication remains inside the guarded controller
boundary with exact queue retirement and allocator ownership retained on failure.

The activity-specific RX drain is reused from the previously qualified single
BIS test: at most10 descriptors, activity tag2 required before any free, checked
cursor/buffer mapping/ranges, raw low error bits checked before copying. One
payload of at most200bytes plus its20-byte descriptor is retained in static
storage. Foreign/malformed ownership latches failure; oversize owned packets
are counted/dropped without overflowing the copy buffer. No decoding, logging
or allocation in the ISR. Normal-task logs snapshot mutable counters; payload
bytes are logged only after clean retirement. One real-event budgets: node3000
HUS, programmer2600HUS, deadline1100us, packet anchor250us after RX start. These
are configured values; precise physical timing has not been measured here.

Source-profile correction: nRF advertises transport maximum PDU AND SDU251,
while BASE and actual packets are100-byte LC3/48kHz/10ms on each of two BISes.
Initial guards incorrectly equated those maxima with the200-byte capture limit,
so two startup runs refused before ACL advertising/RX. The native272-byte pool
supports that declared capacity; copying is still capped at200 and oversized
packets are rejected. This does not implement251-byte application SDUs.

The first real run received100bytes with no raw packet errors, exactly matching
the nRF's compiled LC3 silence frame (payload SHA256
 d604da6bd17af07478ad38f3140d64c4cfeead441b8252556b914545b26836c1).
The temporary host sender used the wrong USB CRC scope, so its tone records
were refused and nRF correctly fell back to silence. Correct CRC is CCITT-FALSE,
initialffff, over sequenceLE16 + left100 + right100, EXCLUDING the4-byte BIS1
magic, followed by CRCLE16. No nRF firmware change/DFU was needed.

Final32-second hardware run used the existing nRF two-BIS broadcaster, host-fed
known LC3 tone frames, and DebianMT7925 as ACL central:
- one packet, raw errors0, copied100; event2735/payload_count6752943;
- payload SHA2567123fba56a5e6af81b498e8d11239bc4aef58f575770b980a781e3721a372fa5;
  exact match to supplied tone input (all100 settled source frames are identical);
- source USB valid counter advanced; CRC_errors stayed11298, rather than
  increasing as in the incorrect-CRC tests; source_sent records3000;
- published1, EOF1, retired1, fault0; two frame callbacks (RX then EOF),
  removal0, one deadline alarm and one owned end request;
- planned/called/accepted/retired01, insertion0, publication lead15625HUS;
- own active pointer cleared; exact empty queue transition000000->000101;
- records restored, timer retired, lease released; ACL connected8876ms until
  requested disconnect25160ms (~16.28s); no observed assert/reset/watchdog fault;
-9 reported checks9041..89248cycles (56.5..557.8us at160MHz), not WCET;
 sampler/logger headroom832/656bytes; periodic logger488bytes. Source task4KiB
 static; its stack and controller/ISR worst-case stack remain unqualified.

Payload/index caveat: both source channels carry identical test frames, so
payload identity alone cannot distinguish BIS1/BIS2. BIS1 attribution here rests
on the selected derived radio identity/channel plan. This is one known packet,
not stereo reception, continuous playback, sequence validation or a loss rate.
No official ISO callback/backend or normal playback admission was changed.

Full receiver host gate, BIS-ON/OFF target builds PASS. The existing unused
receiver_service_entry warning remains in this identity diagnostic profile.
New tools/check_controller_bis_capture.py validates payload against externally
supplied raw frames, ACL bracketing and clean queue/backing/lease receipts.
It passed the real capture and rejected a deliberately corrupted expected frame
file. Neither host tests nor this checker emulate native packet reception.

Final tested firmware SHA256:
36dc218f23cbcd8450594c934deb9c677844b2fb431a355d084c9b661ca49e8f;
serial362c8f1ad3d395486990dc433853a20a81cd57f64633ece4e817e0cafede76a0;
Debian8cc52e9540dc2a8ac4edd79681034fddd8cf7f6bb0c0a5eda1388b07e0778530;
nRF/hostcb1ed8c99394aa71dbd8288c3b6caad636e8ca3fed162fd6f5250d929441772b;
external tone frames5ab19e36aeddeb598e7d657095f5f324c1667d586d5c5da80c10717817011382.
Silence-run image92e39903130f38ffab9e8f3d5ef6f3e93f9a7ad68808c9137718a7e8855b51e7;
serial300e6dc5426d326158debfcb96667bdf3885550c3b05a94271c7b9d948c5687a.
Vendor input, logs and firmware excluded from Git. Diagnostic remains installed,
quota exhausted, resources clean, serial ports closed, Debian disconnected;
no normal-playback restoration. Next qualify repeated real-event publication
and source timing refresh, then connect the existing SDU/ISO delivery path and
extend to two-BIS opportunities alongside ACL.


## Seven real controller-boundary BIS events with sparse clock feedback (2026-10-22)

CONFIRMED software path on C3v0.4 / pinned dirty IDF
fff9895c82d744c7237be8847347bdd1b07c6643 / controller51d9dfd:
default-OFF C3_CIS_RE_ACL_CONTROLLER_REPEAT extends the real-BIS diagnostic to
seven sequential events under one explicit-map constructor lease. Each uses a
different preallocated132-byte native node; native arbiter nodes are NEVER reused.
The fixed programmer array/activity2 backing and one enabled GPTimer are reused
only after exact queue retirement, module report acknowledgment and fresh checks.
The timer is allocated once before first publication and deleted after final
retirement; no rearm allocation is added to packet/controller/ISR paths.

Rearm disarms the alarm and refuses if the previous object remains at the
observed native pending/active/secondary pointers, any valid queue entry still
uses the module's private frame callback, or the one deadline alarm has not
completed. The owner task verifies/restores backing, rearms fixed module state,
then stages the next record under the same retained lease. Each programmer token
increments; prior payload counter prevents targeting the same ISO event twice.
Uncertain retirement, changed backing or rearm failure retains ownership and
stops submission. Logger acknowledgment uses release/acquire atomics before
payload/programmer storage can change. Receipt storage is distinct per node.
Source-cache expiration prevents further events but no longer prevents final
cleanup after a verified retirement. These are bounded diagnostic receipts,
not proof against unobserved alternate native allocators or arbitrary stale IRQs.

Initial untracked43-second run:7/7 events published/ended/retired with no ownership
fault, but only2/7 targeted events copied packets; both100-byte packets matched
the known source. Remaining five had no descriptors, not CRC failures. Decoded
packet timestamps were only39/26HUS (19.5/13us) after their RX starts instead of
planned500HUS (250us), approaching the window's early boundary. Their24-event
separation suggests~27ppm relative drift, but two observations alone cannot
identify a particular crystal/IP cause. No broad RF loss rate follows from this
sparse phase test. Untracked image/capture SHA256:
03bf60bd111666f5765e85bdae95d40c16a01a59a8d4923383ae068b269ee6a1 /
0e9aa0443d9408c5c6ff3a12bf42a0af24bb0823a255d8152520d3598048aee7.

Added task-owned feedback using the same qualified descriptor timestamp decode
and PHY synchronization correction as c3_acl_bis_single. Acquisition recentres
the measured packet at500HUS after RX start; later sparse observations retain
the existing400us residual/applied-correction guards, accepting a full bounded
correction per sparse observation. The normal player's existing1us-per-packet
slew is unchanged. Corrections shift only predicted controller anchors, never
a hardware clock/PLL, RF calibration or RTOS clock. Both owner planning and
controller binding use the same immutable-source shift; published packet's
applied correction is retained for feedback. New pure clock tests cover initial
recentering, sparse drift, duplicate/stale counter refusal and16-bit wrap;
all previous continuous-clock tests still pass.

Final43-second nRF52840 tone source + DebianMT7925 ACL run:
-7/7 targeted events each copied one100-byte packet, raw errors0; every payload
 matched the known LC3 tone exactly (SHA256
 7123fba56a5e6af81b498e8d11239bc4aef58f575770b980a781e3721a372fa5);
-payload counters6884100/6884125/6884224/6884325/6884425/6884525/6884624;
 these gaps are intentionally unscheduled events, not measured packet losses;
-selected copies1/1/1/1/1/1/3, channels31/23/16/29/33/9/9. One valid channel31
 packet is confirmed; channel32 and per-channel long-run yield were not tested.
 The third-copy selection does NOT prove first-to-third retransmission recovery;
 only one opportunity was submitted per selected ISO event;
-six phase observations accepted, rejected0; first133HUS recentred with -367HUS
 correction, subsequent residuals487/448/444/448/447HUS and final -593HUS shift;
 approximately26..28us/s drift in later observations is consistent with the
 clock-drift explanation. This is not a calibrated oscillator measurement;
-planned/called/accepted/retired7f, seven distinct native node receipts, no fault;
 six in-place timer/programmer rearms, records restored and lease released;
-ACL connected8087ms until requested disconnect35924ms (~27.84s); no observed
 assert, panic, watchdog reset or HCI corruption;
-10 reported controller checks46384..96440cycles (289.9..602.8us at160MHz),
 not WCET; sampler/logger headroom832/640bytes, periodic logger488bytes.
 Source task/controller/ISR worst-case stack remains unqualified.

Full receiver host gate and repeat-ON/OFF target builds PASS. The capture checker
now requires distinct clean node receipts, clean completion per event, monotonic
planned payload counters, ACL bracketing and every copied frame matching supplied
external input. `--min-events 7 --min-packets 7` passed; corrupt expected source
was rejected. These tests do not emulate native RX or measure a continuous
stream loss rate. The source sends identical test frames to both BISes, so
payload comparison alone does not distinguish BIS1/BIS2 or sequence order.

Final tested firmware SHA256:
e1f8033f0ce2972bca7c561106c178a5cc783611a3b32116b89985994a685179;
serial0ae1a96b7fdd50d30c6b4a8dcded9547bfe2132a9a32a00df747774d62a042ab;
Debian1389fede75b7d04c08745ebbe04decee0c1ddee9740f4e21a926f0d9bc956b82;
nRF/hostfc245a2111f1e026433b5c5877e0b828c006b09fe1e90039cdcfffdbf117ef51.
Raw artifacts remain outside Git. Diagnostic remains installed, all seven nodes
retired, timer deleted, records restored, lease released, serial ports closed
and Debian disconnected. No playback restoration.

LIMIT: planning/reporting is deliberately task-paced (~one report per second),
source cache limited15s, node quota7. This is repeatability/feedback evidence,
NOT continuous audio, every10ms admission, live PA refresh, two-BIS reception or
normal official ISO backend delivery. Next qualify reusable native-node ownership
and a faster event-planning handoff, then source refresh and SDU/ISO delivery.

## 2026-10-22 — Distinct BIS1/BIS2 payloads with live ACL

Environment unchanged: ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643
(dirty pinned installation), controller51d9dfd, C3v0.4, nRF existing two-BIS
48kHz/10ms/100byte source, MT7925 Debian central. Added optional controller stereo
selector; no new native ABI, MMIO field or structure offset. One existing timer,
seven distinct native nodes, original ownership/epoch/retirement guards retained.
No audio decoder or I2S was started in this diagnostic.

Host supplied tone on BIS1 and known LC3 silence on BIS2 through existing USB
records, correct CRC excluding four-byte magic. All seven requested receives
copied100bytes with bad=0, published/EOF/retired=1, fault=0. BIS1/BIS2 order
1/2/1/2/1/2/1; channels32/2/15/22/11/3/14; all first-copy selections. Planned
payload counters6974217/6974321/6974427/6974521/6974622/6974727/6974824.
These gaps are intentionally unscheduled, not packet losses. Distinct AA values
60a8bed1/9c9ebed1 and payload bytes matched the corresponding sender channel.
Clock observations6 accepted,0 rejected; final software correction-567HUS.
ACL connected6444ms, requested disconnect34281ms reason531; clean final lease
release and backing restoration, no observed controller assert/watchdog/reset.
Logger/sampler minimum free stack656/832bytes, periodic logger468bytes; not a
worst-case stack qualification.

Full receiver host gate PASS. Stereo-ON target build/flash PASS. Capture checker
with `--bis2-frames` and minimum7events/7packets PASS; reversed expected left/right
files fail. Previous mono capture still PASS. Stereo/repeat-OFF build checked
separately. No raw artifacts added to Git; serial ports closed, central disconnected.

Installed tested image SHA256:
8ad32c3573a60c6a3044a16e8b05feffe686941c8a5821ee128e746e34661f8c
Serial capture: c1e37aaddf236fb50e4237423b68111fb778d740e6ba066fdb3d737f5f5abe30
Central log: c963d7404db9e7aab90677fa77d5cb39f9ede6c0109293453836a9b24afbc012
Source log: b30d64a08131662cbc707b49135744fd105fe49b6550c3356114a669d2e44063
Payload SHA256 BIS1:7123fba56a5e6af81b498e8d11239bc4aef58f575770b980a781e3721a372fa5
BIS2:d604da6bd17af07478ad38f3140d64c4cfeead441b8252556b914545b26836c1

CONFIRMED: both radio/payload identities work independently under live ACL with
shared BIG clock feedback. UNKNOWN: continuous paired stereo under this backend,
per-interval admission coverage, long-run clock drift, node reuse, audible quality.
This does not establish that every pair fits alongside every ACL anchor. Next:
decouple receipts from UART, qualify reusable node lifetime and paired admission,
then connect the existing stereo SDU/ISO/player path. Diagnostic left installed;
no playback restoration between experiments.

## 2026-10-22 — Buffered receipt handoff and one qualified native-node recycle

Pinned environment unchanged: IDF fff9895c82d744c7237be8847347bdd1b07c6643,
controller51d9dfd, C3v0.4, existing nRF two-BIS48k/10ms source, Debian MT7925 ACL.
Two hardware experiments, with the same left-tone/right-silence source and no
nRF firmware changes:

1. Buffered receipt path: seven matching100byte packets, both BIS identities,
   all native receipts clean and final release=1. Six owner rearms occurred at
   6788..7289ms while the first buffered payload dump began7725ms (an initial
   receipt could be logged earlier). This confirms payload UART is not the
   per-event gate. Several targets remain100ms apart, and one later target was
   delayed; this is not10ms throughput. Capture checker PASS7/7. ACL6666..34309ms,
   requested disconnect. Logger/sampler minimum free640/832bytes, periodic484.
   Serial SHA:fdd0d406b8dca7c4793b0c1c7fd3321a720430dc6d11cf4ac70b94697206c3d3
   central:c8c265c512a3a8de0e8508899bb59dec2c56937454ac148f5ade8e20fca221a0
   source:fa36b0dd48e72c9ff2e4a833fb409dbd2eae4ca9641f393bd54ee222c80508ba

2. Optional single recycle: eight matching100byte packets, identities1/2/1/2/1/2/
   1/2, channels26/27/35/5/14/13/28/28, selected copies1/1/3/1/3/1/1/2. These are
   selected opportunities, not retransmission recovery. Packet counters7056760/
   7056781/7056799/7056859/7056879/7056929/7056940/7056950; gaps were unscheduled.
   Node0 at3fc9ffd8 was first programmed(19982,457), retired with queue000b0b->
   000c0c, then after log acknowledgment/reference checks programmed(26077,283),
   retired with000909->000a0a. Seven clock observations accepted,0 rejected,
   final correction-383HUS. Final backing restoration/lease release passed.
   ACL6779..34031ms (~27.25s), requested disconnect reason531. No observed assert,
   panic, watchdog/reset or HCI corruption. Logger/sampler free736/832bytes,
   periodic logger372bytes: observed compact headroom, not WCET/stack proof.

RX reports copy payload and metadata to eight static slots in normal owner task
only after clean retirement; fault reports never authorize rearm. Sixteen static
preflight records archive controller results before mailbox reset. Acquire/release
indices publish immutable records; full storage stops progression. Controller and
ISR callback work unchanged. Raw receipt acknowledgment flags now atomic. Recycle
requires all seven old nodes retired, old node0 receipt consumed, no matching
pending/active/secondary pointer or module programmer callback, plus current
rearm's existing alarm/queue/retirement checks. No native list reset or forced
ownership release, no new ABI/layout/register guesses. Exactly one reuse only.

Capture checker PASS8/8 with `--allow-single-recycle` and distinct BIS2 expected
frames; default no-reuse mode rejects it. This mode requires attempts0..7, eight
clean native receipts with exactly one duplicated slot0 and one qualified reuse
marker. Previous seven-event buffered capture still passes default checks.
Full host gate and buffered/recycle ON/OFF builds checked. No audio decoder/I2S
was started; no continuous stereo coexistence claim.

Tested installed image1960010bb0a5ae5c584c21ec6f980f6acef81aa1ae00ff3fbcc87ae1dff6cbfd
serial19bc4e81a6f9adb9595f2b5b33ef687bc912ad6314af4a49789c6c1616e46f22
centrald14774ebedf00eabe0de0e916b02193a9116b836b6a05cd0b6aa4dbd6106c93f
source09d9e00abc50b461d2bce43287ed12e36484a69a1a208444d00f6271bbed7923
Raw artifacts stay outside Git. Diagnostic remains installed; no normal playback
restoration, serial ports closed, Debian disconnected. Next repeated safe cycling,
controller-paced paired admission and ISO/SDU delivery, then audible stereo+ACL.

## 2026-10-22 — Repeated controller loop connected to stereo LC3/I2S with ACL

Environment: ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643 (dirty installed SDK),
controller51d9dfd, C3v0.4 at160MHz, power management disabled, existing nRF two-BIS
48kHz/10ms/100byte-per-BIS unencrypted source, BN1/PTO0/NSE/IRC3,2M PHY. Sender
transport maxima251 remain distinct from actual100byte payloads. The example uses
known BIS1=left/BIS2=right assignment; no arbitrary BASE/profile negotiation claim.
Host USB fixture supplied tone left, LC3 silence right, with CRC excluding magic.
No nRF reflash, RF/PHY/calibration changes, coexistence-slot patch or controller
reset while ACL active. Existing board I2S WS1/BCLK2/DATA3,GAIN4 low(+12dB), PCM unity.

### Implemented loop and failures corrected

- Owner retains constructor map2/3/8/4/5/6/7, reuses seven132byte native nodes,
  and reuses one private timer. Old native node state must be retired; pending,
  active, secondary and programmer callback references must be absent. Shared
  admission closes before idle timer teardown. Uncertain ownership is retained.
- Planning is now in the existing native controller poll, after forwarding stock
  scheduling once. Two fresh ACL snapshots/epoch, concrete next-ACL protection
  and full backing preview precede publication. No speculative next-ACL projection.
- First prototype made no successful submissions. A stage counter isolated a
  real software error: the model generation stayed1, so load correctly refused
  subsequent requests. Fresh generation per load fixed this. Earlier host source
  cache near expiry also limited the first probe; no hardware impossibility follows.
- A4000HUS planning-lead prototype latched the software node fault before any
  successful receive; original raw failure receipt was not captured. Insufficient
  remaining setup lead is LIKELY, not confirmed. Conservative6000HUS restored
  operation; final early-end profile uses5000HUS with unchanged3075HUS final
  publication guard and multiple clean thousand-event tests. No observed panic,
  watchdog/reset or HCI corruption in these tests.
- Without explicit wake, ~410selected events/20s yielded205/204good channel
  packets; output2006frames but no exact complete stereo pair. This exposed
  controller-task wake cadence, not a demonstrated power/PLL limitation.
- Native no-payload event0 task post bypasses allocator/queue and gives the
  existing scheduler semaphore. Active `libbtdm_app.a` table-dispatch evidence was
  checked separately from flash-only direct-call bodies; see the wake note.
  Owner-only call, no HCI command or offload callback registration. Semaphore
  gives may coalesce; counted calls do not imply distinct successful admissions.
- With explicit wake:1951selected,976/972good,0/3missing,2001outputframes,
  183complete pairs,1026/1029PLC; clean teardown. With packet end and owner
  notification:3208selected,1600/1603good,4/1missing,2001outputframes,
  1355complete pairs,401/398PLC at48.75ms ACL. These are staged experiments,
  not independent loss-rate studies.
- Early end requests the already qualified bit26 only after active object/token/
  queue identity checks and a copied valid packet. Exact native EOF/pop and cleared
  bit are still required. Zero deadline alarms permit rearm only with one recorded
  packet-end request. Missing packet retains the1100us deadline. ISR callbacks
  only copy bounded data/change compact state/notify; never decode/log/allocate.

###300ms control ACL and stereo output checks

Player requests interval240*1.25ms (300ms), latency0 and at least4s supervision
through normal GAP. MT7925 accepted status0. This trades control responsiveness
for capacity; shorter intervals remain less qualified. The controller is not
silenced or replaced. Static normal-task sink copies packets to32owned input
slots. A separate priority4 worker pairs exact39bit counters in16slots, starts
with40ms local jitter delay, renders10ms frames and applies independent LC3 PLC.
Existing I2S writer stays priority6; owner8; native BLE priorities unchanged.
Local arrival-based jitter delay is NOT a negotiated BAP/ISO presentation time.

Two checks of the300ms profile:

| Receipt | First300ms run | Final idle-cleanup build repeat |
| --- | ---: | ---: |
| Selected RX events |3858|3870|
| Good packets BIS1/BIS2 |1929/1929|1934/1935|
| Selected no-good opportunities |0/0|1/0|
| Rendered stereo frames |2001|2000|
| Complete same-counter stereo pairs |1906|1871|
| Rendered valid channels |1929/1929|1933/1934|
| PLC L/R |72/72|67/66|
| Output drops/decoder errors |0/0|0/0|
| Native/PCM/codec clean shutdown |yes|yes|

The difference between received and rendered valid counts can include accepted
packets beyond the final output deadline. Missing rendered frames include
unscheduled opportunities and shutdown tail;3.35..3.60% PLC is NOT RF loss rate.
The final repeat logged3870exactly guarded admissions,3962wake calls/errors0,
4165controller checks,3869packet-end requests. It rendered4000channel frames,
all PCM frames consumed. Three generated-silence writes occurred when the task PCM
queue was empty, then the count stayed stable; these are not measured hardware DMA
starvation. Decoder wall-time max11174us includes preemption and exceeds10ms in
this run; fixed PCM buffering absorbed it with zero output drops. This is not a
WCET/latency qualification. Worker free stack2484bytes, periodic logger488bytes;
owner/controller/ISR worst-case stack not fully qualified.

Final repeat: ACL10149..34450ms, radio lease release30187ms, output/codec close
30274ms. No controller assert/panic/watchdog/reset or observed HCI corruption.
It stopped after20seconds and preserved the ACL until requested disconnect.
Prepared-idle cancellation is implemented with closed admission/no native node or
module programmer references; this specific idle-timeout branch was not exercised
by the successful streaming runs (which stopped through normal retirement).

Host tests: full receiver gate PASS; ASan/UBSan pairing checks39bit wrap, duplicate,
stale/future bounds and independent data; target feature ON/OFF builds PASS.
`tools/check_controller_stream_capture.py` passes both300ms captures with default
3800events/max5%PLC thresholds and rejects a deliberately changed output-error
receipt. It validates lifecycle/counts, not perceived quality, source byte identity,
RF loss or long-run stability. Logs/vendor frame fixtures remain external.

Tested final installed image SHA256:
afabe2ff26b5360cbc701314e84466defcda03ae0a99a6875aa938ebdbc46ef8
Final-repeat serial7d177ff906730aea872d64e5a02341c876fd790d2440a20bc0530638c7f1ad5d
central5e643d21311bf2e63f73c4d84703fc3b36b55cb4b23dfc0f759d5d852e195099
source4fd96511367a66eb0645d507ead09b463ab5cd14e09a0dcacafa48fc2d8e8876
Earlier300ms image8de48a3e5b52dbb6675a85ddf457a9096f89bde30724ef31ca7d80db6aa4c85b
seriala22aa3ccb50d767105780f9b26cb5389d673e6fd65ccee8c7ec5a0b703e91c26

LIMITS:20seconds/one session per boot, controlled format, no live BIG/control-map
updates, no all-copy recovery or normal public ISO routing on this path, no arbitrary
ACL-load/interval qualification. A later host test attempted GATT reads but selected
before ServicesResolved; reads did not execute and are NOT coexistence traffic
evidence. Its radio/audio repetition still passed (3866selected,1928/1932good,
2001PCM,73/69PLC). An event-driven ServicesResolved test follows separately.

### Event-driven GATT control check on the same final image

Host waited for ServicesResolved before selecting FFF1. Twelve reads were
attempted; eleven successful remote values1..11 were visible (duplicate UI dumps
counted once). These advancing C3 read counters demonstrate remote reads in the
same ACL session overlapping the20second playback test; individual read timestamps
were not recorded, so do not assert all eleven occurred within the audio span.
This is low-rate four-byte GATT control traffic, not BASS or a GATT stress test.

Final receipts:3868selected,1932/1931good packets,2/3selected misses;2001stereo
frames,1927complete pairs,1932/1931valid channel frames,69/70PLC (~3.50% worst
channel), zero decoder/output-drop errors, all2001PCM frames drained. Native
wake attempts4023/errors0, controller checks4207/fits3868,3863packet-end requests.
ACL11177..37578ms, radio lease release31213ms, audio cleanup31308ms; no observed
controller assert/reset/watchdog/HCI corruption. Existing task PCM empty-queue
silence accounting remains distinct from hardware DMA starvation. Capture checker
with `--gatt-log` and `--min-gatt-reads 11` PASS. All source/capture/SSH processes
completed; ports closed and Debian disconnected. The tested20second audio image
is left installed, session exhausted, no normal playback restoration.

Serial8b65bb6f2ec21ccc82d75abf5b754605dfdb0b605de97db6fc4d2622839a9039
centralde2f6c914ed1355165df513cb9ccce3df51d9e796a445f99f4f6e4f188f7e081
source4869ecd91c332b68da57c691ed8c111ba3ebc32aeb9b16c14433932617dd9d10
Installed image remains afabe2ff26b5360cbc701314e84466defcda03ae0a99a6875aa938ebdbc46ef8.

## 2026-10-22 — Earliest-copy recovery, first trial

ASan/UBSan pure BIS-plan test and full receiver host gate PASS. Firmware built
with active experimental stereo/ACL stream and earliest-copy recovery. Initial
selection test compilation had a local variable name collision, corrected before
flashing; target build caught an always-false32bit-vs-clock-range comparison,
replaced with the explicit20000HUS supported lead bound. No ABI/MMIO additions.

First image SHA2563128534e90caaea1a300d51b481fd3d555517ae176df89d482a6a232f822eccb.
C3v0.4, IDF6.1/controller51d9dfd, nRF controlled two-BIS48k100byte source,
negotiated300ms ACL. Log SHA256a23882296e5505f8f0bd27197658f01c599b9464dbabe82825893a2f29d68109.
Final3875selected =1945+1924good +1+5misses. Copies good1181/1900/788,
missing1/1/4. PCM2001frames,1894complete pairs,1944/1924valid,57/77PLC,
output_drop3, decoder errors0;1998PCM frames pushed and consumed, native lease
and codec/output cleanup clean. ACL remained connected through cleanup and was
then explicitly disconnected. No observed panic/assert/watchdog/reset.

Capture checker correctly FAILS on decoder/output failure because of the three
PCM drops. This trial does not demonstrate a quality improvement over previous
~3.5%PLC/zero-output-drop run; phase/load differ, causality is unproven. Later-copy
reception alone is not proof of recovery from a failed earlier attempt. Refusal
and delivered-counter-gap traces were added afterward for targeted follow-up.

### Bounded refusal/gap trace follow-up

Built in isolated `/tmp/c3-recovery-trace-build` with explicit controller-stream
prerequisites, recoveryON; changed RX/preflight translation units also compile
with recoveryOFF. No generated artifacts committed. Reconstruction from the old
build-acl configuration required constructor-scope diagnosticOFF and map3 with
normal first-activity1; the controller lease still validates its explicit
2/3/8/4/5/6/7 record set. These configuration changes mean this is not a strict
one-variable performance comparison against the first trial.

Image SHA25662f6921602d901e2640eab9ba5e99baff4370124cb345651a0e69f1579e09bf5.
Serial SHA256f482d2443336ba1e088ddd86eeddd25d42b3e175c6c04aa26f080d53d29a84ff.
3788selected =1921/1853good +14/0misses; good copy counts366/1781/1627,
misses0/14/0. PCM2001,1787complete pairs,1921/1853valid,80/148PLC,
output_drop1, errors0, cleanup rc0/0. Capture gate FAILS its3800event threshold;
it also would fail zero-output-drop requirements. No observed panic/assert/
watchdog/reset; requested ACL disconnect followed clean native/PCM cleanup.

Fixed gap prefix32/overflow196; refusal prefix32/overflow100. Offline exact
BIS/payload join finds16 gap records matching protection refusals. BIS1 refusal
counters increase by30 for all15 adjacent pairs; corresponding ACL anchor steps
are about300005us. First example: missing BIS1 payload8361015; request copy2 at
15862568HUS, captured at15856650HUS, ACL anchor15860825HUS. Subsequent matching
missing counters8361045,8361075,etc follow the300ms cadence. BIS2 can survive a
refusal at the same counter, demonstrating that refusal is not itself proof of
final frame loss. Other missing frames are not explained by this prefix join.
No actual ACL EOF timing or timestamped subjective click capture was collected.

The pure-plan sanitizer test additionally confirms that1198us copy spacing and
2500us planning lead force the next ISO event after a1100us missed receive.
This supports preparing fallback work ahead of time; it does not authorize
shortening native guards. Recovery remains defaultOFF, normal ISO path unchanged.

## 2026-10-22 — Prequeued first/third pair alongside ACL

C3v0.4, pinned IDF6.1/controller51d9dfd; existing controlled nRF two-BIS48kHz,
100byte,10ms,2M,BN1/PTO0/NSE3 source. Both appointments must pass existing
before-ACL guards and3075HUS publication lead. Source subinterval1198us;
first-to-third spacing4792HUS (2396us). No new native ABI or RF/PHY register
mapping; staged channel field/mask is the same as existing controller selection.

### Omit first without radio, receive third

BIS1 payload10812128, copy3, good100bytes matching external tone frames.
Native node0 kind1/no-radio, node1 kind2/RX; both state4/insert0/remove0.
Publication lead12475/17198HUS; requested times24753,304 and24761,96.
First programmer queue000b0b unchanged; fallback000b0b->000c0c.
Lease restoration and explicit ACL disconnect passed. Serial SHA256
f233eb11767b7d6c89e9caf8761268c921807152d784763bd65276d5c4f1c34b.

### Real first RX with injected payload loss, receive third

BIS1 payload10838710: first window packets1/suppressed1/alarms1/stops1,
retired1/channel switched1. Copy3 returned source-matching100bytes. Leads
10281/15014HUS; requested29705,582 and29713,374. Queue000b0b->000c0c,
then000c0c->000d0d. Restored/released lease, no observed native fault/reset.
Image SHA256119f4a030d4df80c7c457d9253c2b6dab3b9ba11d929184f3650b28a5e825e48;
serialadc0dc3fcce8af0aa88cece05db34779b076cd492b1b924e6f998ecdb0590afd.

BIS2 payload10864700: same first packets/suppressed/alarms/stops=1/1/1/1,
retired/switch=1/1. Copy3 matches external right-channel LC3 fixture100bytes.
Leads11698/16430HUS; requested25227,120 and25234,537; queue000707->000808,
then000808->000909. Restoration/ACL cleanup passed. Serial SHA256
31f0520e956c4c1ff22cc4ae9a1215fa7653664b35cbff5f8e5d94963f533357.
An earlier attempt on that unchanged image had no C3 ACL callback: BlueZ reported
`le-connection-abort-by-local`; it was not counted as receiver evidence.

### Keep successful first copy, skip RF in prequeued tail

BIS2 payload10880470, copy1,100bytes matching the right-channel fixture.
First packets1/suppressed0/alarms0/stops1, retired1/switched0. Node0 kind2/RX
queue000a0a->000b0b; node1 kind1/no-radio queue000b0b unchanged. Both nodes
state4/insert0/remove0, leads10340/15072HUS, requested24289,285 and24297,77.
Source counters, queue state and no-radio tail prove one delivery without another
receive; this is callback-time suppression, not removal of a pending node early.
Image SHA256643394d865cb268f3410ad570889b36df210f8cf8c96695b360687a675e34e79;
serial SHA256fda7545977f64ec07c810655ead1b1e88005b244c78dbfd1a8aae0aba7386fab.

### Gates and interpretation

`check_controller_pair_capture.py --frames EXTERNAL_FILE` PASS for omission,
`--first-rx` PASS for both BIS loss injections, `--success-first --bis 2` PASS for
successful-first suppression. Negative wrong-copy, unretired-node and unexpected
tail-RF captures rejected. Pure ACL pair-policy test ASan/UBSan PASS; full receiver
host gate PASS. ProbeOFF target compilation of RX, node, preflight and coex units
PASS. Emitted staged-switch helper is in `.iram0.text`; tested configuration has
`CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM=1`, and pinned GPTimer header explicitly allows
ISR alarm-action updates. No packet-path heap/logging introduced. Existing compiler
unused-diagnostic-function warnings remain, no new build errors.

One pair per boot, not a continuous player or a long-run stability/loss test.
Both jobs precede one concrete ACL anchor; this does not qualify schedules
crossing ACL or reduce the earlier observed PLC fraction. Generalized multi-BIS
contexts, repeated groups, natural interference and early pending-node cancellation
remain unfinished. Fixtures/captures/images remain outside Git.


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

## 2026-10-22 — Separate first/fallback software records

IDF/controller pins unchanged; C3 revision0.4. Target build and receiver host gate
PASS (`c3-ownership-records-host.log`, outside Git). Two fixed event records occupy
800 bytes total in the ELF. No per-event allocation. Experimental20-second run,
500us setup/tail policy, lead3500HUS, boundary trace enabled, discard-first OFF:

- Image SHA256 `4c2083ed9e887565a680ba286abf3e76b8759b51a774d25f4613c613e590ef12`.
-3998nodes started/retired,2002absence checks; lease release/restoration clean.
-1996pairs+6singles;1987first-success skips,8fallback recoveries,1late failed pair.
-One held tail safely retired late; no global-stop refusal, assert or ownership fault.
-Selected2002receipts:2000BIS1,1BIS2,1missing. PCM2001frames, valid1999/1,
  PLC2/2000, output drops0, decoder errors0. Audio quality FAIL: BIS2 starved.
-ACL stayed connected until the scripted disconnect (remote reason0x13).

This qualifies a bounded serial record/retirement transition, not stereo quality,
long-term coexistence, or overlapping physical activities. Same-settings comparison
with the pre-separation source is the next check before attributing starvation.

2026-10-23 follow-up: pre-separation comparison was inconclusive (late ACL,
zero valid payloads). The subsequent known-tone source could not open the missing
nRF USB device. Do not interpret either run as an RF/audio comparison. The final
additional first-record reuse guard is build-qualified, not yet flashed/tested.

## 2026-10-23 — Reconnected nRF, controlled-source comparison

The Mac HAL reported stopped, default output was DisplayPort; the diagnostic
feeder was the sole nRF USB writer. Two bounded43-second source runs sent4300
stereo records each; C3 receive duration20seconds, ACL300ms,500us margins,
lead3500HUS and boundary tracing unchanged.

Separate-record image `05b87e7b837a3fb552b0c8cb468cebeaaa3f9e78c754f6b8eda779a4eeef111b`:
2509selected receipts, good1983/511, missing12/3;3979/3979nodes retired;
1470pairs+1039singles,1459first skips,5recoveries,6late failed pairs.
Clean lease restoration and scripted ACL disconnect. PCM2001, valid1983/511,
PLC18/1490, drops0, decoder errors0. Stereo quality FAIL.

Pre-separation image `7231da5611e1679f6f4b1a31deeffde2a256c68e5803de789c4bf1aa89539ec4`:
2021selected, good1993/23, missing5/0. Clean idle lease restoration.
PCM2000, valid1992/23, PLC8/1977, drops0, decoder errors0. Stereo quality FAIL.
Both builds exhibit BIS2 starvation: it predates event storage separation.
These phase-uncontrolled bounded runs do not establish a performance improvement
or quantify loss probability. Source counters are cumulative across runs; boundary
restart/gap/error counters must not be reported as RF packet loss.

Added fixed atomic per-BIS/copy selection and preflight-fit attempt counters.
They drain once after stream completion; fits do not imply native insertion or
payload reception. Target build passes; the next run diagnoses this imbalance.

Admission diagnostic image SHA256
`cb05894595bc09cac481601b24994ef30ae14ee1d7e8c17640228e6f9bd5b0be`:
4000/4000nodes,2023groups,1977pairs+46singles, all1977pairs first-success skips;
no held-tail exercise in this particular run. Clean lease release/restoration;
2001/22valid payloads, no selected misses. PCM2001valid2000/22 PLC1/1979,
no output/decoder errors. Complete host gate PASS. BIS2 preflight fits2191attempts
across copies2/3, with only22received payloads. Attempts repeat and cannot be
subtracted from unique delivery counts as an RF loss calculation. Final insertion
refusal/lead evidence is still required before assigning a specific cause.

## 2026-10-23 — Normal speaker restored for Samsung trial

Clean default player build in `/private/tmp/c3-samsung-normal-build` passed and
was flashed app-only to C3 revision0.4. Image SHA256
`f11bb0d21db0be8a2ebba0a4efbbdfc4267aa7e3d109abc1b6ff6a4c9e89812c`.
First-compatible selection ON, BIS1, continuous normal native receiver, I2S ON;
ACL controller-stream diagnostic OFF. Existing WS1/BCLK2/DATA3/GAIN4-low wiring,
+12dB amplifier and unity PCM retained. Samsung interoperability remains untested;
its advertised BASE/BIGInfo must meet the receiver's admitted profile. Disconnect
competing nRF source and reset C3 before the phone trial if it was already selected.

2026-10-24 final-admission preparation: complete receiver host gate PASS;
focused tests cover allow, insufficient lead, generation selection, bad argument,
occupied ownership and stale epoch/snapshot results. Existing boolean boundary
checks pass through the same evaluator. Experimental target build PASS. No new
radio result and no diagnostic flash; Samsung playback image remains installed.

## 2026-10-24 — Offline timer model and cancellation contract

Original C3 sch_arb.o/modules_funcs.o inspected read-only with objdump/readelf;
retained direct Ghidra export used for control-flow cross-check. Hashes and exact
function-relative offsets in reverse_engineering/arbiter_timer_cancel.md.
No native REA target was opened (known unsupported input lane); no live board used.

Pure scheduler timer-target helper added without connecting it to hardware.
Complete receiver host gate PASS; scheduler ASan/UBSan binary PASS. Timer tests
include1250fine/delay combinations, no-pending sentinel, delay subtraction,
coarse/fine rollover, exact native comparison boundary and transactional invalid
input rejection. Experimental and normal player target builds PASS; no flash.

Existing final-admission test demonstrates a possible lead-consumption gap:
first start66000HUS at now62500 has3500HUS lead; at now63000 it has3000HUS,
which fails3075HUS even while snapshot age500HUS is admitted. This is a software
boundary example, not a measurement of actual controller preparation duration.
BIS2 failure attribution and live timer/cancel changes remain unqualified.

2026-10-24 conflict/priority shadow models:420000differential host cases PASS,
ASan/UBSan PASS; explicit priority branch-table/invalid-input cases PASS. Test is
registered in the complete receiver host gate (PASS). Experimental and normal
player target builds PASS. Original ROM/archive static cross-check documented in
reverse_engineering/arbiter_priority_conflicts.md. No original ROM CPU execution,
radio qualification, live priority change or firmware flash is claimed.

2026-10-26 whole-list shadow: explicit transaction/wrap/deadline/alias cases and
10000deterministic accepted-proposal invariants PASS under ASan/UBSan. Registered
in receiver host gate (PASS). No ROM emulation, native list commit or RF result
is claimed. No firmware flash; speaker retains the Samsung test image.
Experimental and normal player target builds both PASS with the new shadow source.
Final focused sanitizer run also includes unsorted and half-wrap-winding pending
input rejection. Live binary installation and scheduling policy are unchanged.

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

Custom arbiter shadow lifecycle: focused ASan/UBSan PASS (10,000 insertion
invariants plus transaction/version/capacity/receipt/no-ID-reuse cases). C3 target
build PASS. No radio/native mutation test or global scheduler handover performed.

Scheduler lifecycle focused ASan/UBSan and target build PASS: explicit pending
cancel, exact acknowledgment/new-ID retry, stale proposal/generation refusal,
quiescent generation change, and 20,000-operation conservation/nonoverlap test.
No captured native comparison or hardware/RF execution in this increment.

Full receiver host gate also PASS after scheduler cancel/retry changes (radio not tested).

Arbiter comparator focused ASan/UBSan, CLI exit-status smoke cases and target
build PASS. Synthetic fixtures only; native agreement is NOT established.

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

Full receiver host gate PASS after dispatch-model integration (radio not tested).

Scheduler preparation timing: ROM-derived WAIT/DUE/LATE classifier and calendar
head timer intent added without writes.787,500focused sanitizer cases and C3
build PASS. Late-head software assertion path documented separately from RF.
No native timer/callback/active ownership change or flashing.

Custom scheduler active-event subset added: DUE handoff records active ownership
before start receipt; arbiter removal and programmer retirement are independent.
Unknown publication retains ownership. Focused sanitizer tests and target build
PASS. One live event only, no concurrent insertion/native receipt capture or
hardware scheduling changes; no flash. See arbiter timer/cancel notes.

Full receiver host gate PASS after active-lifetime model integration (radio not tested).

2026-10-30: default-OFF no-radio native receipt adapter added to existing
non-stream task drain. Focused sanitizer tests and diagnostic ON/normal OFF
builds PASS. All temporary observer/preflight/no-op options restored OFF.
Only a programming-delay byte is added to the opt-in callback record; replay
uses static task scratch, no native mutations/new calls. Live capture not run;
RX/insertion-policy evidence remains incomplete. See arbiter timer/cancel notes.

Full receiver host gate PASS after native no-op receipt adapter. Read-only USB
inventory shows only nRF Mac BIS Broadcast (2FE3:B150), no C3 serial endpoint.
No target execution or native MATCH count reported. Normal default flags OFF.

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

RX recorder follow-up validation: full receiver host gate PASS (radio not tested),
normal playback rebuild PASS. Capture-ON RX object disassembly places direct
replay/log call relocations only in task `log_report`; no allocator call
relocations found in that object. This is a direct-call audit, not a transitive
ISR safety or runtime timing proof. Diagnostic build artifacts remain in /tmp.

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

2026-10-31 sender latency: Mac instrumented HAL Release build and code signature verification PASS; installed with backup. nRF V14-based timing build/DFU PASS (331120B flash,81056B RAM). Fixed queue timestamp added without wire/profile changes.30s tone: nRF3001validated stereo records, mean3074us queue residence, CRC/overflow/gaps/duplicate/stale0. Mac measured frame collection/worker/write mean~10.10ms for oldest sample. No C3 flash or acoustic alignment claim. USB disconnect/DFU caused host pending replacements; nRF underflow increased when finite tone stopped. These are outside the running-source queue observation. Both serial readers and tone process completed; presentation remains40ms. Complete USB/controller latency and timestamped-startup rollback remain unqualified.

2026-10-31 BASE25ms trial: nRF build/package/flash PASS, C3 over-air BASE25000us
and player local25000us confirmed. Mac header now distinguishes BASE25ms and
provisional sender15ms; total40ms rebuild matches installed driver SHA256, no
CoreAudio restart. No C3 firmware change.90s capture includes~30s receiver run:
first acquisition retired cleanly before any PCM, next ran stereo2582/2580valid,
20/22lost, errors0, nonzero peak20877. I2S drops/underruns/errors0. Timed startup
skipped4frames; rate correctionOFF, local trim0. BASS Sony assistance ready1,
peer1,phase8. Captures/tone completed. Audio alignment is a listening trial,
not measured compliance or zero-loss qualification.

2026-10-31 sync diagnosis: full receiver host gate PASS after120byte dual-profile
admission and passive startup counters; focused PCM recovery/presentation tests
PASS after single-frame startup and8ms refill changes.120byte boot codec test
PASS (max_pair_us5468). Diagnostic runtime reproduced startup skip storm and
then one10ms silence write after the first ordinary write. First-silence record
at target+14194us,blocks2,consumed2; initial8ms grace alone DISPROVEN as complete
fix. Final regular8ms grace build/flash hash verified; live test awaits source
USB recovery. No adaptive clock writes, source bitrate changes or DAC/acoustic
phase calibration. Copies/EOF observer phase remains advisory. Source40ms
comparison package SHA2568fd37bf4c77b438e235199f222533501960a6eed75dc0eb3d7c9556fbc6e7355;
not yet flashed. Runtime logs/artifacts outside repository.

2026-10-31 installed40ms source (DFU Device programmed) with final C3 image
0db0e8f01d0d817651e14abdb536b659752cf110b4c17f19ec85b18c1cb2a77b.
Combined40ms+8ms-refill profile: bounded live/source-audio observations show no
I2S drops/underruns/writeerrors, nonzero stereo PCM. Additional~40s capture
3799/3800valid,4/3lost, decoder errors0; first DMA EOF4975us after target in that
generation. No observed assert/watchdog/reset. Full acoustic sync NOT PASS:
user says C3 early. RAM microphone recordings:13.026..13.038s,44100Hz,zero
sample gaps/clipping. Sony-only level~28dB below C3, paired-fit control test
fails confidence; no timing trim derived. AVFoundation initial take rejected.
No active microphone/tone processes left between captures.

2026-11-13 scheduler offline validation: full receiver host gate PASS with the
new event/bridge/programmer/prefix/timer-owner/route suites; normal and isolated
route-snapshot diagnostic actual IDF builds PASS. `test_scheduler_routes.py`
four cases PASS; RX replay three cases PASS. These tests do not qualify global
scheduler takeover, live route snapshots, callback stack margin or RF behavior.
No firmware flashed.

2026-11-13 removal/successor increment: original ROM+archive disassembly cross-
checked; focused strict-warning ASan/UBSan bridge tests and full receiver host
gate PASS; normal and diagnostic IDF builds PASS. New tests retain ownership for
active callback removal, all publication outcomes, same-cookie successor,
no-op status0 and absent status2. Deferred-list mutation during an open callback
pass remains explicitly unsupported. Earlier blanket early-removal test failed
on the deliberate contract correction and was replaced with stale-generation
refusal plus explicit new lifetime coverage. No hardware assert/crash or flash.

2026-11-13 native admission adapter: new strict-warning ASan/UBSan suite included
in full receiver host gate, PASS. Covers11 family labels x4 decoded modes,
requested/effective geometry separation, all truncated prefix lengths, aliasing,
invalid fine/latest fields, successor family/cookie mismatch, exact callback
selection before/after removal/return, stale metadata, and null callback targets.
Existing RX replay three tests and route parser four tests PASS; normal and
route-diagnostic actual IDF builds PASS with no new warning in their incremental
logs. No native callback invocation, live compatibility or radio validation.
Artifacts/logs `/private/tmp/c3-native-adapter-*`, outside repository.

2026-11-13 writeback validation: strict-warning ASan/UBSan focused suite PASS and
included in full receiver host gate, PASS. Cases include shifted/unchanged
writes; every original prefix byte changed individually; all132 node bytes
checked for unrelated changes; stale plan/key/revision/epoch, native/transition/
unknown owner, due/late time, malformed fine time, alias/short/misaligned node,
deferred event and guarded component-removal refusal. Normal and diagnostic
actual IDF builds PASS; incremental logs have no new warning. Logs/artifacts
`/private/tmp/c3-writeback-*`, outside repository. No hardware node touched or
firmware flashed; this does not prove cross-ISR serialization, live DRAM
ownership, native insertion/removal compatibility or timer/sleep handover.

2026-11-13 active-admission final validation: complete receiver host gate PASS
(radio not tested), including active/proposal regressions, writeback and native
adapter suites. Normal and diagnostic actual IDF builds PASS. Original failed
host expectations and their evidence-based corrections are recorded in the
scheduler replacement plan. No live controller mutation or flashing.

2026-11-13 timer readback: strict-warning ASan/UBSan test PASS,1250fine/wrap
pairs plus disabled stale-register handling, mirror disagreement, incomplete/
unstable observations and handover gate failures. Full receiver host gate PASS
(radio not tested), normal and diagnostic actual IDF builds PASS. Build logs
show no new warnings. Artifacts `/private/tmp/c3-readback-*`, outside Git.
No device registers read or written; no flash or native handover qualification.

2026-11-13 timer command service: fake-service ASan/UBSan tests PASS for18
pending/empty and success/fault scenarios, plus wrong-epoch/transfer refusal.
Includes possible partial write, readback mismatch, expired time, changed
calendar revision, reentry and unwritten time output. Full receiver host gate
and normal/diagnostic actual IDF builds PASS. SDK component-dependency warnings
appear during configure; no timer-service compiler error. Artifacts/logs
`/private/tmp/c3-timer-service-*`, outside Git. No hardware timer invocation,
flashing, IRQ/sleep proof or live native replacement.

2026-11-13 native timer binding: disabled-path host test and full receiver host
gate PASS. Normal build and native-binding-ON diagnostic build PASS. GNU object
disassembly confirms moves into a0/a1 then R_RISCV_CALL_PLT to
r_rwip_timer_hus_set; no hardcoded interior address call. Enabled compilation
executes no binding or timer call. Supplied readback/real ownership remain
unqualified. Logs/disassembly `/private/tmp/c3-native-timer-*`, outside Git.
The corrected synthetic parser fixture uses thunk400014cc; four tests PASS.

Final configuration check: diagnostic native-timer option restored OFF and
rebuilt PASS; normal final rebuild PASS. This restores a build option only,
not device firmware. No serial/flash/device execution occurred.

2026-11-13 MMIO timer readback: full host gate PASS; focused strict ASan/UBSan
pair tests reject mismatch in every operand, incomplete input and output aliasing.
Disabled reader preserves output. Both-option-ON C3 build PASS; object review
shows loads at pinned operands, fences and no MMIO stores in sampling function.
Latest binding-preflight change passes isolated enabled target compilation.
These are compile/synthetic tests only; no MMIO read or setter executed.
Both options restored OFF, diagnostic rebuild PASS. Native hardware semantics,
awake/serialization proof and IRQ/sleep handover remain unqualified.

2026-11-14 alarm core: strict-warning ASan/UBSan focused tests PASS for all625
fine phases under both clamps, wrap, tie ordering, queued duplicate refusal,
callback-held same-cookie successor, stale completion, full capacity, clear/
program intents, unaligned prefix decode and revision exhaustion. Full receiver
host gate PASS; normal and diagnostic actual IDF builds PASS. Native timer/MMIO
options remain OFF. No firmware flash or controller/hardware execution.
Evidence and artifact identity: reverse_engineering/alarm_scheduler.md.
Logs/build products `/private/tmp/c3-alarm-*`, outside repository.

2026-11-14 planner registry/selection: focused strict ASan/UBSan tests and full
receiver host gate PASS; normal/diagnostic actual IDF builds PASS. Covers append/
remove order, capacity/duplicate/stale-generation refusal, atomic zero-period
wrap rejection, RV32 overflow fixture, unaligned/truncated prefix and callback
choice for higher/lower/tie priority, absent targets and non-conflict status.
No on-air or native planner execution. Evidence: reverse_engineering/planner_scheduler.md.
Artifacts/logs `/private/tmp/c3-plan-*`, outside Git. No firmware flashed.

## Scheduler completion batch, 2026-11-14 (offline)

PASS: complete `tools/check_receiver_host.py` against the actual configured C3
build/public headers; new retry and engine suites plus planner search/raw adapter,
slice, route-image, native arbiter staging, callback-OFF, queue observations,
HS service/native-OFF and existing receiver regressions. Scheduler suites run
strict compiler warnings and ASan/UBSan. No RF/LLD/controller behavior is tested.

PASS: actual normal `/private/tmp/c3-scheduler-firmware-check` and diagnostic
`/private/tmp/c3-scheduler-diagnostic-check` IDF builds. PASS: isolated original
compile-command builds of native callback/HUS/HS sources with their execution and
MMIO readback flags ON. Configuration defaults remain OFF. This is compilation,
not native binding or execution. Logs and enabled objects remain outside Git.

The first target build found misleading-indentation warnings in two engine timer
wrappers; corrected, then both builds passed. The retry dispatch fixture initially
used mode1 removal on a pending event, contrary to the recovered no-op semantics;
corrected to mode0, then the full host gate passed. No relaxed controller guard,
guessed return status or ABI change was used to pass these checks.

No flash, native route/list/global mutation, callback execution, timer MMIO read,
RF test or sleep/coexistence handover. Single-preparation behavior and external
context/backing proof remain integration limits. See `reverse_engineering/scheduler_engine.md`.

## Successive preparation and skip receipts, 2026-11-14 (offline)

PASS: focused strict-warning ASan/UBSan engine, queue observer, timer service,
bridge and arbiter dispatch tests. PASS: complete receiver host gate after these
changes. PASS: normal and diagnostic actual pinned C3 IDF builds. No flash or
controller execution. Logs are `/private/tmp/c3-next-prepare-{host-final,normal,diag}.log`,
outside Git.

New checks cover three successive preparations with independently held leases,
no-publication supersession, WAIT preserving the previous active event,
non-head state6 retirement, wrong-state/missing-scope rejection and later pop
across the resulting hole. Observer skip cases: 13,312 phase/position/depth cases
plus forbidden-byte mutation checks. Timer rearming while an active event remains
is accepted only after its start callback returned; ownership stays held.

Original archive members were freshly extracted and hashed, then disassembled
without executing them. Exact evidence and remaining native limitations are in
`reverse_engineering/start_isr_skip.md`. This does not qualify actual native
multi-preparation, skip interception, physical callback source binding or IRQ/
IRAM/sleep/coexistence behavior. Default native execution options remain OFF.

## Deferred dispatch alongside active work, 2026-11-14 (offline)

PASS: focused strict-warning ASan/UBSan engine, bridge, arbiter dispatch and timer
service checks. PASS: full receiver host gate. PASS: normal and diagnostic actual
pinned C3 builds. No flash, native callback/IRQ/timer execution, route publication
or radio testing. Logs remain `/private/tmp/c3-cancel-active-{host,normal,diag}.log`,
outside Git.

New coverage: preparation with deferred notifications pending; bounded cancellation
while current/retained programmer leases remain; same-cookie callback successor
while another event is active; unchanged held event/lease after notification;
callback-created cancellation stays for the next initial-count pass; exact final
cleanup; next timer alongside active ownership and an unchanged deferred list.
Callback execution reentry remains refused.

Two prior fixtures expected pending deferred work alone to block fresh timer
validation. Corrected to the native start ISR's software-request-then-timer
sequence. A stale timer plan still refuses and fresh timer planning does not
acknowledge cancellation. Exact ROM addresses and supported subset are in
`reverse_engineering/deferred_dispatch.md`. IRQ request/ack/latching and native
installation remain unqualified and unimplemented.

## Pending scheduler work / persistent timer intents, 2026-11-14 (offline)

PASS: focused strict-warning ASan/UBSan `test_sched_dispatch`; complete receiver
host gate; normal and diagnostic actual pinned C3 builds. New module is compiled
into the component archive, with no player instantiation/native route call. No
flash, device IRQ/MMIO, native callback or radio test occurred.

Coverage includes HS/HUS/SW order and budget, callback repost retention, busy
engine/timer preservation, stale owner epochs, callback-created deferred work,
late-to-SW notification, terminal callback failure/epoch mutation, non-scheduler
IRQ preservation, persistent missing-service rearm, notification during setter,
both bound timer confirmations and partial-setter stop without retry.

Additional actual-target compile with `-fstack-usage` reports112bytes own frame
for run/apply_timers, excluding callees. Undefined references are only engine
steps/timer services/validation and timer-owner matching; no heap/logging helper
reference appears in this object. This is not transitive stack, ISR latency,
IRAM/cache closure or hardware safety qualification. Evidence/contracts:
`reverse_engineering/scheduler_dispatch.md`.

Logs `/private/tmp/c3-dispatch-{host,normal,diag}.log` and isolated audit object/
stack report remain outside Git. Native execution flags remain at their previous
default-OFF settings; existing playback path is unchanged.

## Default-OFF native entry boundary, 2026-11-14 (offline)

PASS: focused strict-warning ASan/UBSan mailbox checks, including64capture/repost
cases, failed-transfer retention, stale ticket/alias refusal, unexpected-entry
fault and disabled native API behavior. PASS: complete receiver host gate and
normal/diagnostic pinned C3 builds. The native-entry option remains OFF in both
builds. No firmware flash, native entry/IRQ execution or route installation.

PASS: isolated actual diagnostic compile commands for mailbox/core and native
shim with `C3_CIS_RE_SCHED_NATIVE_ENTRY=1`. Symbol tables and relocation disassembly
confirm all three entry thunks, their common helper and mailbox post helper in
IRAM sections;28-byte mailbox in DRAM. Entry path calls only its IRAM post helper;
no engine, RTOS, heap, libc or logger call appears in that path. Stack reports:
source thunk16bytes + common entry16bytes + post0 =32bytes, excluding native outer
ISR/linker-generated behavior. Task-only management APIs are separate.

These object checks do not qualify live interrupt exclusion, NMI behavior,
latency, final linker placement, native ownership or cache-disabled execution.
The native mailbox supplies no owner wakeup/real-time dispatch. Original handler
boundaries, saved-MIE protocol and remaining native publication/handover gates are
recorded in `reverse_engineering/scheduler_native_entry.md`. Logs and enabled
objects/disassembly remain `/private/tmp/c3-entry-*`, outside Git.

## Scheduler core IRAM / stack reduction, 2026-11-14 (offline)

PASS: full receiver host gate, nine new linked-audit parser/negative tests, focused
ASan/UBSan engine/retry/transaction suites, normal C3 player build and diagnostic
build. PASS: separate IRAM-placement retained-root actual C3 link build. Native
entry remains OFF in every build; placement is OFF in normal/diagnostic and ON
only in `/private/tmp/c3-scheduler-rt-link-check`. No flashing or controller access.

Final direct linked-code placement audit PASS:136reached ELF functions,
30,060summed function bytes in IRAM; three helpers independently resolved in the
pinned ROM. `fully_closed=false`: eight supplied callback/clock/timer sites remain
indirect. Initial auditor false negatives for ABS SDK aliases were corrected by
requiring actual executable thunk instructions/labels in the pinned `.fixed.text`
ROM, rather than accepting raw ABS addresses. Tests cover both acceptance and
refusal without ROM instruction evidence, unordered sections, missing bodies,
flash targets, unmapped targets and discarded roots.

Actual GCC stack reports after removing automatic scratch/copies: commit128B,
proposal176B, live retry builder144B, retry bridge128B, engine retry144B. Before:
928B/448B/1184B/288B/304B respectively. Caller-owned staging may change on refusal;
public bridge/legacy-wrapper failure atomicity remains.10,000calendar transaction
invariants and40,000dispatch comparisons pass. The legacy1072B retry wrapper is
not in the retained live graph. Fixed engine size9776B includes3504B retry workspace.

The configured1536B ISR stack was not changed. Own-frame reductions are not a
combined interrupt-stack proof; supplied callbacks, native LLD context, ROM stacks,
data residency, timing and handover remain unqualified. Exact tool invocation,
scope and remaining gates: `reverse_engineering/scheduler_rt_placement.md`.
Logs/objects/JSON/stack files remain `/private/tmp/c3-rt-*`, outside Git.

## Guarded ISR clock candidate, 2026-11-14 (offline)

PASS: strict-warning ASan/UBSan raw OSI prefix tests/native-OFF behavior; four
same-image manifest parser tests; full receiver host gate; normal/diagnostic C3
builds. PASS: experimental retained RT link build with clock binding ON, entry
execution OFF. No native reader/critical hook, MMIO or device IRQ was executed.

Final linked code audit of reader plus named SDK critical wrappers PASS:
25ELF functions/1828summed bytes in IRAM, three verified ROM targets, zero
unresolved indirect sites in this explicitly selected ELF portion. The ROM
getter's two OSI hooks were followed manually into SDK source and checked in the
compiled `osi_funcs_ro` bytes. A same-image expectation manifest was extracted
with input ELF SHA256; it is not live lifetime/wakeup/route proof.

Normal/diagnostic clock flag remains OFF. Other timer/setter/readback/callback
bindings remain task-only. The core's eight supplied sites are not automatically
wired or qualified by this new candidate. Combined stack, source/lifetime/awake,
sleep/coexistence/reset and hardware timing qualification remain. Exact evidence
and limitations: `reverse_engineering/scheduler_rt_clock.md`.

Logs/manifests/audits `/private/tmp/c3-clock-*`, outside Git. Source SDK bt.c hash
and ROM body addresses are retained in the evidence document; no undocumented
native C function prototype or guessed structure was introduced.

## ISR HS/HUS service candidates — 2026-11-14

PASS: focused strict-warning ASan/UBSan clock/timer tests; full receiver host gate;
normal/diagnostic default-OFF C3 builds; enabled retained RT link; same-image clock
manifest; linked service/critical-wrapper placement audit (46 ELF functions,
3464 summed bytes, five verified ROM targets). Fixed context148B. Individual
service-root frames16B, output guard96B, task binder240B; no aggregate stack claim.
Artifacts: `/private/tmp/c3-rt-timers-*`; no firmware flashed, runtime timer calls,
route installation or player-path change. Hardware semantics remain untested.

## Callback copied-prefix matcher — 2026-11-14

PASS: focused strict-warning ASan/UBSan four-domain operand matcher tests and
normal/diagnostic default-OFF C3 builds. No native callback executed or route
installed. Full receiver host gate PASS (radio not tested). Artifacts remain
`/private/tmp/c3-callback-snapshot-*`, outside Git.

## Engine callback ownership verifier — 2026-11-14

PASS: strict-warning ASan/UBSan engine suite, full receiver host gate, and normal/
diagnostic C3 builds. START exercised across all modeled families; CANCEL and
ALARM use their separate modeled callback lifetimes. Wrong epochs/key/target,
changed snapshot and non-dispatch context refuse. Initial target warning for
misleading indentation was fixed before successful rebuilds. No ISR-placement,
native lifetime/backing or hardware behavior claim; no native execution/flash.
Artifacts: `/private/tmp/c3-callback-owner-*`, outside Git.

## ACL source/publication and stale geometry — 2026-11-14

PASS: strict-warning ASan/UBSan ACL source suite (6250 ID/fine-time combinations
cross-checked against reconstructed programmer output), sanitizer engine suite,
normal and diagnostic C3 builds. Full host gate passed after source changes;
the final host rerun also includes an actual model-retry regression: old copied
geometry refuses, corrected copied evidence matches, with no native write.
Truncation, epoch mismatch/untracked ticket, changed node operands and hardware
selector/time all refuse. Engine checks now compare native-prefix geometry with
committed current geometry, preserving retry-writeback requirements.

Original archive/ROM hashes were freshly verified and selected functions
re-extracted/disassembled under `/private/tmp/c3-sched-acl-source-evidence`.
Cleanup free-before-table-clear is CONFIRMED static ordering, not a live race or
hardware test. No native callback invocation, MMIO change, flash or route switch.
Artifacts `/private/tmp/c3-sched-acl-source-*` and
`/private/tmp/c3-acl-source-engine-sanitized` remain outside Git.

## Callback composition / lifecycle hooks — 2026-11-14

PASS: strict-warning ASan/UBSan engine, ACL-source and lifecycle tests; complete
receiver host gate; normal/diagnostic C3 builds; actual diagnostic ELF initial
routes+320/+3b0/+890 point to the new IRAM wrappers, and reset-time constructor
binding resolves to the wrapper. Both wrapper own frames16B; no aggregate stack
claim. Tests include nested transitions, forwarding/return preservation under
observer fault, foreign event families and all16 programmer positions with
wraparound, selected-hardware mismatch, truncation, aliases and failure atomicity.
No hardware execution, flash, native scheduler route activation or player change.
Artifacts `/private/tmp/c3-composite-*`; details in scheduler_callback_composition.md.

## Native ACL capture candidate — 2026-11-14

PASS: complete receiver host gate; strict-warning ASan/UBSan lifecycle, copied-
image/native-OFF, engine and ACL-source suites; normal/diagnostic default builds;
separate enabled retained RT build.6250 decoder cases verify native field
assembly, stale metadata rejection/replacement and failure preservation. Native
OFF preserves caller state/output without executing the machine-call path.

Direct placement audit of reader+SDK critical wrappers passes:74 ELF functions,
9754 summed function bytes, six pinned ROM targets, no unresolved indirect sites
in that selected ELF graph. Original ROM internals/error paths remain separate
qualification work. RV32 fixed context1832B/output904B. Compiler own frames:
reader80B, output guard176B, pure decoder192B, task prepare288B. No aggregate ISR
stack/WCET claim or stack-size change. The initial enabled link found a missing
task identity-capture dependency; CMake now requires it and the enabled build
passes. No native read, flash, route install, RF change or hardware crash test.
Artifacts `/private/tmp/c3-acl-native-capture-*`, `/private/tmp/c3-native-capture-*`.

## ISR entry delivery / post-start barrier — 2026-11-14

PASS: strict-warning ASan/UBSan entry/dispatcher tests; receiver host gate; normal
and diagnostic default builds; enabled retained RT link. ISR-delivery direct
placement audit:24 ELF functions/2082 summed bytes, no unresolved indirect/ROM
targets in that selected graph. Own frames48B adapter/80B delivery/128B dispatch/
112B timer apply/64B completion; dispatcher24B/mailbox28B, no aggregate stack claim.
Tests cover mailbox merge/retention, busy/held delivery, stale/aliased/failing
handoff, blocked callbacks/timers, completion identity and saturation. Focused
regressions also preserve outstanding programmer leases and require post-start
inspection for a null callback. No native kick/skip, flash or route installation.
Artifacts `/private/tmp/c3-entry-delivery-*`; hardware behavior remains untested.

## Kick getter candidate / skip producer normalization — 2026-11-15

PASS: strict-warning ASan/UBSan kick classifier/OFF, dispatcher, observer and
engine tests; complete receiver host gate; normal/diagnostic default builds;
enabled retained RT link.65536 byte pairs,1680 sparse non-head plus224 head/
adjacent-survivor normalization cases, exact tail/survivor lease/pop regression
across all16 ring positions. Wrong producer/unrelated mutations remain refused.
Direct poll placement:41 ELF functions/4244 summed bytes, no ROM/unresolved
indirect targets in that selected graph. Own poll/ready frames48B; getter adapter
16B. Original archive/member hashes and linked getter/updater same-byte behavior
were checked. No native getter/skip executed, no flag clear, flash or route install.
Artifacts `/private/tmp/c3-kick-*`; successor-scope integration remains incomplete.

## Completion-scope update — 2026-11-15

Programmer-completion same-cookie successor scope is implemented and host-tested.
The old programmer/backing lease remains held until a separate retirement receipt;
one successor is allowed only after arbiter removal. Native callback invocation,
per-retirement skip capture and global scheduler installation remain pending.
Normal, diagnostic and opt-in retained builds pass; frame begin/end direct IRAM
closure passes (33 ELF functions, pinned ROM memset). No firmware was flashed.
See [current status](status.md) for qualification limits.

## Completion driver update — 2026-11-15

Capture/scope/invoke/capture/close is implemented with preallocated command state.
Default-OFF `C3_CIS_RE_SCHED_RT_FRAME` adds the distinct a0/a1/a2 ISR adapter;
RT clock/placement and a separately qualified native verifier are mandatory.
Completion claims persist through callback return and clear only at exact native
retirement. No native capture/skip interception, hook or global handover is
installed. Host/sanitizer gates and three builds pass; direct IRAM placement
passes with five unresolved indirect sites, so complete ISR qualification is
still pending. See [driver contract](reverse_engineering/scheduler_frame_driver.md). Nothing flashed.

## Programmer capture / retirement update — 2026-11-15

`C3_CIS_RE_SCHED_PROGRAM_CAPTURE` adds default-OFF read-only, double-sampled
software/hardware queue capture. Requires C3 RT clock/placement and independently
qualified source/awake/exclusion verifier; installs no route. Frame commands now
remain pending until `c3_sched_frame_retire` verifies an exact per-entry pop/skip
receipt for the original completion ticket and held backing. No aggregate scan
receipt, callback return or elapsed time permits reuse. Native interception and
runtime verifier wiring remain pending. Focused sanitizers, full host gate and
normal/diagnostic/enabled builds pass; direct placement passes with unresolved
verifier/ISR qualification. No native queue writes or flashing. See
[capture/retirement contract](reverse_engineering/scheduler_program_capture.md).

## Standalone component import — 2026-11-19

Built a fresh ESP32-C3 project outside this repository with a local copy of
`components/c3_cis_re` and the encoded receiver application from
`examples/iso_receiver`. Only the component path in the top-level CMake
file changed. The project used a new sdkconfig, the default single-BIS
profile, and ESP-IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`.
The app linked and produced image SHA-256
`086b701dcff7ef826fde7f49cd2ead55b05d7f4a87935a19f4fd34570ff41d78`.

The component archive defines each of the 21 official ISO functions once.
The declaration and coverage check passed with 8 functional calls.
The build graph excluded ADF's codec, and the compilation database
excluded LC3 decoder, PCM output, and speaker worker sources.
This validates an independent build and link. Live reception was not
tested with this image.
