# External Reference Audit: `simantic-dev/esp-open-radio`

> **Provenance:** Audited [https://github.com/simantic-dev/esp-open-radio](https://github.com/simantic-dev/esp-open-radio) at commit `3e1e82af4b52d67455e9db253711a906b88e9741` (`2026-12-29`, MIT License, Copyright 2026 The esp-open-radio contributors).
>
> **Guideline compliance:** Per [ceva_rwble_reference_guideline.md](ceva_rwble_reference_guideline.md), every fact below carries an explicit confidence tag:
> - **CONFIRMED (C3)** — verified against our pinned ESP32-C3 ECO3 ROM / `libbtdm_app.a` and/or live ESP32-C3 v0.4 silicon.
> - **EXTERNAL MEASURED (S3 / C3)** — measured on hardware by `esp-open-radio`, not yet independently re-verified by `esp32c3-iso`.
> - **HYPOTHESIS** — derived from ESP32-S3 measurements or third-party CEVA licensee datasheets (`DA14585` / `DA14531`); must be verified on live ESP32-C3 v0.4 silicon before production use.

---

## 1. Architectural Verdict: `blecore` vs. `esp32c3-iso`

`esp-open-radio` implements an open-source clean-room BLE Link Layer (`components/blecore`) that replaces `libbtdm_app.a` on ESP32-C3 / ESP32-S3 (still calling Espressif's `esp_phy_enable()` for analog calibration) plus a comprehensive radio register reference (`docs/open-phy-register-map.md`).

**Do NOT replace `libbtdm_app` + `c3_rt_sched` with `blecore` in `esp32c3-iso`:**

| Capability | `esp-open-radio` (`components/blecore`) | `esp32c3-iso` (`libbtdm_app` + `c3_rt_sched`) |
| --- | --- | --- |
| **LE 2M PHY** | RX bit found (`CS+4[2]`), **2M TX not found** (`E111`); 1M-only | Full 2M RX & TX verified (BIS RX, BIS TX, CIS probes, ACL 2M) |
| **Extended / Periodic Adv** | Not implemented | Stock ROM ExtAdv + PerAdv + dynamic `BIGInfo` ACAD hook (`IP+0x798`) |
| **Concurrency / Arbiter** | Single-link global `s_conn`, polling `wait_raw()` | ISR-driven Flat-RT arbiter (`c3_rt_sched.c`) running 2-BIS stereo + macOS ACL + ADV simultaneously |
| **AES-CCM** | Software `mbedtls` (`~1.4 ms`/pkt in `E117`) | Inline HW CCM for ACL; `52.5 µs` @ 120 B HW-AES peripheral CCM for BIS/CIS |
| **RW-BLE `0x60031xxx` depth** | Clean-room black-box traces (`0x32c`/`0x38c`/`0x0f0` unknown; `TXDESC+2[4]` vs `CS+24[14]` misread in `E115`) | ROM-anchored (`0x32c+4*act_id` COEX/PTI, `0x2d8` IRQ FIFO, full `CS`/`TXDESC`/`RXDESC` maps) |

**What IS genuinely valuable from `esp-open-radio`:** their **analog-bus / Front-End / RF register sweeps** (which our project never mapped in full), one **untested `RWBLECNTL` bit hypothesis** for CIS, **ESP32-S3 core equivalence** + C3 silicon quirks, and **standalone nRF Sniffer / BLE ARQ spec-check bench scripts**.

---

## 2. Analog-Bus Synthesizer Tuning (`0x62` / `0x63`) — Candidate Unlock for Odd IEEE 802.15.4 RX Channels

### 2.1 Analog-I2C Bus Access on ESP32-C3 (`EXTERNAL MEASURED (C3)`, `E75`/`E178`)

- **Command word (`0x6000E004`):** `[7:0]` block ID, `[15:8]` register index, `[23:16]` data byte (returned on read), `[24]` write (`0x01000000`), `[25]` busy, `[26]` read (`0x04000000`).
- **Select & routing:** clear block's select bit in `ANA_CONFIG_REG` (`0x6000E044`, keeping other bits in `[17:8]` high), clear routing bits in `0x6000E048` (`~0x1FFF0`), execute `0x6000E004`, poll bit `25` clear, restore `0x6000E048` and `0x6000E044`.
- **Power bits (`RTC_CNTL_ANA_CONF`, `0x60008034`):** `PLL_I2C_PU` (`bit 31`), `CKGEN_I2C_PU` (`bit 30`), `RFRX_PBUS_PU` (`bit 28`), `TXRF_I2C_PU` (`bit 27`).
- **C3 block select bits (`0x6000E044`):** `0x62 -> 11` (PLL/VCO), `0x63 -> 9` (PLL fractional divider), `0x64 -> 8` (RX chain), `0x65 -> 16` (ADC/DAC clocks), `0x66 -> 17` (BBPLL), `0x67 -> 10` (gain/DC tables, no power bit), `0x6A -> 13` (bias), `0x6B -> 12` (TX RF trims), `0x6D -> 14` (regulators).

### 2.2 Fractional-N Synthesizer Formula (`EXTERNAL MEASURED (S3)`, `E247`; **`HYPOTHESIS` on C3**)

ESP32-S3 and ESP32-C3 share byte-for-byte identical power-on defaults across analog blocks `0x62`, `0x63`, `0x64`, `0x65`, `0x67[0..35]`, and `0x6B`, as well as 41/41 identical Front-End (`0x60006000`) words (`open-phy-register-map.md` Tables 5-1 & 5-4). On ESP32-S3 (`E247`), two-board carrier measurement established:

$$\text{carrier} = 30\text{ MHz} \times \left(80 + \texttt{0x63.3}[1:0] + \frac{(\texttt{0x63.4} \ll 8) \mid \texttt{0x63.5}}{65536}\right)$$

| Register | Bits | Measured Weight (S3) | Notes |
| --- | --- | --- | --- |
| `0x63.3` | `[1:0]` | `30 MHz` / `60 MHz` | Integer part `N = 80 + [1:0]` (`N = 80, 81, 82` for 2400–2490 MHz thirds); requires updating coarse code `0x62.1` |
| `0x63.4` | `[7:0]` | `117.1875 kHz` (`[0]`) to `15 MHz` (`[7]`) | High byte of 16-bit fractional word |
| `0x63.5` | `[7:0]` | `457.76 Hz` (`[0]`) to `58.59 kHz` (`[7]`) | Low byte of 16-bit fractional word |
| `0x63.0` | `[3]` | Fraction enable | Inverting snaps carrier to integer `30 MHz * N` (`2430`/`2460 MHz`) |
| `0x62.1` | `[7:0]` | `~1.45 MHz/code` (coarse VCO) | Loop holds lock over `~20 MHz` via `0x63.4`/`0x63.5` **without** touching `0x62.1` |

### 2.3 Application to `esp32c3-iso` IEEE 802.15.4 Odd-Channel RX & TX (**`CONFIRMED (C3 v0.4)`**, `2026-12-29`)

- Using the analog-I2C `0x62.1` / `0x63.3/.4/.5` synthesizer formula above as an **in-silicon RF frequency probe** on ESP32-C3 v0.4 (`c3_i154_odd_probe`, ELF `c228717a7`), we confirmed an even cleaner native mechanism: **`EM[0x0100 + linear_k]`** (initialized by ROM `r_rf_em_init` to `0, 2, ..., 78`) directly indexes `libphy.a:get_rf_freq_init`'s pre-calibrated 85 × 1 MHz HW RFPLL freq-RAM in exact **1 MHz steps** for both `FORMAT=29` RX (`+2.0 MHz` high-side Low-IF, e.g. `em_ft=3` → `LO = 2407000 kHz` for `2405 MHz` ch 11) and `FORMAT=2` TX (`0 MHz` zero-IF, `em_ft=3` → `LO = 2405000 kHz`) with factory-calibrated VCO coarse codes (`r62.1`) and **zero runtime analog-I2C pokes**.
- Live OTA verification against a real Zigbee2MQTT network on **channel 11 (`2405 MHz`, `em_ft[1] = 3`)** decoded CRC-16 valid IEEE 802.15.4 Imm-ACKs (`fcf=0200 seq=48/55 rssi=-72/-71 dBm lqi=97/102`) under `C3_I154_POLARITY_NEG_DF` (`AA=0xB9B3AF70`), unlocking **all 16 IEEE 802.15.4 channels (`11..26`)** in `c3_i154_phy.c` / `c3_i154_radio.c` and locking the absolute real-world O-QPSK polarity. See [`ble_phy_802154_feasibility.md`](ble_phy_802154_feasibility.md#42-odd-802154-channels-1125-1-mhz-offset--confirmed-go-2026-12-29).

---

## 3. Live Front-End (`0x60006000`), RF (`0x6001C000`) & Analog Map + Reset Quirk

From `open-phy-register-map.md` §4.1 & §5.6 (`EXTERNAL MEASURED (S3)`, 41/41 FE words and 193/193 RF addresses match C3; **`HYPOTHESIS` on C3 until exercised**):

| Block / Offset | Bits | Observed Live-Receiver / TX Effect (S3) | Relevance to `esp32c3-iso` |
| --- | --- | --- | --- |
| `0x60006000 + 0x078` | `[10:2]` (Q), `[21:13]` (I), `[30:28]` | Static RX DC-offset codes & I/Q balance | Useful if tuning raw IQ capture (`0x60033d5c`) |
| `0x60006000 + 0x07C` | `[27]` | RX I/Q imbalance correction enable | Raw IQ capture calibration |
| `0x60006000 + 0x088` | `[23:19]` | Post-ADC digital RX gain (`2.3..16 dB` steps) | Raw IQ / sensitivity testing |
| `0x60006000 + 0x100` | `[21:20]` | RX filter bandwidth select | Raw IQ / 802.15.4 channel-filter experiments |
| `0x60006000 + 0x180` | `[7:0]` | TX level (`-20.6 dB` when inverted) | TX RF bench debugging |
| `0x6001C000 + 0x0B8` | `[0]` | Forces reported AGC gain index to `0` without changing samples | Manual AGC hold candidate |
| `0x6001C000 + 0x13C` | `[21:19]` | Steps AGC gain index by `+2`, `-4`, `-8` | Manual AGC hold candidate |
| `0x6B.1..8` | 18 bits | TX RF gain/power trims (`1.0..3.7 dB` per bit) | TX RF calibration reference |

- **Hardware Reset Persistence Quirk (`EXTERNAL MEASURED (C3/S3)`):** A chip soft/CPU reset does **not** reset analog blocks (`0x62..0x6D`) or the Wi-Fi MAC (`0x60033000`). Clearing and re-setting the `RTC_CNTL_ANA_CONF` power bits (or entering deep sleep) resets `0x62..0x6B`; block `0x67` only resets via the chip `EN` pin. Always restore modified analog/FE registers cleanly during RF probe firmware runs.

---

## 4. `RWBLECNTL` (`0x60031000`) Override Bits for CIS (`CONFIRMED (C3 v0.4)`, `2026-12-29`)

- `esp-open-radio`'s DA14585/DA14531 register transcription (`docs/rw-ble-registers.md`) documented `CRC_DSB`/`WHIT_DSB`/`CRYPT_DSB`/`NESN_DSB`/`SN_DSB`/`MD_DSB` at bits `17..22`.
- **Live ESP32-C3 v0.4 silicon probe (`2026-12-29`, `c3_rwblecntl_probe` vs. macOS CoreBluetooth `2M PHY`; full receipts in [`cis_feasibility_audit.md`](cis_feasibility_audit.md#84-rwblecntl-0x60031000-md_dsb--sn_dsb--nesn_dsb-silicon-receipts-2026-12-29)):**
  - Safe idle writability mask (`0..23`): `orig = 0x0010070f`, **`rw_mask_0_23 = 0x001ff7ff`** (bits `11, 21, 22, 23` non-writable).
  - **`[13]` = `CRC_DSB`** (`CONFIRMED`), **`[14]` = `WHIT_DSB`** (`CONFIRMED`), **`[18]` = `NESN_DSB`** (`CONFIRMED`, forces `TXDESC+2[2]` onto air & freezes `CS+24[12]`), **`[19]` = `SN_DSB`** (`CONFIRMED`, forces `TXDESC+2[3]` onto air), **`[20]` = `MD_DSB`** (`CONFIRMED`, already **`1` at boot** in `0x00100600` so `TXDESC+2[4]` passes verbatim; clearing `[20]=0` makes HW auto-compute `MD` from the TX queue).
  - **CIS verdict:** The single-exchange `MD_DSB` shortcut hypothesis is **FALSIFIED** on C3 (`[20]=1` is already active at boot and HW still opens a 2nd exchange on `< 625 µs` `MD=1` bursts even with `MAXEVTIME=1`; retain §8.1's `RFTEST_ABORT` on `RXINT` / peer close for short `< 625 µs` `CIE=1` CIS Nulls). Conversely, **`NESN_DSB` (`[18]`) and `SN_DSB` (`[19]`) are CONFIRMED** and provide clean per-descriptor `NESN`/`SN` control for CIS `NPI=1` Null PDUs.

---

## 5. ESP32-S3 Equivalence & C3 v0.4 Silicon Quirks

1. **ESP32-S3 carries the exact same RW-BLE core as ESP32-C3 (`EXTERNAL MEASURED (S3)`, `E162`/`E169`):**
   - Base `0x60031000`, `VERSION = 0x09001B00`, identical EMI paging (`0x204..0x2FC`, `0x2C4`/`0x2C8`), identical ET/CS event engine and `blecore` firmware runs unmodified across both chips.
   - Implication: if `esp32c3-iso` ever targets dual-core / PSRAM hardware, the entire Flat-RT BIS/CIS baseband architecture is structurally portable to **ESP32-S3** (only ROM symbol addresses / `r_ip_funcs_p` offsets would need re-pinning for S3).
2. **Pre-decrypt `RXDESC` status bit 3 (`0x0008`) filter for CIS SW AES-CCM (`EXTERNAL MEASURED (C3 v0.4)`, `E145`/`E148`/`E159`):**
   - In `esp-open-radio`'s 7.5 ms encrypted links, corrupted `len > 0` noise receptions arrived in `RXDESC` with status bit `3` (`0x0008`, `RXCRCERR`) set; feeding them to SW AES-CCM caused fatal `0x3d` MIC failures.
   - Our existing BIS RX path already validates `RXDESC` status bits cleanly; ensure any future custom `FORMAT=2/3` CIS RX drain drops `RXDESC` status error bits (`0x0008` / CRC / sync / len errors) *before* running SW AES-CCM or advancing `cisPayloadCounter`.
3. **Manual-ET `fine == 624` start quirk (`EXTERNAL MEASURED (C3 v0.4)`, `E101b`):**
   - Directly-programmed ET entries with `fine == 624` (`0x270` boundary) stalled (`0x0a -> 0x02`) in `esp-open-radio`'s manual ET scheduling. Our stack routes through stock `r_sch_prog_push` (`c3_rt_sched.c`), which avoids this, but keep it in mind if ever writing raw ET entries directly.
4. **Stock C3 `~114 µs` empty-PDU reply observation (`EXTERNAL MEASURED (C3 v0.4)`, `E138`/`E156`):**
   - On 1M ACL links, Espressif's stock C3 controller was measured replying at `~114 µs` instead of `150 µs` on ~48% of empty master PDUs. Useful baseline awareness when interpreting nRF Sniffer `T_IFS` traces against stock ACL coexistence.

---

## 6. Imported Standalone Tools (`tools/esp_open_radio/`)

We did not previously have standalone nRF Sniffer CLI tooling, JSONL→PCAP conversion, BLE ARQ/`T_IFS` verification scripts, or a download-mode analog-I2C register poker. These self-contained MIT scripts have been copied into [`tools/esp_open_radio/`](../../tools/esp_open_radio/README.md) with [`LICENSE.MIT`](../../tools/esp_open_radio/LICENSE.MIT) preserved:

- `sniff.py`, `sniff_follow.py`, `sniffed_pcap.py` (standalone adaptation with optional `--devices FILE`)
- `spec_check.py`, `sn_reuse.py`, `violation_context.py`
- `phy_poke.py`
