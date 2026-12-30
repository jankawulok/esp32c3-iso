# Static RE Audit (Part 2): Breaking the 255-Byte Frame Cap & Tapping Raw Demodulated BLE PHY Streams on ESP32-C3 ECO3

**Scope:** Read-only static reverse-engineering audit following up on [ble_phy_802154_feasibility.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ble_phy_802154_feasibility.md). No C source, test, or firmware files were modified.

**Questions answered:**
1. **Track A (Longer frames >255 B):** Is there any hardware path in RW-BLE, Espressif BT-BB (`libbtbb.a`), or the RF/MAC dump engine (`librftest.a:dactrig`) to transmit/receive full 127-byte IEEE 802.15.4 PSDUs (~1,064 B of 2 Mchip/s chips = 4.256 ms on air)?
2. **Track B (Raw post-demodulator RX readout):** Does ESP32-C3 ECO3 expose any raw demodulated BLE 2M PHY stream (hard-sliced bits, soft bits, GFSK discriminator, or post-channel-filter BT-BB output) via SRAM dump lanes, BT-BB/RW-BLE registers, or diagnostic/GPIO matrix routing for DMA capture?

## Pinned Environment & Provenance

- **ESP-IDF:** `v6.1` (commit `fff9895c82d744c7237be8847347bdd1b07c6643`)
- **Target silicon:** ESP32-C3 ECO3 rev 0.3+ / 0.4 (ECO7 overlay symbols intentionally excluded)
- **RISC-V binutils:** `/Users/jankawulok/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20260121/riscv32-esp-elf/bin`
- **Prior repo references:**
  - [ble_phy_802154_feasibility.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ble_phy_802154_feasibility.md) (Part 1 feasibility audit)
  - [c3_raw_iq_capture.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/c3_raw_iq_capture.md) (raw I/Q dump notes)
  - [baseband_controls.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/baseband_controls.md) (baseband control layout)
  - [emi_mapping.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/emi_mapping.md) (Exchange Memory layout)

### Inspected Binaries & SHA-256 Hashes

| Artifact | Path (relative to `$IDF_PATH` or toolchain) | SHA-256 |
| --- | --- | --- |
| `libbtdm_app.a` | `components/bt/controller/lib_esp32c3_family/esp32c3/libbtdm_app.a` | `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7` |
| `libbtbb.a` | `components/esp_phy/lib/esp32c3/libbtbb.a` | `35cc741979cd054b23e6c41addea9d9e2e207e9ea99fcf225652a96ecc35c15c` |
| `libphy.a` | `components/esp_phy/lib/esp32c3/libphy.a` | `65d3591af8d982c6497a6b083dafce8a10f7c7beb86dde9735cece4d0a69202f` |
| `librftest.a` | `components/esp_phy/lib/esp32c3/librftest.a` | `2502788b25b8e52d71fdb52ebad4f73ae91a2af949d7444d92010c07ca0dd6b0` |
| `esp32c3_rev3_rom.elf` | `/Users/jankawulok/.espressif/tools/esp-rom-elfs/20241011/esp32c3_rev3_rom.elf` | `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c` |

**Confidence tags:** **CONFIRMED** (directly observed in disassembly/headers), **LIKELY** (strongly implied by control-flow/register shape, unverified on silicon), **UNKNOWN** (not determinable statically from the pinned archives/ROM).

---

## 1. Track A1 — Complete RW-BLE `CS.FORMAT` & >255 B Ceiling Verdict

### 1.1 Exhaustive `CS+0[4:0]` `FORMAT` Enumeration

Scanning all `r_lld_*_start` constructors and `MOD+480` (`r_bt_rma_get_ant_by_act`) call sites across `esp32c3_rev3_rom.elf` and `libbtdm_app.a` yields **13 referenced `FORMAT` values** (**CONFIRMED**):

| `CS+0[4:0]` | Role / Mode | Constructor Symbol & ROM Address | Key Instruction / Encoding |
| --- | --- | --- | --- |
| `2` | Master ACL Connection | `r_lld_con_start` (`0x4001b7e4`) | `(role != 0) + 2` |
| `3` | Slave ACL Connection | `r_lld_con_start` (`0x4001b7e4`) | `(role != 0) + 2` |
| `4` | Extended / Scannable Advertising | `r_lld_adv_start_set_cs` (`0x400181e6`) | Literal `4` |
| `5` | Connectable Advertising | `r_lld_adv_start_set_cs` (`0x40017e10`) | Literal `5` |
| `6` | Non-conn / Non-scan Extended Adv & Periodic Adv | `r_lld_adv_start_set_cs` (`0x400181e0`), `r_lld_per_adv_start` (`0x400235dc`) | Literal `6` |
| `8` | Passive Legacy Scan | `r_lld_scan_start` (`0x400274e0`) | Literal `8` |
| `9` | Active Legacy Scan | `r_lld_scan_start` (`0x400272ae`) | Literal `9` |
| `10` | Passive Extended Scan & Periodic Sync RX | `r_lld_scan_start` (`0x400274da`), `r_lld_sync_start` (`0x400295d2`) | Written to `CS+0` at `0x40029658` via `ori a5, a5, 42` (`0x20 \| 10`) |
| `11` | Active Extended Scan | `r_lld_scan_start` (`0x400272aa`) | Literal `11` |
| `14` | Legacy Initiating | `r_lld_init_start` (`0x4001f4a0`) | `(env[17] != 0) + 14` |
| `15` | Extended Initiating | `r_lld_init_start` (`0x4001f4a0`) | `(env[17] != 0) + 14` |
| `28` | DTM TX (`TXTEST`) | `r_lld_test_start` (`0x4002a5ca`, `0x4002a5e0`) | Literal `28` |
| `29` | DTM RX (`RXTEST`) | `r_lld_test_start` (`0x4002a232`, `0x4002a23a`) | Literal `29` |

- **Unreferenced formats (**CONFIRMED**):** Values `0, 1, 7, 12, 13, 16..27, 30, 31` do not appear in any constructor in `libbtdm_app.a` or `esp32c3_rev3_rom.elf`. No proprietary, unframed, continuous-stream, or CTE-bypass format exists in the software-configured CS table.

### 1.2 `TXDESC` Chaining & `INFINITETX` Audit

- **DTM TX (`FORMAT=28`, UPDATED 2026-12-23 — Silicon Verified on C3 v0.4!):**
  - Earlier static RE mislabeled `RFTESTCNTL[11]` as `INFINITETX`. Live ESP32-C3 v0.4 probing (`readback mask = 0x8b00f9ff`) **CONFIRMED** that **`[11]` is `TXPKTCNTEN`**, **`[14]` is `TXLENGTHSRC`**, **`[8:0]` is 9-bit `TXLENGTH` (`0..511 B`)**, and **`[15]` is the real `INFINITETX`**.
  - **Probe 2A (`TXLENGTHSRC=1, INFINITETX=0`, **CONFIRMED**):** Direct `RW_TX_ON` edge timing matched `(11 + len) * 4 + 100` µs on 2M PHY (`0 -> 144 µs`, `200 -> 945 µs`, `400 -> 1,744 µs` using a 1652 B ADV TX EM buffer, `511 -> 2,188 µs`).
  - **Probe 2B (`INFINITETX=1`, **CONFIRMED**):** Produced a single uninterrupted gapless `RW_TX_ON` pulse of **`4,186 µs`** (5 ms abort) and **`9,186 µs`** (10 ms abort) with both `TXPLDSRC=0` (EM buffer) and `TXPLDSRC=1` (PRBS9).
  - **Probe 2C (dynamic EM ping-pong re-fetch, **UNKNOWN**):** `DATA_IDX (106)` produced `0` edges during TX on single-board loopback; over-the-air verification on a **second ESP32-C3** is required to prove whether hardware re-reads `EM[TXDATAPTR]` dynamically on pass 1+.
- **Extended Advertising chain (**CONFIRMED**):** `r_lld_adv_ext_chain_none_construct` (`0x40015044..0x400150fc`) chains `TXDESC+0[14:0]` across `AUX_ADV_IND` / `AUX_CHAIN_IND`, but each PDU is separated by `AuxPtr` offsets (`>=300 µs`, `T_MAFS`) and framed independently with preamble, AA, header, and CRC24.
- **ACL connection TX (**CONFIRMED**):** `r_lld_con_tx_prog_new_packet` (`0x4001a8e2..0x4001ac00`) chains ACL `TXDESC` entries across bidirectional exchanges separated by `T_IFS` (150 µs), never contiguously.

### 1.3 Structural Length Ceiling (`CS+40`, `RXPH`, EM Buffers)

- **`CS+40` (`RXMAXBUF`) writes across all ROM `r_lld_*` constructors (**CONFIRMED**):**
  - `0` in `adv` / `init` / `per_adv` / `scan`
  - `251` in `r_lld_con_start` (`0x4001ba92`)
  - `255` in `r_lld_test_start` (`0x4002a338`)
  - `0x3e72` in `r_lld_sync_start` (`0x400295b0..0x400295bc`)
- **RX descriptor length field (**CONFIRMED**):** `RXDESC+4` (`RXPH[15:8]`) is unconditionally read as an 8-bit field (`srli a5, a5, 8`, max `255`).
- **EM buffer sizing (**CONFIRMED**):** `256 B` ACL TX buffers, `272 B` DATA RX buffers.

> **Track A1 Verdict — CONFIRMED NO-GO:** RW-BLE's packet engine is structurally hard-capped at an 8-bit BLE PDU length (255 B payload) with mandatory per-packet framing (preamble + AA + 2 B header + 3 B CRC24) and inter-packet gaps. Contiguous frames >255 B (~1,064 B for a 127 B IEEE 802.15.4 PSDU) cannot be sent or received through RW-BLE `TXDESC`/`RXDESC` chaining or any `CS.FORMAT` value.

---

## 2. Track A2 — BT-BB (`libbtbb.a`) & MAC Dump DAC TX (`librftest.a:dactrig`)

### 2.1 BT-BB (`0x60011000..0x60011fff`) Raw TX Audit

- **All 35 functions in `libbtbb.a:bt_bb_v2.o` (**CONFIRMED**):** Exclusively configure:
  - TX/RX digital filters (`0x60011008`, `0x6001100c`, `0x60011018`, `0x6001104c`)
  - Correlator, DPO, AGC, gain, and recorrection (`0x60011020..0x60011068`, `0x60011840..0x600118fc`)
  - IRQ / CCA controls (`0x60011080..0x600110e4`)
  - Channel-power RSSI (`0x600110b0`, signed `int8_t` read by `bt_get_channel_pwr` after `bt_get_channel_pwr_set`)
- **No raw modulator input (**CONFIRMED**):** `bt_bb_v2.o` contains no bit/symbol modulator TX FIFO, continuous arbitrary-stream register, or RW-BLE packetizer bypass.
- **Misleading symbol note (**CONFIRMED**):** `ieee802154_set_rx_sense` in `bt_bb_v2.o` is only a 3-instruction stub forwarding to `bt_bb_set_rx_sense`:
  `mv a2, a1; li a1, 4; j bt_bb_set_rx_sense` — it does not indicate an 802.15.4 baseband on ESP32-C3.
- **RF test tone (**CONFIRMED**):** `librftest.a:rf_test.o:bt_tx_tone` only generates a CW tone (`set_chan_freq_sw_start` + `0x60006110` + `start_tx_tone_step`), not arbitrary modulation.

> **Track A2 BT-BB Verdict — CONFIRMED NO-GO:** Neither `libbtbb.a` nor `librftest.a:bt_tx_tone` provides a raw bit/symbol TX modulator bypassing RW-BLE.

### 2.2 MAC Dump DAC TX Playback (`librftest.a:mac_common.o:dactrig`)

DAC TX playback hardware **is present on ESP32-C3** (**CONFIRMED**), but it is capacity-blocked for a 127 B IEEE 802.15.4 frame at full dump sample rate:

| Register / Memory | Function / Bitfields | Evidence & Confidence |
| --- | --- | --- |
| `0x60033d64` (`MAC_DUMP_DAC_CTRL`) | `[13:0]` word count (`a0 & 0x3fff`, max `16,383` × 32-bit I/Q words = 64 KB)<br>`[15]` mode (`a1 != 1 ? 1 : 0`)<br>`[18]` DONE status (polled via `slli a3, a5, 13; bgez a3` at `0xbc..0xc4`)<br>`[19]` mode/trigger (`a2 != 0 ? 1 : 0`)<br>`[27:20]` `(a0 << 20) & 0x0ff00000`<br>`[31]` DAC playback enable / trigger | **CONFIRMED** (`mac_common.o:dactrig`, `0x00..0x120`) |
| `0x3fcb0000..0x3fcbffff` | Backing buffer: **single 64 KB SRAM bank** (`lui a7, 0x3fcb0`, size `0x10000`). No second ping-pong bank referenced. | **CONFIRMED** (`mac_common.o:dactrig`, `adctrig`) |
| `0x600c1020` | SRAM bank ownership mux: `[2:0]=2, [3]=1` routes bank to dump engine; `[2:0]=0` returns ownership to CPU. | **CONFIRMED** (`mac_common.o:adctrig`, `0x64..0x80`, `0x132..0x13e`) |
| `0x60033d90` | Dump engine config register; initialized to `0x000c2040` in `mac_init` (`0xd0..0xd8`). Exact sub-field divider semantics unverified. | **CONFIRMED** init value; divider bits **UNKNOWN** |

**Capacity math (single 64 KB bank, `16,383` × 32-bit I/Q words vs. `4,256 µs` needed for 127 B 802.15.4):**

| Sample Rate | Max Continuous Burst Duration | Share of 4,256 µs Frame | Rate Divider Availability |
| --- | --- | --- | --- |
| `80 MS/s` (baseline per [c3_raw_iq_capture.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/c3_raw_iq_capture.md)) | `204.8 µs` | `4.8%` | **CONFIRMED** (baseline rate) |
| `40 MS/s` | `409.6 µs` | `9.6%` | **UNKNOWN** |
| `20 MS/s` | `819.2 µs` | `19.2%` | **UNKNOWN** |
| `10 MS/s` | `1,638.3 µs` | `38.5%` | **UNKNOWN** |
| `<=3.85 MS/s` (minimum needed for 127 B) | `>=4,256 µs` | `100%` | **UNKNOWN** (unverified whether `0x60033d90` or clock regs expose a divider) |

> **Track A2 DAC TX Verdict — CONFIRMED PRESENT, BLOCKED AT 80 MS/s:** `dactrig` exists on ESP32-C3, but with a single exclusively-muxed 64 KB bank (`0x3fcb0000`) and no ping-pong buffer, it can hold only `204.8 µs` at 80 MS/s (<5% of a 127 B frame). Whether a `<=3.85 MS/s` playback divider exists in `0x60033d90` is **UNKNOWN**.

---

## 3. Track B — Raw Post-Demodulator Data Readout (RX)

### 3.1 Track B1 — MAC Dump Engine & Lane Selectors

| Register | Bitfields / Behavior | Evidence & Confidence |
| --- | --- | --- |
| `0x60033d5c` (`MAC_DUMP_ADC_CTRL`) | `[13:0]` = `len + 1` (up to `16,384` words = 64 KB at `0x3fcb0000`)<br>`[14]` = **free-running ring mode** (ignores word-count stop, wraps `0..0x3fff` continuously; `d=0`, `base_idx=7201` @ `16 MS/s` / `3364` @ `80 MS/s` after `2.5 ms`)<br>`[16]` = **5× sample-rate switch**: `0` = `80 MS/s` (`16,380` w in `206 µs / 32,797 cyc` = `204.8 µs`/bank), `1` = **`16 MS/s`** (`16,380` w in `1,038 µs / 163,855 cyc` = **`1.024 ms`/bank**)<br>`[17]` = immediate done/stop mode (`it=0, cyc=55, d60=0x6/0x2`)<br>`[18]` = DONE status (`slli a4, a5, 13; bgez`)<br>`[19]` = SW trigger pulse (`a1 == 0`, `0x1fa..0x218`)<br>`[23:20]` = `a2 << 20` (no rate change `1..15`)<br>`[30:28]` = `a1 << 28` (trigger select)<br>`[31]` = arm / enable | **CONFIRMED** (`mac_common.o:adctrig` + C3 v0.4 silicon `2026-12-24`) |
| `0x60033d60` (`MAC_DUMP_ADC_STAT`) | `[13:0]` 14-bit word count / live write index (`0x1001` on `4096` w, `0x3ffd` on `16380` w)<br>`[14]` wrap / full bit | **CONFIRMED** (`mac_common.o:adctrig` + C3 v0.4 silicon `2026-12-24`) |
| `0x60033d90` | Initialized to `0x000c2040` in `mac_init` (`0xd0..0xd8`). Live C3 v0.4 RW mask: **`0x01ffffff`** (25 bits). `0x000c2040` packs 20-bit signed 10-bit I/Q (`or=0x04cfffff, and=0x04c00000`, fixed `0x04c` upper nibble). Active varying lanes during `FORMAT=29` RX: `0, 1, 2, 4, 23` (no BT-BB post-demodulator lane found). | **CONFIRMED** (`2026-12-24` C3 v0.4); BT-BB lane mux **NO-GO** |
| `0x600c1020` | SRAM ownership mux: `[2:0]=2, [3]=1` (dump); `[2:0]=0` (CPU). **Live readback confirmed CPU is disconnected during dump** (`LIVE_W`/`LIVE_B0` returned zeros/garbage while `POST_W`/`POST_B0` returned valid `0x04c0xxxx` I/Q immediately after restoring `0x600c1020`). | **CONFIRMED** (`mac_common.o:adctrig` + C3 v0.4 silicon `2026-12-24`) |
| `0x6001c02c` | RX gain force (`[31:24]` gain, `[23]` enable) — **not** a demodulator tap. | **CONFIRMED** (`adctrig`, `phy_force_rx_gain`) |
| `0x6001cd0c` | Packs 5 fields (`[0]`, `[1]`, `[2]`, `[3]`, `[7:4]`); `register_chipv7_phy` (`0x18e..0x194`) writes `23` (`0x17`). Located in Wi-Fi PHY BB aperture (`0x6001cc00..0x6001cdff`); no BT-BB demodulator selector exposed. | **CONFIRMED** (`libphy.a:phy_chan_dump_cfg`) |

> **Track B1 Verdict (updated `2026-12-24` on live C3 v0.4):** `0x60033d5c[16]=1` lowers the MAC Dump Engine **5× from `80 MS/s` to `16 MS/s`** (`1.024 ms` single-shot in 64 KB SRAM bank `0x3fcb0000`), and `0x60033d5c[14]=1` enables free-running ring wrap, **but** no tested bit (`[15]`, `[14]`, `[23:20]`, `[27:24]`, or `0x6001cd0c` bits `0..7`) drops below `16 MS/s`, and `0x600c1020` exclusively disconnects the CPU while the dump owns `0x3fcb0000`. Single-shot `1.024 ms` is **4.16× too short** for full `127 B` (`4.256 ms`) IEEE 802.15.4 RX — **NO-GO** for `127 B` RX (though usable for `<= ~25–30 B` raw `16 MS/s` complex I/Q research captures).

### 3.2 Track B2 — RW-BLE `DIAGCNTL`/`DIAGSTAT`, BT-BB & GPIO Matrix Routing

#### RW-BLE Diagnostic Port (**CONFIRMED**)
- **`0x60031050` = `BLE_DIAGCNTL`** (`libbtdm_app.a:r_lld_core_init` `0x70..0x130`, `arch_main.o` `.L194` `0x36..0x48` writing **`0x87828180`**, `ble_debug_controller_snap` `0x364..0x386`, ROM `r_rwble_isr` `0x4002e76e..0x4002e79a`): 4 × 8-bit bank selectors with bit 7 enable (`0x80808080`), e.g. `0x87828180` (banks `0x00/01/02/07`), `0x83828180` (banks `0x00/01/02/03`), and `0x838295a8` (banks `0x28/15/02/03`). Public onsemi RSL10/RSL15 manuals omit the proprietary CEVA `0x00..0x3F` bank-to-signal table, so empirical C3 v0.4 sweeping is required; see [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md).
- **`0x60031054` = `BLE_DIAGSTAT`**: live 32-bit CPU-polled snapshot register. Has no FIFO and no DMA request line.

#### BT-BB MMIO (`0x60011000..0x60011fff`, **CONFIRMED**)
- `r_rwble_isr` (`0x4002e7b0..0x4002e7c2`) dumps `0x6001106c..0x60011080` on error.
- `bt_bb_v2.o` tunes correlator (`0x60011064/68`), DPO (`0x60011020/24/28/38`), recorrection (`0x60011840/68/b0`), RX (`0x60011888/a0`, plus `0x60033c18[31]=0`), filter (`0x6001104c`), detect/restart (`0x600118ac`), and channel power (`0x600110b0`).
- **No** live demodulated RX bit, soft-decision, or frequency-discriminator MMIO FIFO exists in `0x60011000..0x60011fff`.

#### ESP32-C3 GPIO Matrix BT/BLE Baseband Signals (**CONFIRMED**)

From `soc/gpio_sig_map.h` (lines 142–163), **22 BT/BLE baseband signals** (`101..122`) are routable through the ESP32-C3 GPIO Matrix:

| Index | Signal Name | Relevance to Post-Demod Tap |
| --- | --- | --- |
| `101` | `SYNCERR_IDX` | Sync error strobe |
| `102` | `SYNCFOUND_FLAG_IDX` | Sync-word detection flag |
| `103` | `EVT_CNTL_IMMEDIATE_ABORT_IDX` | Event abort strobe |
| `104` | `LINKLBL_IDX` | Link label |
| **`105`** | **`DATA_EN_IDX`** | **Key:** data enable / gating strobe |
| **`106`** | **`DATA_IDX`** | **Key:** serial RX/TX data stream candidate |
| `107` | `PKT_TX_ON_IDX` | Packet TX active |
| `108` | `PKT_RX_ON_IDX` | Packet RX active |
| `109` | `RW_TX_ON_IDX` | RW-BLE TX active |
| `110` | `RW_RX_ON_IDX` | RW-BLE RX active |
| `111` | `EVT_REQ_P_IDX` | Event request pulse |
| `112` | `EVT_STOP_P_IDX` | Event stop pulse |
| `113` | `BT_MODE_ON_IDX` | BT mode active |
| **`114`** | **`GPIO_LC_DIAG0_IDX`** | **Key:** `BLE_DIAGCNTL`-selectable diagnostic line 0 |
| **`115`** | **`GPIO_LC_DIAG1_IDX`** | **Key:** `BLE_DIAGCNTL`-selectable diagnostic line 1 |
| **`116`** | **`GPIO_LC_DIAG2_IDX`** | **Key:** `BLE_DIAGCNTL`-selectable diagnostic line 2 |
| `117` | `CH_IDX_IDX` | Channel index indicator |
| `118` | `RX_WINDOW_IDX` | RX window active |
| `119` | `UPDATE_RX_IDX` | RX update strobe |
| `120` | `RX_STATUS_IDX` | RX status |
| **`121`** | **`CLK_GPIO_IDX`** | **Key:** serial bit/baseband clock candidate |
| `122` | `NBT_BLE_IDX` | NBT / BLE mode selector |

#### Live ESP32-C3 v0.4 Probe 1 Results (`2026-12-23`, **CONFIRMED**)
- **Direct GPIO Matrix (`DATA_IDX=106`, `DATA_EN_IDX=105`, `CLK_GPIO_IDX=121`, `SYNCFOUND_FLAG_IDX=102`):**
  - Pre-sync `FORMAT=29` (`2M ch22`, dummy AA, `INFINITERX=1`, `2 ms`): `RW_RX_ON(110)` high `70%`; `DATA_EN(105)=0`, `DATA(106)=0`, `CLK_GPIO(121)=0`, `SYNCFOUND(102)=0`.
  - Ambient `FORMAT=29` (`1M ch37`, `150 ms`, `rxint=4, desc=5, ok=3`): `CLK_GPIO(121)` toggled (`3552` edges, `~11 kHz`) while `DATA_EN(105)=0`, `DATA(106)=0`, `SYNCFOUND(102)=0`.
  - **Result:** `DATA_IDX (106)` does **not** expose a pre-sync raw 2 Mbps chip stream.
- **`BLE_DIAGCNTL` (`0x60031050`, RW mask `0xffffffff`) & `BLE_DIAGCNTL2` (`0x60031058`, RW mask `0xffffffff`) `0x00..0x3F` sweep:**
  - `GPIO_LC_DIAG0..2 (114..116)` stayed `0` across all 64 banks and also stayed `0` when writing `BLE_DIAGCNTL2 = 0xbfbfbfbf` (`2026-12-24` Gate D, `d2_rb=0xbfbfbfbf`, `lc_diag=[0,0,0]`, `rx_hi=2425/3329`, `bank=0x3f` toggling `e=[1138,1130,1088,864,250,218,0,0]`).
  - `2026-12-24` Gate A also confirmed `FORMAT=29` stamps `RXDESC` with **`act_id = 0`** (`chk0=1, chk7=0`, `d3=0x25ce`, `RSSI=-50 dBm`, `d9=0x7805`).
  - `2026-12-24` Gate B confirmed single-pulse encoded 802.15.4 TX up to **`57 B PSDU` (`504 B`)** via `r_ble_util_buf_adv_tx_alloc(504)` (`EM 0x2400`, `pw=2160 µs`, `cs68=1, d4=1, fault=0`).
  - `2026-12-24` Gate C confirmed `INFINITETX=1` (`500 B` ADV TX `EM 0x2c00`) survived mid-burst overwrite at `600 µs` (`pulses=1, pw=2603/2605 µs, fault=0`); OTA pass 1+ byte verification remains pending a 2nd C3 / external radio.
  - `BLE_DIAGSTAT (0x60031054)` returned **41/64 active banks**; standout dynamic banks:
    - **`bank = 0x3f` (RX-only toggling!):** `or=0xbf, and=0x80, tog=0x3f, e=[320,308,276,254,76,76,0,0]` (`smp=709`) pre-sync on 2M RX; static `0x9b` during TX. **Primary remaining 127 B RX tap candidate.**
    - **`bank = 0x04` (RX & TX):** `tog=0x6f` with binary-divider ratios (`~1 MHz / 500 kHz / 250 kHz`).
    - **`bank = 0x12` (`tog=0xf0`), `0x25` (`tog=0x30`), `0x35` (`tog=0x1c`):** TX-only toggling buses.
  - Full bank sweep table in [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md).
- **Updated next step:** Determine how `GPIO_LC_DIAG0..2` connects to `BLE_DIAGCNTL`/`BLE_DIAGCNTL2` (`0x60031058`) and characterize `bank = 0x3f` against a known 2M transmission from a second C3 (plus Probe 2C OTA TX ping-pong test).

---

## 4. Alternative Long-Frame (>25 B / 127 B) TX Paths & `FORMAT=28` Closure (2026-12-24)

Two-board live verification on ESP32-C3 ECO3 rev `v0.4` (`/dev/cu.usbmodem13401` TX -> `/dev/cu.usbmodem13201` RX, controller `[51d9dfd]`) closed `FORMAT=28`, unlocked `>255 B` TX via `FORMAT=2 + RFTESTCNTL`, and proved direct phase-continuous NCO MSK TX for full `127 B` frames and odd-channel synthesis.

### 4.1 Task 1B — Definitive `FORMAT=28` (`TXTEST`) `act_id=0` `TXDESC+2[3:0]` Sweep (**CONFIRMED NO-GO**)

- ELFs: TX `30a1500d4e81bdd5a0bec3b602f1f65023326acd5ae498699312358f3f06a0ce`, RX `50c1921b37cfbc21bd5ec28100332c217b352a65d56f14cc93e47d35cf1a0e59`.
- Setup: `act_id=0`, `CS[0]+0=28`, `CS+4=0x1001` (2M), `CS+22[5:0]=22` (2450 MHz), `AA=0x71764129`, `CRCInit=0x555555`, `WHIT_DSB=1`, `RFTESTCNTL=0x00000800` (`TXPKTCNTEN=1, TXPLDSRC=0`), `EM[0x9c00] = {0xDE,0xAD,0xBE,0xEF,0x11..0x80}` (32 B).
- **Result (16/16 nibbles):** Every shot emitted `5` pulses at `273 µs` (`tot=1365 µs`, `cs68=5, d4=5, td0=0x0000, ab=1`) and hardware DTM patterns — **never `EM[TXDATAPTR]`**: `0x00` = PRBS9, `0x01` = `0x0F`, `0x02` = `0x55`, `0x03` = PRBS15, `0x04` = `0xFF`, `0x05` = `0x00`, `0x06` = `0xF0`, `0x07..0x0F` = `0xAA`.

### 4.2 Task 1A & Step 1C — `FORMAT=2` + `RFTESTCNTL` (`TXLENGTHSRC` / `INFINITETX` Ping-Pong) (**CONFIRMED GO**)

- Task 1A (`adv_buf=0x2400`, `400 B` filled `0x11 + (i & 0xff)`, TX `30a1500d...` -> RX `50c1921b...`):
  - `1A_BASE_248` (`rft=0x00000000, tdlen=248`): 1 pulse, `hi0=1137 µs`, auto-end (`ab=0`), RX `len=248` (`11121314...`, note `tail=7ffe6038f8ffffff`, `st=0x0048`).
  - `1A_TXLEN_32` (`rft=0x00004990, TXLENGTH=400, tdlen=32`): 1 pulse, **`hi0=1745 µs`** (`(11+400)*4+101`), RX `len=32` (`1112...30`, `st=0x0048`).
  - `1A_TXLEN_255` (`rft=0x00004990, TXLENGTH=400, tdlen=255`): 1 pulse, **`hi0=1745 µs`**, RX `len=255` (`1112...08090a0b0c0d0e0f`, `st=0x0048`).
  - `1A_INFTX_240` (`rft=0x0000c0f0, INFINITETX=1, TXLENGTH=240, abort=3000 µs`): 1 uninterrupted pulse, **`hi0=3105 µs`** (`ab=1`).
- Step 1C (TX `8e56d71f8b1957cb7d022a2f15dc762545d4f8e1fd38287e38ae746f116541d9` -> RX `2ded25f70e248e9febeeec60f60bb1a68ae239ff6c90c2aff7aca381bf06b757`, `TARGET_AA=0x5A3CC3A5`):
  - `1C_LEN511` (`rft=0x000049ff, TXLENGTH=511, tdlen=255`, embedded `AA` at offset `260`): `hi0=2189 µs`, RX did **not** trigger — confirming the EM fetcher wraps at `td_len` (`<=255 B`) while `TXLENGTH` sets RF duration.
  - `1C_PINGPONG` (`rft=0x0000c0f0, INFINITETX=1, TXLENGTH=240, tdlen=32`, `adv_buf[0..39]` overwritten `ow_us=512 µs` after `RW_TX_ON` rose): `hi0=3106 µs`, RX captured `len=32, rssi=-78, hdr=0x02, st=0x0048, h=d0d1d2d3d4d5d6d7d8d9dadbdcdddedf, tail=aaaaa5c33c5a0220` — **CONFIRMED dynamic EM re-fetch on Pass 1+**, wrapping cleanly at `td_len` (`24 B` `D0..E7` + `8 B` wrapped `0xAA,0xAA,A5,C3,3C,5A,02,20`).

### 4.3 Task 2A/2B — Digital TX Tone NCO Direct MSK Modulation (**CONFIRMED GO**)

- **Static RE (`libphy.a:phy_reg.o`, `librftest.a:rf_test.o:bt_tx_tone`):** Pure direct APB MMIO under `0x60006000` (zero I2C writes during modulation):
  - Bring-up: `set_chan_freq_sw_start(((ch_k + 1) << 1) & 0xfe, 0, phy_param[0xf3])`, `0x60006110 = (r & 0xfffff0ff) | 0x00030e00`, `start_tx_tone_step(1, 0, att + 80, 0, 0, 0)` (clears `0x60006000[26]`, sets `0x600061e4[10]` & `0x60006040[18]`, writes `(-(att+80)) & 0xff` into `0x60006040[17:10]`).
  - Frequency step: `0x60006040[29] == 1` (12-bit fine mode, **CONFIRMED** on C3 v0.4): `0x60006050[1:0] = step & 3`, `0x60006040[9:0] = (step >> 2) & 0x3ff`; `start_tx_tone` uses `(freq * 128) / 5` (`25.6 LSB/MHz` = **`160 MHz / 4096 = 39.0625 kHz/LSB`**).
- **Live Silicon OTA (TX `501a88626791b0457b40c9130afe891b817a65cae6871ea6320753d6306152de` -> RX Run 1 `95b26c255145c75e740cf8361ba5be6fe8ec63140bebdc73eaddf5b46ed8c596`, Run 2 `9d0eaf8e3ef2b27a240165bd1427ce9123242af1170f7ec3cb23f8660f9b7c9d`):**
  - Registers: `INIT` `reg00=0x0e828040 reg40=0x2003a020 reg50=0x00000000 reg110=0x01000050 reg1e4=0x0000013c cal=0x00`; `TONE_ON` `fine=1 reg40=0x2006c000 reg50=0x00000000 reg110=0x01030e50 reg1e4=0x0000053c`; `RESTORED` matched `INIT` bit-for-bit (`st=0, fault=0`).
  - **Test 1 (25 B PSDU, 248 B = 1,984 bits, 80 cyc/bit, 2450 MHz):** `T1_13_POS` (`±13 = ±507.8 kHz`, `cyc=158,728` vs exp `158,720`, `+0.005%`): **`ok=1 psdu=25 cerr=0 lqi=255 rssi=-29..-30 dBm 'HELLO_NCO80215'`**. `T1_13_INEG` (`-13/+13, NEG_DF`): `cerr=0/1, lqi=255`. `T1_13_ATT40` (`att=40`): `cerr=0/1, lqi=255, rssi=-32..-33 dBm`. `T1_26` (`±1.016 MHz`): degraded (`cerr=53..336`). `T1_03` (`±117 kHz`): `len=170, ok=0`. Proves **phase-continuous** stepping and exact `39.0625 kHz/LSB` scale.
  - **Test 2 (127 B PSDU, 1,064 B = 8,512 bits = 4,256 µs):** `T2_13_POS`: `cyc=680,968` (exp `680,960`, `+0.001%`), RX locked `len=247, rssi=-29 dBm`, **`cerr=0` across all 48 opening symbols** (inline snippet used `k_parity=1`, XORing decoded nibbles by `0x8`: `phr=247 (0xF7) ^ 0x88 = 127`). `T2_26_POS`: `cerr=52/78`.
  - **Test 3 (`+2.0 MHz` NCO offset, RFPLL fixed at 2450 MHz -> 2452 MHz / BLE ch 23):** `T3_51p13_POS` (`64/38` = `+2.5/+1.5 MHz`) and `T3_51m13_NEG` (`38/64`): RX on `CH23` decoded **6/6 packets**, **`cerr=0/1, lqi=255, rssi=-30 dBm 'HELLO_NCO80215'`**, proving all 16 IEEE 802.15.4 channels (`11..26`, including odd channels via `+1 MHz` offset) can be synthesized without RFPLL retune.

### 4.4 Task 3 — `dactrig` (`0x60033d64`) / `0x60033d90` Divider Audit

- Scanning `libphy.a`, `librftest.a`, and `libbtdm_app.a` confirms `0x60033d90` is written **only once** (`0x000c2040` in `librftest.a:mac_common.o:mac_init`), and `0x60033d64` is touched only in `dactrig` (single 64 KB SRAM bank `0x3fcb0000`, no `<=4 MS/s` divider exposed). No silicon `dactrig` test needed because both `FORMAT=2` ping-pong and NCO direct MSK passed.

---

## 5. Final Architectural Go / No-Go Matrix (127 B IEEE 802.15.4 = 1,064 B / 4.256 ms)

> **2026-12-24 Updated Silicon Resolution:**
> - **`FORMAT=28` (`TXTEST`) arbitrary payload TX is CONFIRMED NO-GO** (`16/16` nibbles on `act_id=0` emit HW DTM patterns, never `EM[TXDATAPTR]`).
> - **`FORMAT=2` + `INFINITETX=1` (`RFTESTCNTL=0xc0f0`) dynamic EM ping-pong is CONFIRMED GO** (re-fetches `EM[TXDATAPTR]` live on Pass 1+, wrapping at `td_len <= 255 B` — enables unbounded / `127 B` hardware 2M GFSK TX).
> - **NCO direct MSK (`0x60006040`/`0x60006050`, `±13` = `±507.8 kHz`, 80 cyc/bit) is CONFIRMED GO** for `25 B` (`cerr=0, lqi=255`), `127 B` (`4,256 µs`, `cyc=+0.001%`, opening `cerr=0`), **and odd-channel synthesis** (`+2.0 MHz` -> `2452 MHz` `CH23` `6/6` `cerr=0/1, lqi=255`).
> - **`FORMAT=29` (`INFINITERX=0`) `CRC_ERR` EM retention is CONFIRMED** (`<=30 B` PSDU RX); `127 B` RX remains exploratory via `BLE_DIAGSTAT bank=0x3f`.

| Approach | Short Frames (≤25 B TX / ≤30 B RX PSDU) | Full 127 B PSDU RX | Full 127 B PSDU TX | Odd Channels (`11..25`) | Verdict & Notes |
| --- | --- | --- | --- | --- | --- |
| **RW-BLE `FORMAT=2` (`RFTESTCNTL=0`) + `FORMAT=29` (`INFINITERX=0`)** | **CONFIRMED GO** (`11/12` C3↔C3 + live Zigbee2MQTT ch 11 ACKs) | **CONFIRMED NO-GO** (8-bit `RXPH[15:8]` = 255 B) | **Single-shot NO-GO** (`td_len <= 255 B`) | **CONFIRMED GO** (all 16 ch `11..26` via `EM[0x0100+k]`) | Current `c3_i154_radio.c` default (`C3_I154_POLARITY_NEG_DF`); auto-terminates without `RFTEST_ABORT`. |
| **RW-BLE `FORMAT=2` + `INFINITETX=1` EM ping-pong** | **CONFIRMED GO** | — | **CONFIRMED GO** (dynamic re-fetch proven at `ow_us=512 µs`, wraps at `td_len <= 255 B`) | **NO-GO** (even only) | Hardware GFSK 2M TX; low CPU overhead; needs `~480 µs` half-buffer refill ISR for 127 B. |
| **FE NCO direct MSK (`0x60006040`/`0x60006050`)** | **CONFIRMED GO** (`cerr=0, lqi=255`) | **NO-GO** (TX-only) | **CONFIRMED GO** (`4,256 µs`, `cyc=+0.001%`, opening `cerr=0`) | **CONFIRMED GO** (`+2.0 MHz` -> `2452 MHz` `6/6` `cerr=0/1`) | Requires `MIE=0` tight `80 cyc/bit` `IRAM_ATTR` loop during burst; clean teardown to `INIT`. |
| **Post-demodulator stream tap (`BLE_DIAGSTAT bank=0x3f` @ `6.666 MHz` CPU poll)** | **CONFIRMED NO-GO** | **CONFIRMED NO-GO** (with `bank=0x3f`) | **NO-GO** (RX-only) | — | `bank=0x3f` `bits[5:0]` is a 6-bit `±1`-stepping `mod 64` monitor (drifts `+2` LSBs across runs: `57.1..57.5` → `59.1..60.5`, swings `±1..1.5` LSBs on `250 kHz` `PAT_0F`, uniform `0..63` on `IDLE`), **not** a usable 2 Mbps hard-sliced bitstream. `F25`/`F127` Mode B decode failed (`no_sfd`, best `18..27`). `GPIO_LC_DIAG0..2` stuck `h=[4096,0,4096], e=[0,0,0]`. |
| **Full raw I/Q (`adctrig` / `dactrig`) SDR** | **GO (research only, `<=1.024 ms` @ `16 MS/s`)** | **CONFIRMED NO-GO** (`1.024 ms` < `4.256 ms`) | **NO-GO at 80 MS/s** | — | `0x60033d5c[16]=1` gives `16 MS/s` (`1.024 ms`/bank); no slower divider; `0x600c1020` disconnects CPU during capture (`LIVE_W` garbage). |

## 6. Two-Board Long-RX Follow-Up Probes — Options #1, #2, #3 (`2026-12-24`, **CONFIRMED**)

- **Hardware & ELFs:** Board 2 `/dev/cu.usbmodem13401` (`tx_pat.elf` SHA-256 `c70e6be028ace1e9e3670b23678c7c8599fd2575cf309d86b5682da0730652f2`, `FORMAT=28` `INFINITETX=1` `2M` `ch=22` `2450 MHz`, `15 ms` bursts, `PAT_00`/`PAT_FF`/`PAT_0F`/`IDLE`) -> Board 1 `/dev/cu.usbmodem13201` (`rx_dump.elf` SHA-256 `47cecc0de7013b39306c04c39c0c0f09f80a9c971029ee7d18d3268dc4cf0a1a`, `FORMAT=29` `INFINITERX=1` `2M` `ch=22`, `0x3fcb0000..0x3fcc0000` reserved via `SOC_RESERVE_MEMORY_REGION`, `_bss_end=0x3fca6c10`, ESP-IDF `v6.1-dirty`, controller `[51d9dfd]`). Built strictly in `/tmp/c3_dump_probe/` (deleted after capture; zero tracked C changes).
- **Option #1 — MAC Dump Engine (`0x60033d5c` / `0x60033d60` / `0x60033d90` / `0x600c1020`):**
  - `0x60033d90` RW mask **`0x01ffffff`** (25 bits). `0x6001cd0c` reset `0x00000017`.
  - **`0x60033d5c[16]` 5× rate switch (CONFIRMED):**
    - `b16=0` (`80 MS/s`): `4096` w `d=1 us_cap=53 cyc=8245 d60=0x1001`; `16380` w `d=1 us_cap=206 cyc=32797 d60=0x3ffd` (`204.8 µs`/bank).
    - `b16=1` (`16 MS/s`): `4096` w `d=1 us_cap=266 cyc=41005 d60=0x1001`; `16380` w `d=1 us_cap=1038 cyc=163855 d60=0x3ffd` (**`1.024 ms`/bank**).
  - Other `0x60033d5c` / `0x6001cd0c` bits: `b15=1`, `b23_20=1..15`, `b27_24=1..15`, and `0x6001cd0c ^ (1<<0..7)` all stayed at `16 MS/s` (`cyc=41005`, `us=848..864` incl. scan loop). `b17=1` completed immediately (`it=0, cyc=55, d60=0x0006/0x0002`).
  - `b14=1` free-running ring (`fl=0x00014000` / `0x00004000`): ignores `0x1001` word-count stop (`P1 b14=1`: `d=0, us_cap=22575, d60=0x3e42`). After `2.5 ms`, `base_idx=7201` (`fl=0x00014000`, matches `40,000 mod 16,384 = 7,232` @ `16 MS/s`) and `base_idx=3364` (`fl=0x00004000`, matches `200,000 mod 16,384 = 3,392` @ `80 MS/s`). *(Note: intermediate `cyc_pts`/`d60_pts` printouts at `t=0..1500` in that run were corrupted and are not relied upon.)*
  - **Exclusive SRAM ownership (CONFIRMED):** Reading `0x3fcb0000` while `0x600c1020 = (saved_own & ~7) | 2 | 8` returned garbage (`LIVE_W: 00000000 00000000 3fca9fa3 4204917a 00000000 3fcc96fc 3fcca1a4 42049204`, `LIVE_B0: 00000000 00000000 00000003 00000000`), while immediately after restoring `0x600c1020` both read valid 10-bit I/Q (`POST_W: 04c0a7e2 04c0abd7 ...`, `POST_B0: 04c0abec 04c0bbdb ...`).
  - `0x60033d90 = 0x000c2040` waveform (`wav_p0f.txt`, `256` words @ `16 MS/s`): `or=0x04cfffff, and=0x04c00000` (`[19:0]` = two 10-bit signed values, fixed `0x04c` upper nibble), `P00` `mag=50.3 freq_avg=-6.7 kHz`, `PFF` `mag=50.8 freq_avg=+6.9 kHz`, `P0F` `mag=45.5 freq_avg=-6.0 kHz`. 64-lane sweep showed varying bytes only on lanes `0, 1, 2, 4, 23` (no BT-BB post-demodulator lane).
  - **Verdict:** **NO-GO** for `127 B` (`4.256 ms`) RX; **CONFIRMED** `5×` longer raw I/Q capture (`1.024 ms` @ `16 MS/s`).
- **Option #2 — Active-Signal `BLE_DIAGCNTL` (`0x60031050→0x54`) & `BLE_DIAGCNTL2` (`0x60031058→0x5c/0x54`):**
  - Clean full 64-bank buffered sweep completed for `P00` and `P0F` (`IDLE`/`PFF` hit `BLE assert rwble.c 513, param 00008000` on an earlier RX stop/start):
    - `0x60031050→0x54`: `38` active banks, **`0` bits flagged** as a `250 kHz` bitstream / `P00`-vs-`PFF` demodulator output (`bank=0x3f` confirmed live lock, `bank=0x05` slow latch).
    - `0x60031058→0x5c/0x54`: **`0` active banks** (`d2_any5c=00000000, d2_any54=00000000`).
  - **Verdict:** **NO-GO** for raw 2 Mbps RX bitstream readout.
- **Option #3 — BT-BB (`0x60011000..0x600119fc`) Live Register Diff Scan:**
  - Confirmed **256-byte aliasing** across `0x600110xx`/`1xx`/`2xx`/`3xx` and `0x600118xx`/`9xx`.
  - Clean `128`-snapshot scan of unique blocks (`0x000..0x0fc`, `0x800..0x8fc`, `75` non-zero regs) across `P00`/`PFF`/`P0F` found only **6 dynamic/diffing registers**: `0x6001106c`, `0x60011070`, `0x60011080`, `0x60011088`, `0x600110b0` (known RSSI/channel power), and `0x6001186c`. None exposes a 2 Mbps bitstream or fast discriminator (`0x60011070`/`0x60011080` froze static during strong locked `PFF`).
  - **Verdict:** **NO-GO** for raw 2 Mbps RX bitstream readout.

### Remaining Silicon Steps

1. **RX (>30 B / 127 B):** All internal C3 taps explored (`RXPH[15:8]`, `DATA_IDX`, `BLE_DIAGCNTL` `0x00..0x7F` incl. matched-AA `P0F`, `BLE_DIAGCNTL2` `0x00..0x3F`, `0x60031000..0x600313fc` live diff, `0x60011xxx`, and `adctrig` `80/16 MS/s` + `b14=1` ring). Follow-up `rx_ext.elf` (`6f8e9bd159bdaeb872d05d62ab048d754cf6d5f75087e764ed450ff52e7503b3`, `2026-12-24`) confirmed `0x6003105c` RW mask `0xffffffff`, `0x60031050` banks `0x40..0x7F` are non-aliased (`alias_eq=24..26, alias_diff=38..40`) with `0` toggling banks (only static `0x43=0x80, 0x44=0x05, 0x46=0x10`), and `0` dynamic registers during capture across `0x60031000..0x600313fc` (`14` inter-mode timer/counter diffs only). Full `127 B` single-chip RX on ESP32-C3 ECO3 is **not viable** via known hardware paths; keep `FORMAT=29` (`<=30 B` PSDU) for native BLE RX, or `16 MS/s` `adctrig` (`1.024 ms`) for short research I/Q captures.
2. **TX integration (optional):** Choose between `FORMAT=2` + `INFINITETX=1` ping-pong (hardware GFSK, low CPU) vs. FE NCO direct MSK (enables odd IEEE 802.15.4 channels `11..25` via `±1 MHz` offset) and verify against an external IEEE 802.15.4 radio (locks absolute `+df`/`-df` polarity).
