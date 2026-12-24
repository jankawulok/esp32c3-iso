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
| `0x60033d5c` (`MAC_DUMP_ADC_CTRL`) | `[13:0]` = `len + 1` (up to `16,384` words = 64 KB at `0x3fcb0000`)<br>`[16]` = `!(a3 & 1)`<br>`[17]` = `a4 & 1` (skips exact-count check at `0x16c` — **LIKELY** ring/stop mode)<br>`[18]` = DONE status (`slli a4, a5, 13; bgez`)<br>`[19]` = SW trigger pulse (`a1 == 0`, `0x1fa..0x218`)<br>`[23:20]` = `a2 << 20`<br>`[30:28]` = `a1 << 28` (trigger select)<br>`[31]` = arm / enable | **CONFIRMED** (`mac_common.o:adctrig`, `0x00..0x31a`); bit `[17]` ring semantics **LIKELY** |
| `0x60033d60` (`MAC_DUMP_ADC_STAT`) | `[13:0]` 14-bit word count / live write index<br>`[14]` wrap / full bit | **CONFIRMED** (`mac_common.o:adctrig`, `0x14c..0x168`, `0x308..0x326`) |
| `0x60033d90` | Initialized to `0x000c2040` in `mac_init` (`0xd0..0xd8`). No BT-BB post-demodulator lane selector value appears in `librftest.a`, `libphy.a`, or `libbtbb.a`. | **CONFIRMED** init; BT-BB lane mux **UNKNOWN** |
| `0x600c1020` | SRAM ownership mux: `[2:0]=2, [3]=1` (dump); `[2:0]=0` (CPU). CPU is disconnected while dump owns the bank. | **CONFIRMED** (`mac_common.o:adctrig`) |
| `0x6001c02c` | RX gain force (`[31:24]` gain, `[23]` enable) — **not** a demodulator tap. | **CONFIRMED** (`adctrig`, `phy_force_rx_gain`) |
| `0x6001cd0c` | Packs 5 fields (`[0]`, `[1]`, `[2]`, `[3]`, `[7:4]`); `register_chipv7_phy` (`0x18e..0x194`) writes `23` (`0x17`). Located in Wi-Fi PHY BB aperture (`0x6001cc00..0x6001cdff`); no BT-BB demodulator selector exposed. | **CONFIRMED** (`libphy.a:phy_chan_dump_cfg`) |

> **Track B1 Verdict:** Circular write-index readback (`0x60033d60[14:0]`) is **CONFIRMED** and `0x60033d5c[17]` is **LIKELY** ring mode, but the single 64 KB SRAM bank (`0x3fcb0000`) is exclusively muxed away from the CPU during capture, and **no confirmed register value** in `librftest.a`, `libphy.a`, or `libbtbb.a` routes BT-BB post-demodulator output (hard bits, soft bits, discriminator, or decimated BT I/Q) into the SRAM dump engine (**UNKNOWN / unsupported in binaries**).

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

## 4. Final Architectural Go / No-Go Matrix (127 B IEEE 802.15.4 = 1,064 B / 4.256 ms)

| Approach | Short Frames (≤25–30 B PSDU, 5 B ACKs) | Full 127 B PSDU RX | Full 127 B PSDU TX | Verdict & Notes |
| --- | --- | --- | --- | --- |
| **RW-BLE packetizer** (`FORMAT=28/29`, `WHIT_DSB=1`) | **CONDITIONAL GO** (`TXLENGTH <= 511 B` TX, ≤29–30 B RX) | **CONFIRMED NO-GO** (8-bit `RXPH[15:8]` = 255 B) | **CONFIRMED GO** up to `511 B` (`2,188 µs`, ~63 B PSDU); **`INFINITETX=1` (`bit 15`) gapless 4.2–9.2 ms CONFIRMED** — 127 B EM ping-pong **UNKNOWN** (needs 2nd C3 for OTA Probe 2C) | Silicon-verified `2026-12-23`: `RFTESTCNTL` mask `0x8b00f9ff` unlocks 9-bit `TXLENGTH` (`[14]/[8:0]`) and continuous `INFINITETX` (`[15]`) on C3 v0.4. |
| **Post-demodulator stream tap** (`DATA_IDX`/`CLK_GPIO_IDX` or `BLE_DIAGCNTL` → `GPIO_LC_DIAG0..2` → SPI2/I2S GDMA) | **EXPLORATORY / UNKNOWN** | **EXPLORATORY / UNKNOWN** *(best & only realistic 127 B RX path)* | **CONFIRMED NO-GO** (output-only tap) | 250 KB/s fits comfortably in GDMA DRAM (64 KB = 256 ms). Blocked only by pre-sync gating, clock rate, and AFC hold unknowns. |
| **Full raw I/Q RX (`adctrig`) + DAC TX (`dactrig`) SDR** | **NO-GO at 80 MS/s** (single bank) | **NO-GO at 80 MS/s** | **NO-GO at 80 MS/s** | Single exclusively-muxed 64 KB SRAM bank (`0x3fcb0000`) = `204.8 µs` at 80 MS/s (<5% of 4,256 µs). `<=3.85 MS/s` divider in `0x60033d90` is **UNKNOWN**. |
| **Hybrid (C3-only)** (GPIO-diag/SPI2-GDMA RX + `FORMAT=28` `INFINITETX` TX) | **VIABLE IF** Probe 1 succeeds | **VIABLE IF** Probe 1 succeeds | **EXPLORATORY / LIKELY** *(pending OTA Probe 2C EM re-fetch)* | If both Probe 1 (RX GPIO/GDMA) and Probe 2C (TX `INFINITETX` dynamic EM re-fetch) pass, **full bidirectional 127 B IEEE 802.15.4 becomes feasible on ESP32-C3**! Otherwise use ESP32-C6 / ESP32-H2. |

### Minimal Silicon Bench Verification Gate

1. **Probe 1 (~1 hour, highest value — 127 B RX feasibility):** During `FORMAT=29` (`INFINITERX=1`, `WHIT_DSB=1`, 2M PHY, logical ch 22 / 2450 MHz), route `DATA_IDX (106)`, `DATA_EN_IDX (105)`, and `CLK_GPIO_IDX (121)` (and then `GPIO_LC_DIAG0..2` while sweeping `BLE_DIAGCNTL` `0x60031050` banks `0x00..0xff`) into SPI2 slave GDMA via `FUN_IE=1` internal loopback. Confirm:
   - pre-sync activity (chips toggle before any BLE sync-word match),
   - exact `CLK_GPIO_IDX` frequency (expect 2 MHz / 16 MHz / etc.), and
   - clean recovery of a transmitted 802.15.4-like unwhitened chip stream over >=4.3 ms without AFC/CFO drift.
2. **Probe 2 (optional — DAC TX rate divider check):** Test whether writing non-default divider values to `0x60033d90` (or associated RF clock dividers) lowers the `dactrig` (`0x60033d64`) sample rate to `<=3.85 MS/s` while keeping RF carrier/PLL lock and acceptable image rejection.
