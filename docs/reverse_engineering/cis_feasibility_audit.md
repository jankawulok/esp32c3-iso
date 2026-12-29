# ESP32-C3 ECO3 (RW-BLE 5.0) BLE CIS Feasibility Audit & Silicon Gate Report

**Date:** 2026-12-26  
**Scope:** Read-only static RE (`esp32c3_rev3_rom.elf` + `libbtdm_app.a`) + controlled two-board RF silicon probes (**ESP32-C3 rev v0.4** `/dev/cu.usbmodem13201` ↔ **nRF52840 Dongle** `/dev/cu.usbmodem14101` raw 2M BLE `NRF_RADIO`) + live 160 MHz HW-AES BLE CCM benchmark. No production repository C files were modified.

---

## 1. Pinned Provenance

| Artifact | Value |
|---|---|
| Target Silicon | ESP32-C3 ECO3 rev v0.4 (`3c:84:27:af:3d:e8`), controller `[51d9dfd]` |
| ESP-IDF | `v6.1` (`fff9895c82d744c7237be8847347bdd1b07c6643`) |
| ROM ELF | `esp32c3_rev3_rom.elf`, SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c` |
| Controller Archive | `libbtdm_app.a`, SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7` |
| Air Peer | nRF52840 Dongle (`NRF_RADIO` `Ble_2Mbit`, `2450 MHz` / ch 22, `AA=0x5A3CC3A5`, `CRCInit=0x555555`, whitening ON, `CRCPOLY=0x00065B`) |

---

## 2. Decisive Silicon Gate Receipts (Hypothesis 2 — PDU Byte 0, `SN`/`NESN`, `150 µs` Turnaround, `MD`/`CIE`)

**Headline verdict: Hypothesis 2's suspected bit-level silicon walls (`LLID=00` rejection, `b6/NPI` zeroing, `SN/NESN` uncontrollability, unrecoverable `MD/CIE` runaway) are FALSIFIED on ESP32-C3 v0.4 silicon.**

### 2.1 C3 `FORMAT=2` (Master) TX Byte 0 Passthrough (`EM_BLE_TXDESC+2[7:0]` → Raw OTA `S0`, Whitening ON, `CRC=1`)

Measured on live ESP32-C3 v0.4 (`CS+0=2`, `CS+2=0`, `CS+4=0x0005`, `CS+11=22`, `CS+24=0x0009`, `CS+32=1`, `WHIT_DSB=0`) captured by nRF52840 raw 2M BLE RX:

| `TXDESC+2[7:0]` Written | `LEN` | Raw OTA `S0` Captured | `CRC` | Payload Head | Result |
|---|---:|---|---:|---|---|
| `0x00` (`LLID=00`) | `8` | **`0x00`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0x10` (`LLID=00, b4=CIE`) | `8` | **`0x10`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0x40` (`LLID=00, b6=NPI`) | `8` | **`0x40`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim (`b6` NOT zeroed)** |
| `0x50` (`LLID=00, CIE+NPI`) | `8` | **`0x50`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0x50` (`CIS Null PDU`) | `0` | **`0x50`** | `1` | *(empty)* | **PASS verbatim** |
| `0x20` (`b5=CP`) | `8` | **`0x20`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0x80` (`b7=RFU`) | `8` | **`0x80`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0xC0` (`b6+b7`) | `8` | **`0xC0`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0xFF` (all 8 bits) | `8` | **`0xF3`** | `1` | `c0c1c2c3c4c5c6c7` | **ONLY `b3:b2` (`SN/NESN`) overwritten from `CS+24`; `b7,b6,b5,b4,b1,b0` pass verbatim** |
| `0x01`, `0x41`, `0x51` | `8` | **`0x01`, `0x41`, `0x51`** | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim** |
| `0x02` (`120 B + 4 B` SW MIC) | `124` | **`0x02`** (`len=124`) | `1` | `c0c1c2c3c4c5c6c7` | **PASS verbatim (`CRYPT_EN=0`, `dur=1690 µs`)** |

### 2.2 Per-Subevent `SN`/`NESN` Control via `EM_BLE_CS+24` (`TXRXCNTL[15:8]`)

Sweeping `CS+24` upper byte with `TXDESC+2[7:0] = 0x00` (`len = 8`) on `FORMAT=2` proved the exact ESP32-C3 v0.4 silicon bitmap (**CONFIRMED**):

| `CS+24` Input | Raw OTA `S0` | `LEN` | `CS+24` After | Silicon Field Proven |
|---|---|---:|---|---|
| `0x0009` | `0x00` | `8` | `0x0009` | Baseline (`NESN=0, SN=0`) |
| **`0x1009` (`bit 12`)** | **`0x04`** (`b2=1`) | `8` | `0x1009` | **`CS+24[12]` = `NESN` (drives OTA `b2`)** |
| **`0x2009` (`bit 13`)** | **`0x08`** (`b3=1`) | `8` | `0x2009` | **`CS+24[13]` = `SN` (drives OTA `b3`)** |
| **`0x4009` (`bit 14`)** | **`0x11`** (`LLID=01, MD=1`) | **`0`** | `0x4009` | **`CS+24[14]` = `LAST_EMPTY` (forces ACL Empty PDU)** |
| `0x0109..0x0809`, `0x8009` | `0x00` | `8` | `0x0009` | Status/cleared bits |

Result: **Software controls all 8 bits of OTA Byte 0 per subevent** (`b7,b6,b5,b4,b1,b0` in `TXDESC+2[7:0]`; `b2=NESN` in `CS+24[12]`; `b3=SN` in `CS+24[13]`).

### 2.3 C3 `FORMAT=3` (Slave) RX Capture, `150 µs` Auto-Turnaround & `MD`/`CIE` Termination

nRF52840 Master transmitting raw 2M BLE packets into C3 `FORMAT=3` (`CS+2=0`, `CS+4=0x0005`, `rxwin=10000 µs`):

| Peer `S0` / `LEN` | C3 `TXDESC[0]` / `CS+24` | `MAXEVTIME` | C3 `RXDESC[0]` (`d1`, `d2`, payload) | `rxcnt` | `td0` / `cs24_out` | Observation |
|---|---|---|---|---:|---|---|
| `0x02` / `8 B` | `0x50` / `40 B`, `0x0009` | `1` | `d1=0x0080 d2=0x0802` (`a0..a7`) | `1` | `0x0000` / `0x1009` | Control `LLID=10` accepted, `NESN` toggled `0→1` |
| `0x00` / `8 B` | `0x50` / `40 B`, `0x0009` | `1` | `d1=0x00a0 d2=0x0800` (`a0..a7`) | `1` | `0x0000` / `0x1009` | `LLID=00` accepted (`d1[5]` flags `RXLLIDERR`, payload intact) |
| `0x10` (`CIE=1`) / `8 B` | `0x50` / `40 B`, `0x0009` | `1` | `d1=0x00a0 d2=0x0810` (`a0..a7`) | `1` | `0x0000` / `0x1009` | **`MAXEVTIME=1` cleanly stops at 1 exchange** |
| `0x40` (`NPI=1`) / `8 B` | `0x50` / `40 B`, `0x0009` | `1` | `d1=0x00a0 d2=0x0840` (`a0..a7`) | `1` | `0x0000` / `0x1009` | `b6=NPI` preserved verbatim in `d2` |
| `0x50` (`CIE+NPI`) / `8 B` | `0x50` / `0 B`, `0x0009` | `1` | `d1=0x00a0 d2=0x0850` (`a0..a7`) | `1` | `0x0000` / `0x1009` | `CIE+NPI` preserved; `MAXEVTIME=1` stops at 1 exchange |
| `0xFF` / `8 B` | `0x50` / `0 B`, `0x0009` | `1` | `d1=0x0040 d2=0x08ff` (`a0..a7`) | `1` | `0x8000` / `0x6009` | All 8 raw RX header bits preserved verbatim |
| `0x04` (`NESN=1`) / `8 B` | `0x40` / `40 B`, **`0x0009`** (`SN=0`) | `1` | `d1=0x0020 d2=0x0804` (`a0..a7`) | `1` | **`0x8000` / `0x7009`** | `peer.NESN != C3.SN` retires `TXDESC[0]` (`TXDONE=1`) and sets `LAST_EMPTY` (`0x4000`) |
| `0x04` (`NESN=1`) / `8 B` | `0x40` / `40 B`, **`0x2009`** (`SN=1`) | `1` | `d1=0x00a0 d2=0x0804` (`a0..a7`) | `1` | **`0x0000` / `0x3009`** | Matching `CS+24[13]=SN=1` transmits `TXDESC[0]` cleanly |
| `0x02` / **`124 B`** | `0x50` / `40 B`, `0x0009` | `1` | `d1=0x0080 d2=0x7c02` (`a0..a7`) | `1` | `0x0000` / `0x1009` | `120 B + 4 B` SW MIC RX cleanly accepted (`CRYPT_EN=0`) |
| `0x10` (`CIE=1`) / `8 B` | `0x50` / `40 B`, `0x0009` | `10` | `d1=0x00a0 d2=0x0810` + **`RXDESC[1] d1=0x0081`** | **`2`** | `0x0000` / `0x1009` | Confirms `CIE=1` triggers HW `MD=1` 2nd RX window when uncapped |
| `0x50` (`CIE+NPI`) / `8 B` | `0x50` / `0 B`, `0x0009` | **`0`** | `d1=0x00a0 d2=0x0850` + **`RXDESC[1] d1=0x0081`** | **`2`** | `0x0000` / `0x1009` | **Confirms `MAXEVTIME=0` = unlimited (must use `MAXEVTIME=1`, not `0`)** |
| `0x00` (`CIE=0`) / `8 B` | `0x00` (`CIE=0`) / `40 B` | `10` | `d1=0x00a0 d2=0x0800` | **`1`** | `0x0000` / `0x1009` | `CIE=0` closes immediately after 1 exchange |
| `0x00` (`CIE=0`) / `8 B` | **`0x10` (`CIE=1`)** / `40 B` | `10` | `d1=0x00a0 d2=0x0800` + **`RXDESC[1] d1=0x0081`** | **`2`** | `0x0000` / `0x1009` | **Proves `FORMAT=3` executed the `150 µs` TX turnaround on `LLID=00` and read C3's own `TXDESC[0]+2[4]`!** |
| `0x00` (`CIE=0`) / `8 B` | `0x10` (`CIE=1`) / `40 B` | **`1`** | `d1=0x00a0 d2=0x0800` | **`1`** | `0x0000` / `0x1009` | `MAXEVTIME=1` cleanly caps C3's own `CIE=1` to 1 exchange |

**Key `MD`/`CIE` insight:** The inverted polarity is benign in practice:
- Mid-event subevents (`CIE = 0`) appear as `MD = 0` → RW-BLE 5.0 hardware closes **immediately after 1 exchange** with zero wasted airtime.
- Closing subevents (`CIE = 1`) appear as `MD = 1` → capped at `1 × 625 µs` by `MAXEVTIME = 1` (and `CIE = 1` only occurs on the **final** subevent of the `ISO_Interval`, where no subsequent subevent follows for milliseconds).
- On `FORMAT=3` (Slave), chaining `TXDESC[0]` (retransmit) → `TXDESC[1]` (next PDU or `CIS Null` `0x40/0x50, len=0`) with `CS+24[13] = prev_SN` makes HW automatically select retransmit vs. advance at `150 µs` on incoming `peer.NESN` (preventing fallback to ACL Empty `0x11`).

---

## 3. Per-Hypothesis Verdict Table

| # | Hypothesis | Classification | Exact ROM / MMIO / Silicon Evidence |
|---|---|---|---|
| **1** | Mandatory `T_IFS = 150 µs` forces reuse of HW ACL FSM (`FORMAT=2/3`); single channel per CS program | **Confirmed Silicon Wall** *(but non-blocking because H2 passed!)* | Only 13 `CS+0[4:0]` formats exist in ROM/`libbtdm_app.a` (`2,3,4,5,6,8,9,10,11,14,15,28,29`); only `FORMAT=2` (Master) & `FORMAT=3` (Slave) do `150 µs` data-channel turnaround. `CS+22` (`HOPCNTL`, `r_lld_con_start` `0x4001ba36`) is latched once per ET program; neither `TXDESC` nor `RXDESC` carries a channel field. |
| **2** | ACL 5.0 vs. CIS 5.2+ Byte 0 header collision (`LLID=00`, `b6=NPI`, `SN/NESN`, inverted `MD/CIE`) | **Falsified (TX/RX bits & `SN/NESN`) / Workaroundable (`MD/CIE` via `MAXEVTIME=1`)** | Live C3 v0.4 ↔ nRF52840 RF receipts above: `TXDESC+2` passes `b7,b6(NPI),b5,b4(CIE),b1:b0(LLID)` verbatim (`0xFF → 0xF3`, `0x40 → 0x40`, `0x50/0 B → 0x50/0 B`); `CS+24[12]` drives `NESN`, `CS+24[13]` drives `SN`; `FORMAT=3` accepts `LLID=00`/`0x50`/`0xFF`/`124 B` and fires `150 µs` TX turnaround; `CIE=0` closes immediately (`MD=0`), `CIE=1` capped cleanly by `MAXEVTIME=1` (`CS+32=1`, not `0`). *(ROM `r_lld_con_rx` `0x4001a354` drops `LLID=00` in SW, which Flat-RT bypasses completely.)* |
| **3a** | ROM `LL_FEATURE_RSP` & `LL_CIS_*` (`0x1F..0x22`) interception on encrypted ACL | **Workaroundable in SW / `r_ip_funcs_p` Hooks** *(27 B LLCP buffer trap identified & solvable)* | `r_ip_funcs_p[0x4e4/4]` (`r_llm_le_features_get_hack`) is a writable DRAM slot (enables CIS bits `28/29`). **Trap 1:** `llc_llcp.o:r_lld_llcp_rx_ind_handler_hack` hardcodes `memcpy(sp+4, pdu, 27)` and `llcp_pdu_handler[0x1F..0x22]` are all `0` (`LL_UNKNOWN_RSP`); **Fix:** hook `r_ip_funcs_p[0x394/4]` (`r_lld_con_rx_llcp_check`, `0x40019e18`), which sees the full `272 B` HW-decrypted RX buffer (`RXDESC+18`) + `env+124` (`connEventCounter`) before `LLD_LLCP_RX_IND` is posted. **Trap 2:** `EM LLCP TX BUFFER` (`0x1C00`) is `27 B` max, too small for `36 B` `LL_CIS_REQ`; **Fix:** `r_lld_con_llcp_tx` (`0x4001c1c4`, `IP+0x368`) + `r_lld_con_tx_prog_new_packet` (`0x4001a99c`) take an 8-bit `length` (`elt+6`), raw 16-bit `buf_ptr` (`elt+4`), and auto-add `+4` MIC when `TXCRYPT_EN=1` (`env+132[6]`). Allocate `0x9C00+` (`256 B` ACL TX EM) for `36 B` `LL_CIS_REQ` and hook `IP+0x0f8` (`r_ble_util_buf_llcp_tx_free`) to free `buf_ptr >= 0x9C00` via ACL TX free. ACL anchor is directly readable in `lld_con_env[conhdl]` (`+4` coarse HS, `+8` fine hus, `+72` last anchor HS, `+100` interval HS, `+124` `eventCounter`; verified in `c3_coex_probe.c` and `r_lld_con_offset_get` `0x4001ced2`). |
| **3b** | Inline HW AES-CCM vs. SW/HW-AES Peripheral CCM | **HW Inline: Confirmed Silicon Wall / SW+HW-AES: Workaroundable (`52.5 µs` @ 120 B)** | `r_lld_con_tx_enc` (`0x4001cb66`) sets `CS+2[9]`, `r_lld_con_rx_enc` (`0x4001cbfc`) sets `CS+2[8]`, `r_lld_con_enc_key_load` (`0x4001cc92`) writes `SK` (`CS+44..58`), `IV` (`CS+60..66`), `TX/RXCCMPKTCNT` (`CS+68..78`). No AAD mask register exists in `CS` or `0x60031xxx` (HW hardcodes ACL AAD `0xE3`, missing `b6/NPI` mask `0xA3`). **Workaround (`CRYPT_EN=0`, `LEN=payload+4`):** verified OTA at `len=124 B` (`CRC=1` TX & RX), and **live ESP32-C3 v0.4 160 MHz HW-AES peripheral CCM benchmark** (`aes_hal_transform_block`, 500 iters) measured **`13.4 µs` (`0 B`), `33.0 µs` (`60 B`), `38.4 µs` (`80 B`), `47.0 µs` (`100 B`), `52.5 µs` (`120 B`)** per encrypt or decrypt+MIC (`~1.0–1.5%` CPU for stereo/voice). |
| **4** | `Sub_Interval` timing floor (Peripheral vs. Central) | **Confirmed Silicon/SW Wall for Commercial Central → C3 Peripheral; Workaroundable for C3 Central** | C3 needs `~250–300 µs` dead air between subevents as Central (`FORMAT=2`, `0 µs` pre-start → min `Sub_Interval ≈ 1,050–1,150 µs` for 1-way 120 B, `1,250–1,350 µs` for 2-way 80 B) and `~420–450 µs` as Peripheral (`FORMAT=3`, `175 µs` pre-start + `195 µs` push lead + `52 µs` teardown → min `Sub_Interval ≈ 1,150–1,250 µs` 1-way 120 B, `1,330–1,450 µs` 2-way 80 B). Commercial Centrals pack to BLE `T_MSS = 150 µs` (`Sub_Interval ≈ 884 µs` 1-way 120 B / `1,060 µs` 2-way 80 B), and `LL_CIS_RSP` (BLE 5.2 Vol 6 Part B §2.4.2.30) cannot negotiate `Sub_Interval`. Conversely, **C3 as CIS Central** dictates `Sub_Interval` in `LL_CIS_REQ`/`IND` (e.g., `1,500–2,500 µs`, compliant with BAP / Sony WH-CH730N `48_2_1` `10 ms` SDU). |

---

## 4. Measured ESP32-C3 v0.4 HW-AES BLE CCM CPU Budget (`160 MHz`, 500 iters)

| Payload Length | Encrypt (`cyc` / `µs`) | Decrypt + MIC (`cyc` / `µs`) | Raw HW AES Blocks (`blks` → `µs`) |
|---:|---:|---:|---|
| `0 B` | `2,150` / **`13.44 µs`** | `2,148` / **`13.43 µs`** | `3` → `4.74 µs` |
| `40 B` | `4,403` / **`27.52 µs`** | `4,403` / **`27.52 µs`** | `9` → `14.09 µs` |
| `60 B` | `5,273` / **`32.96 µs`** | `5,275` / **`32.97 µs`** | `11` → `17.20 µs` |
| `80 B` | `6,145` / **`38.41 µs`** | `6,146` / **`38.41 µs`** | `13` → `20.33 µs` |
| `100 B` | `7,526` / **`47.04 µs`** | `7,528` / **`47.05 µs`** | `17` → `26.57 µs` |
| `120 B` | `8,398` / **`52.49 µs`** | `8,398` / **`52.49 µs`** | `19` → `29.69 µs` |

---

## 5. Feasibility Matrix by Use Case

| Use Case | Feasibility | Key Enablers / Blockers |
|---|---|---|
| **C3 ↔ nRF52840** (unencrypted & encrypted, custom `Sub_Interval >= 1.5 ms`) | **GO** | Full Byte 0 + `SN`/`NESN` + `150 µs` turnaround + `124 B` SW-CCM verified on silicon. Both Central and Peripheral roles viable when `Sub_Interval >= 1.5 ms`. |
| **C3 Central → Commercial LE Audio Headphones** (e.g., Sony WH-CH730N/735N, encrypted, C3 chooses `Sub_Interval`) | **CONDITIONAL GO** | C3 chooses `Sub_Interval` (`1.5–2.5 ms`) in `LL_CIS_REQ`/`IND`, hooks `IP+0x4e4`/`0x394`/`0x368`/`0x0f8` for encrypted `36 B` `LL_CIS_REQ` + `LL_CIS_RSP`/`IND`, runs `FORMAT=2` (`MAXEVTIME=1`) + HW-AES CCM (`52.5 µs`/pkt). Main remaining work: ASCS/PACS GATT client + CSA#2 CIS channel hopping (`cisEventCounter` + subevent `prn_s`) + live Sony `LL_CIS_REQ` interop verification. |
| **Commercial Phone/PC Central → C3 Peripheral** (Android/Windows/macOS, encrypted, Central chooses `Sub_Interval`) | **NO-GO (General) / NARROW CONDITIONAL** | Commercial Centrals routinely pack `Sub_Interval` down to `T_MSS = 150 µs` (`~884–1,060 µs`), below C3 Peripheral's `~420–450 µs` dead-air rearm floor (`~1,150–1,450 µs` `Sub_Interval`), and `LL_CIS_RSP` cannot widen `Sub_Interval`. Only works if a specific Central honors `RTN=0` (`NSE=1`) on a single-CIS mono stream or voluntarily chooses `Sub_Interval >= 1.5 ms`. |

---

## 6. Recommendation & Minimal Proof-of-Concept Architecture

**Verdict: CONDITIONAL GO — pursue C3 as CIS Central (C3 ↔ nRF52840 first, then C3 Central → Sony WH-CH730N). Do NOT target general Commercial Central → C3 Peripheral.**

Minimal PoC architecture (building directly on `c3_rt_sched.c` + `c3_bis_crypto.c`):
1. **LLCP Shim (`4` `r_ip_funcs_p` hooks):** `0x4e4` (`r_llm_le_features_get_hack`, advertise CIS Central/Peripheral), `0x394` (`r_lld_con_rx_llcp_check`, capture full `0x1F..0x22` PDUs + `env+124`), `0x368` (`r_lld_con_llcp_tx`, inject `36 B` `LL_CIS_REQ` via `0x9C00+` ACL EM buf), `0x0f8` (`r_ble_util_buf_llcp_tx_free`, free `>= 0x9C00` to ACL pool).
2. **CIS Data Engine (`c3_rt_sched` `C3_RT_BIS` / `C3_RT_CIS`):** Schedule each CIS subevent as a `FORMAT=2` (Central) CS entry (`CS+2=0` `CRYPT_EN=0`, `CS+22=subevent_ch`, `CS+32=1` `MAXEVTIME=1`, `CS+24[13:12]=SN/NESN`, `TXDESC+2` raw CIS Byte 0 with `NPI`/`CIE`/`LLID`, `LEN=payload+4`).
3. **Crypto (`c3_bis_crypto.c` extension):** Pre-encrypt TX SDU + 4 B MIC (`AAD = hdr0 & 0xA3`, 39-bit `cisPayloadCounter` + direction bit) in task context (`52.5 µs` @ 120 B via ESP32-C3 HW AES); decrypt+verify RX in audio task.

---

## 7. Hardware Automatic ACK (`NESN` / `SN` / `T_IFS = 150 µs`) Analysis

### 7.1 Can RW-BLE 5.0 Automatically ACK CIS Packets Like Standard ACL?

**Yes — inside each subevent's `150 µs` turnaround (`FORMAT=3` Peripheral), with 3 critical CIS-vs-ACL differences that software must manage between subevents.**

In BLE CIS (Core Spec 5.2+ Vol 6 Part B §4.5.13.4), just like standard ACL, acknowledgment is carried in **`NESN` (Byte 0 bit 2)** of the `T_IFS = 150 µs` reply packet rather than a separate ACK packet type.

### 7.2 Silicon-Verified Hardware Auto-ACK Behavior (`FORMAT=3` Peripheral)

Observed directly on ESP32-C3 v0.4 (`cis_gate_turnaround.txt`):

1. **Valid-CRC CIS Data PDU (`LLID=00`, `NPI=0`, `rx.SN == CS+24[12]`):**
   - Example: `cs24_in = 0x0004` (`NESN=0, SN=0`), peer sends `s0 = 0x00` (`LLID=00, SN=0, NESN=0`).
   - Hardware verifies CRC24, flags `RXDESC.d1[5]` (`0x0020`, `RXLLIDERR`) without dropping the packet, **automatically toggles `CS+24[12]` (`NESN: 0 → 1`, `cs24_out = 0x1009`)**, and **automatically transmits `TXDESC[0]` `150 µs` later with `b2 = NESN = 1` stamped into OTA Byte 0**.
2. **Duplicate / unexpected `SN` (`rx.SN != CS+24[12]`):**
   - Example: `cs24_in = 0x0004` (`NESN=0`), peer sends `s0 = 0x08` (`SN=1`).
   - Hardware sets `RXDESC.d1[6]` (`0x0040`, `RXSNERR`), **holds `NESN = 0` (`cs24_out = 0x0009`)**, and automatically replies with `NESN = 0` at `150 µs`.
3. **Peer ACK / NACK of C3's own TX (`peer.NESN` vs. `CS+24[13]` `C3.SN`):**
   - `peer.NESN == C3.SN` (NACK / retransmit request): hardware keeps `TXDESC[0]` active (`td0 = 0x0000`) and retransmits `TXDESC[0]` at `150 µs`.
   - `peer.NESN != C3.SN` (ACK): hardware **retires `TXDESC[0]` (`TXDONE=1`, `td0 = 0x8000`)**, toggles `C3.SN` (`CS+24[13]`), and advances to `TXDESC[0].NEXTPTR` for the `150 µs` reply.

### 7.3 Three Mandatory Differences vs. Standard ACL Auto-ACK

| Behavior | Standard ACL (RW-BLE 5.0 HW) | BLE 5.2+ CIS Requirement | Verified Workaround on ESP32-C3 |
|---|---|---|---|
| **1. Empty TX Queue (`LAST_EMPTY`)** | When `TXDESC` queue empties, HW sets `CS+24[14]` (`LAST_EMPTY`) and synthesizes **ACL Empty PDU (`0x11`, `LLID=01, MD=1, LEN=0`)** *(proven in Test 2)*. | Empty reply MUST be a **CIS Null PDU (`0x40` / `0x50`, `LLID=00, NPI=1, LEN=0`)**. Sending `0x11` violates CIS framing. | **Never let `TXDESC` run empty (`CS+24[14]=0`).** Pre-stage a 2-node static **CIS Null ring** (`TXDESC_NULL_A ↔ TXDESC_NULL_B`, `hdr0 = 0x40` or `0x50`, `len = 0`, `TXDONE = 0`) for 1-way RX, or chain `TXDESC[0]` (audio) → `TXDESC[1]` (next audio or `TXDESC_NULL`) for 2-way. HW still injects the live `NESN` ACK automatically at `150 µs`. |
| **2. Incoming `CIS Null PDU` (`NPI=1`)** | HW ignores `b6` (`NPI`) and toggles `CS+24[12]` (`NESN`) whenever `rx.b3 == local.NESN` *(proven in Test 3A: peer `0x40`/`0x50` flipped `cs24_out` to `0x1009`)*. | `SN` in a `CIS Null PDU` (`NPI=1`) is `RFU` and **MUST NOT advance `NESN`**. | **C3 Central (`FORMAT=2`):** Zero impact — Central sends first and closes (`MAXEVTIME=1`); software checks `rx_s0 & 0x40` between subevents and suppresses the `NESN` advance before programming the next subevent's `CS+24[12]`.<br>**C3 Peripheral (`FORMAT=3`):** Benign for standard `C→P` audio streams (Central sends `NPI=0` until all `BN` payloads are ACKed, then switches to `NPI=1` / `CIE=1` when no longer awaiting `C→P` ACKs; software restores true `NESN` in `CS+24[12]` before the next subevent). |
| **3. Flush Timeout (`FT`) & Multi-Channel Subevents** | ACL retransmits indefinitely until ACKed and can run multiple exchanges in one CS event. | CIS flushes un-ACKed payloads after `FT` ISO events, hops to a new CSA#2 subevent channel every subevent, and closes on `CIE=1`. | Run **1 CS program per subevent (`MAXEVTIME=1`)**: let HW perform the intra-subevent `150 µs` CRC → `NESN` → TX turnaround (`FORMAT=3`), while **software owns the authoritative CIS `SN`/`NESN`/`FT`/`CIE` state machine between subevents** and writes exact `CS+24[13:12]` + `TXDESCPTR` for each subevent. |

### 7.4 Role Summary: Central (`FORMAT=2`) vs. Peripheral (`FORMAT=3`)

- **C3 as CIS Central (`FORMAT=2`):** Central always transmits first (`C→P`) and receives the Peripheral's reply (`P→C`), then closes (`MAXEVTIME=1`). The ACK for a received `P→C` packet is sent on the **next subevent** (`Sub_Interval` later), not `150 µs` later in the same subevent. Software inspects `RXDESC` (checking CRC, `NPI`, `SN`, `NESN`, `CIE`, `FT`) and writes the exact `CS+24[13:12]` (`SN`/`NESN`) for the next subevent — giving **100% spec-compliant CIS ACK/NACK/FT behavior with zero hardware `NPI` ambiguity**.
- **C3 as CIS Peripheral (`FORMAT=3`):** Hardware **does** automatically ACK incoming `C→P` CIS Data PDUs at `T_IFS = 150 µs` (CRC check → `NESN` toggle → `TXDESC` transmission with updated `NESN`), provided `CS.TXDESCPTR` always has a pre-staged `CIS Null` (or chained audio → `CIS Null`) descriptor so `LAST_EMPTY` (`0x11`) never fires, and software reconciles `CS+24[13:12]` between subevents for `FT` and `NPI=1`.

---

## 8. Final Pre-PoC Silicon Edge Cases (Track A Receipts)

Verified live on **ESP32-C3 v0.4** (`/dev/cu.usbmodem13201`, `act_id=7`, `CS+2=0x0007`, `CS+4=0x0005`, `CS+28=TXDESC[0]`, `WHIT_DSB=0`, `2M PHY`, ch 22 `2450 MHz`, `AA=0x5A3CC3A5`, `CRCInit=0x555555`) ↔ **nRF52840 raw `NRF_RADIO`** (`TIFS=150 µs`).

### 8.1 Track A.1 — `MAXEVTIME = 1` (`625 µs`) with Full `124 B` Payload + `CIE = 1` + `150 µs` Turnaround

**Verdict: PASS — RW-BLE 5.0 evaluates `MAXEVTIME` only BEFORE starting a 2nd TX/RX pair; it NEVER truncates or aborts the 1st `124 B` + `150 µs` + `P→C` exchange (even up to `1,070 µs`).**

| Test Case | Role / Params | C3 Receipt | nRF Wire Receipt | Verdict |
|---|---|---|---|---|
| **A1.1a** `FORMAT=2` `124 B` `CIE=1` (`0x10`) | `maxev=1`, `P→C` reply at `150 µs` | `dur=1696us rxcnt=1 RXDESC[0] d1=0x00a0 rssi=-48 cs24_out=0x1009` | `rx1=1 crc=1 s0=0x10 len=124 h=c0..c7 tx=1/1 rx2=0` | **PASS** — 1st exchange (`>= 734 µs > 625 µs`) finishes with CRC OK, zero 2nd TX |
| **A1.1b** `FORMAT=2` `124 B` `CIE=1` (`0x12`) | `maxev=1`, `P→C` reply at `150 µs` | `dur=1696us rxcnt=1 RXDESC[0] d1=0x00a0 rssi=-47 cs24_out=0x1009` | `rx1=1 crc=1 s0=0x12 len=124 h=c0..c7 tx=1/1 rx2=0` | **PASS** — framed `LLID=10` + `CIE=1` clean 1-exchange stop |
| **A1.1d** `FORMAT=2` `84 B` `CIE=1` (`0x10`) | `maxev=1`, `P→C` reply at `150 µs` | `dur=1536us rxcnt=1 RXDESC[0] d1=0x00a0 rssi=-47 cs24_out=0x1009` | `rx1=1 crc=1 s0=0x10 len=84 h=c0..c7 tx=1/1 rx2=0` | **PASS** — `84 B` (`380 µs`) + `150 µs` + reply completes, zero 2nd TX |
| **A1.1e** `FORMAT=2` `124 B` `CIE=1` (`0x10`) | **`maxev=2`** (`1250 µs`) | `dur=2592us rxcnt=2 RXDESC[1] d1=0x0081` | `rx1=1 crc=1 s0=0x10 len=124 tx=1/1 rx2=1 crc2=1 s0_2=0x14 len2=124 dt2=701us` | **Confirms `MAXEVTIME=2` causes runaway 2nd `124 B` TX** — MUST use `MAXEVTIME=1` |
| **A1.2a** `FORMAT=3` RX `124 B` `CIE=1` (`0x10`) | `maxev=1`, C3 replies Null (`0x50, 0 B`) | `rxcnt=1 RXDESC[0] d1=0x00a0 d2=0x7c10(len=124) cs24_out=0x1009` | `rx=1 crc=1 s0=0x54 len=0 t_addr=183us t_end=183us` | **PASS** — `124 B` + `150 µs` + `0 B` Null (`734 µs`) completes with `CRC=1`, `rxcnt=1` |
| **A1.2b** `FORMAT=3` RX `124 B` `CIE=1` (`0x12`) | `maxev=1`, C3 replies Null (`0x50, 0 B`) | `rxcnt=1 RXDESC[0] d1=0x0080 d2=0x7c12(len=124) cs24_out=0x1009` | `rx=1 crc=1 s0=0x54 len=0 t_addr=183us t_end=183us` | **PASS** — `LLID=10` + `CIE=1` clean 1-exchange stop |
| **A1.2c** `FORMAT=3` RX `124 B` `CIE=1` (`0x10`) | `maxev=1`, C3 replies **`84 B`** (`0x10, 84 B`) | `rxcnt=1 RXDESC[0] d1=0x00a0 d2=0x7c10(len=124) cs24_out=0x1009` | `rx=1 crc=1 s0=0x14 len=84 t_addr=183us t_end=518us h=c0..c7` | **PASS** — full **`1,070 µs`** (`540 + 150 + 380 µs`) exchange finishes with `CRC=1`, `rxcnt=1` |
| **A1.2d** `FORMAT=3` RX `84 B` `CIE=1` (`0x10`) | `maxev=1`, C3 replies **`84 B`** (`0x10, 84 B`) | `rxcnt=1 RXDESC[0] d1=0x00a0 d2=0x5410(len=84) cs24_out=0x1009` | `rx=1 crc=1 s0=0x14 len=84 t_addr=183us t_end=549us h=c0..c7` | **PASS** — full **`910 µs`** 2-way voice exchange finishes with `CRC=1`, `rxcnt=1` |

**Important short-packet `MAXEVTIME = 1` edge case caught in A.3 (`len = 0` Null+Null = `238 µs < 625 µs`):**
- When a `FORMAT=2` subevent sends a **very short packet** (e.g. `0 B` CIS Null `0x40`/`0x50` whose full exchange finishes in `~238 µs < 625 µs` `MAXEVTIME = 1`), RW-BLE 5.0 STILL sees `~387 µs` remaining in slot 0:
  - If `CIE = 0` (`MD = 0`) AND `peer.NESN != C3.SN` (ACK, `A3.3`), C3 closes cleanly after 1 exchange (`rxcnt=1, rx2=0`).
  - If `CIE = 1` (`MD = 1`, `A3.2`/`A3.4`) OR `peer.NESN == C3.SN` (NACK, `A3.1`), C3 transmits a **2nd packet** at `dt2 = 183–213 µs` (`s0_2 = 0x44` on NACK retransmit, or `s0_2 = 0x05` ACL Empty when `TXDESC[0]` was retired and `MD = 1`)!
  - **PoC mitigation for `FORMAT=2` short/Null subevents (`< ~100 B`):** On `FORMAT=2` Central, `CIS Null` (`NPI=1`) subevents occur only when `C→P` has finished its `BN` payloads (typically polling a Peripheral for reverse audio or closing with `CIE=1`). For short packets where `tx_us + 150 + rx_us < 625 µs`:
    1. Keep `CIE = 0` (`MD = 0`) until the final subevent and set `CS+24[13]` (`SN`) to `!expected_peer_NESN` on `NPI=1` so `TXDESC[0]` retires cleanly on ACK (`A3.3`: `rx2 = 0`), OR
    2. For a short `CIE = 1` closing Null where `peer` has already closed its radio on `CIE = 1`, either issue an immediate `RFTEST_ABORT` (`0x60031000 |= 0x04000000`) inside `RXINT` (`status == 2`) once `RXDESC[0]` is received, or rely on the peer having already closed its RX window on `CIE = 1`.
    3. **Closed `MD_DSB` hypothesis (see §8.4):** Live silicon probing proved `MD_DSB` is `RWBLECNTL[20]` (`0x00100000`, already `1` at boot) and lets `TXDESC+2[4]` pass verbatim while HW still honors `MD=1` for continuation — it does **not** force single-exchange termination when `CIE=1` on `< 625 µs` packets. However, `NESN_DSB` (`[18]`) and `SN_DSB` (`[19]`) are **CONFIRMED** and let software stamp `NESN`/`SN` directly in `TXDESC+2[3:2]` (useful for `NPI=1` / `CIS Null`). Also ensure the custom CIS RX drain filters `RXDESC` error bits (incl. bit 3 `0x0008` `RXCRCERR`) before running SW AES-CCM.

### 8.2 Track A.2 — Exact `SK` & `IV_ACL` Layout in `EM_BLE_CS` + Live `IV_CIS` HW-AES CCM Verification

Disassembly of `r_lld_con_enc_key_load` (`0x4001cc92`, `esp32c3_rev3_rom.elf`), `r_llc_loc_encrypt_proc_continue` (`0x4000e8dc`), and `r_rwip_aes_encrypt` (`0x4002f3a2`), verified **live on ESP32-C3 v0.4** against Python `cryptography.AESCCM`:

| Field | `EM_BLE_CS` Byte Offset | Halfwords | Byte Order in `EM_BLE_CS` | Usage in ESP32-C3 `aes_hal` CIS CCM |
|---|---|---|---|---|
| **`SK`** (16 B) | **`CS+44 .. CS+59`** | `cs[22..29]` | **NIST FIPS-197 MSByte-first** (`CS[44+i] = rw_sk[15-i]`) | **`r_lld_con_enc_key_load` (`0x4001cd9a..0x4001cdca`) ALREADY reverses RW-BLE's LSB-first `SK` into MSByte-first!** Read `CS[44..59]` linearly and pass **directly** to `aes_hal_setkey(sk, 16, ESP_AES_ENCRYPT)` with **ZERO byte reversal**. |
| **`IV_ACL`** (8 B) | **`CS+60 .. CS+67`** | `cs[30..33]` | **BLE LSByte-first** (`IVm[0..3] \|\| IVs[0..3]`) | Read `CS[60..67]` linearly; derive `IV_CIS[0..3] = IV_ACL[0..3] ^ CIS_AA_le[0..3]`, `IV_CIS[4..7] = IV_ACL[4..7]`; place `IV_CIS[0..7]` directly at `nonce[5..12]`. |
| **`TX/RXCCMPKTCNT`** | `CS+68 .. CS+79` | `cs[34..39]` | Zeroed by `r_lld_con_enc_key_load` (`0x4001cce8..0x4001cd60`) | Unused by SW CIS CCM (`CRYPT_EN=0`). |

**Live ESP32-C3 v0.4 silicon & Python RFC 3610 cross-check receipts:**
- Inputs: `LTK_msb = 4c68384139f574d836bcf34e9dfb01bf`, `SKD_msb = 79685746352413021302f1e0dfcdbeac`, `IV_ACL_le = 24abdcbabebaafde`, `CIS_AA = 0x5A3CC3A5`, `cisPayloadCounter = 0x0123456789`, `hdr0 = 0x5E` (`AAD = hdr0 & 0xA3 = 0x02`), 40 B plaintext `plain[i] = (3*i + 1) & 0xFF`.
- `RW_AES_OUT` (`0x600310b0` HW AES on LSB-first inputs): `6e7f96b5f7d4b3fb1882e211397f8b24` (exact reverse of `NIST AES(LTK_msb, SKD_msb)`).
- `EM_BLE_CS[44..59]` after `r_lld_con_enc_key_load()`: **`248b7f3911e28218fbb3d4f7b5967f6e`** (exact `NIST AES(LTK_msb, SKD_msb)`!).
- `EM_BLE_CS[60..67]` after `r_lld_con_enc_key_load()`: **`24abdcbabebaafde`** (`IV_CIS = 8168e0e0bebaafde`).
- **`C→P` (`directionBit = 1`):** `CT = d6b45667be5b3dda89694f6c287c0d68fa52963d6467e931de8ee5eadd03c57e026708b49df58511`, `MIC = 399d2c7a` → **On-chip decrypt `ok=1`, Python `AESCCM` match = `True`**.
- **`P→C` (`directionBit = 0`):** `CT = 03cd26903ceb3f2bac5f6b62a0537079e0eb33ad22bc9e7c9c2235208e8ca8e6f5080a6e398bd45c`, `MIC = b86ea0bf` → **On-chip decrypt `ok=1`, Python `AESCCM` match = `True`**.

### 8.3 Track A.3 — `FORMAT=2` (Central) `NPI = 1` (`0x40`/`0x50`) & `SN` Bit Passthrough

All four cases verified live on ESP32-C3 v0.4 (`CS+24[14] = LAST_EMPTY = 0`, `TXDESC+2` `len = 0`) captured by nRF52840 raw 2M RX:

| `TXDESC+2` (`hdr0`, `len`) | `CS+24` Input | Raw OTA `S0` / `LEN` | `CRC` | Result |
|---|---|---|---:|---|
| `0x40` (`NPI=1, CIE=0`), `0 B` | `0x0009` (`SN=0`) | **`0x40` / `0 B`** | `1` | **PASS verbatim** (`0x11` ACL Empty NOT substituted) |
| `0x50` (`NPI=1, CIE=1`), `0 B` | `0x0009` (`SN=0`) | **`0x50` / `0 B`** | `1` | **PASS verbatim** |
| `0x40` (`NPI=1, CIE=0`), `0 B` | `0x2009` (`SN=1`) | **`0x48` / `0 B`** | `1` | **Confirmed:** `CS+24[13]` drives OTA `b3 (SN)` even when `NPI=1` — clear `CS+24[13]=0` if spec-clean `SN=0` is desired on `NPI=1` |
| `0x50` (`NPI=1, CIE=1`), `0 B` | `0x2009` (`SN=1`) | **`0x58` / `0 B`** | `1` | **Confirmed:** `b3 (SN)` + `b4 (CIE)` + `b6 (NPI)` all active simultaneously |

### 8.4 `RWBLECNTL` (`0x60031000`) `MD_DSB` / `SN_DSB` / `NESN_DSB` Silicon Receipts (`2026-12-29`)

Verified live on **ESP32-C3 v0.4** (`/dev/cu.usbmodem13201`, controller `[51d9dfd]`, standalone `c3_rwblecntl_probe` ELF `2c4592d95...` / `5441f0a3b...`, `r_sch_prog_push` wrapper restoring `0x60031000` on `ENDEVT` `status != 2,3`) against macOS CoreBluetooth (`2M PHY`, `20 B` GATT notification bursts `< 625 µs`):

- **Safe idle writability mask (`bits 0..23`):** `orig = 0x0010070f`, **`rw_mask_0_23 = 0x001ff7ff`** (bits `0..10` and `12..20` are physically implemented RW flip-flops; bits `11, 21, 22, 23` read back `0`). Note the non-uniform shift vs. DA14585 (`TYP=0x07`): `CRC_DSB`/`WHIT_DSB` shift `-4`, whereas `NESN_DSB`/`SN_DSB`/`MD_DSB` shift **`-2`** (leaving writable bits `[17:16]` in between).

| `0x60031000` Bit | Mask | Function (CONFIRMED on C3 v0.4) | Live Silicon Evidence |
|---:|---|---|---|
| **`[13]`** | `0x00002000` | **`CRC_DSB`** | `T7`: `rwctl=0x0010270f` caused `tx=0`, `tx0=148c->148c` (unacked), `rxd=[0000/0005, 0001/0005]` (Mac dropped bad-CRC TX and closed event). |
| **`[14]`** | `0x00004000` | **`WHIT_DSB`** | Confirmed in ROM `r_lld_test_start` and prior OTA tests. |
| **`[18]`** | `0x00040000` | **`NESN_DSB`** | Run 1 (`T4`/`T6`, `TXDESC+2[2]=0`): Mac saw `NESN=0` NACK and retransmitted (`rxd[1]=0040/0005`, `0040/0001` `RXSNERR`) on every event while C3 TX `4/4` succeeded. Run 2 (`T6`, `TXDESC+2[2]=1`, `tx1=1b16`): Mac saw `NESN=1` ACK and advanced `SN 0->1` (`rxd=[0000/0005, 0000/0009]`, `RXSNERR=0`, `cs24=400b->400b`). Proves `[18]=1` forces `TXDESC+2[2]` (`NESN`) verbatim onto air and freezes `CS+24[12]`. |
| **`[19]`** | `0x00080000` | **`SN_DSB`** | Run 1 (`T5`/`T8`, `TXDESC+2[3]=0`): Mac received **`0/4`** notifications (`rxd=[0000/0005, 0000/000d, 0000/0005]`, Mac `NESN=1` stuck rejecting duplicate `SN=0`). Run 2 (`T5`, `TXDESC+2[3]=1`, `tx1=1b1a`): Mac expecting `SN=0` rejected `(5,0)` and delivered only `(5,1)` after restore. Proves `[19]=1` forces `TXDESC+2[3]` (`SN`) verbatim onto air. |
| **`[20]`** | `0x00100000` | **`MD_DSB`** *(default `1` in ROM `0x00100600`)* | `T2` (`[20]=1`, forced `TXDESC[0].MD=0` `tx1=1b02`): HW obeyed `TXDESC.MD=0` and closed after **`rx=1`** (`seq=11,13,14`, `dur=1208..1317 µs`) despite queued `TXDESC[1]`. `T3` (`[20]=0`, same `TXDESC[0].MD=0` `tx1=1b02`): HW **ignored** `TXDESC.MD=0` and auto-asserted `MD=1` (`rx=2, 3, 2`, `seq=17..19`). `T6`/`T7` (`MAXEVTIME=1`, `MD=1`): still ran `rx=2` on `< 625 µs` 20 B bursts. |

**CIS PoC design takeaway:**
1. **`MD_DSB` (`[20]`) cannot suppress a 2nd exchange when `CIE = 1` (`b4 = 1`) on `< 625 µs` `FORMAT=2` packets** — `[20]` is already `1` at boot (`0x0010070f`) specifically so `TXDESC+2[4]` passes verbatim onto air, and clearing `[20] = 0` would overwrite `CIE` from the TX queue. Keep `[20] = 1` and retain the §8.1 mitigations (`MAXEVTIME = 1` for `>= 84 B`, and `RFTEST_ABORT` on `RXINT` / peer close for `< 625 µs` `CIE = 1` CIS Nulls).
2. **`NESN_DSB` (`[18]`) and `SN_DSB` (`[19]`) ARE a direct CIS simplification:** setting `[18] = 1` (`NESN_DSB`) and/or `[19] = 1` (`SN_DSB`) during a CIS subevent (restoring on `ENDEVT`) lets software stamp exact `NESN`/`SN` directly in `TXDESC+2[3:2]` and prevents HW from spuriously toggling `NESN` on `NPI = 1` (`CIS Null`) or driving `SN` from `CS+24[13]`.


