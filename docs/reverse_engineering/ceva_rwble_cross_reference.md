# CEVA RivieraWaves BLE Cross-Reference Audit: `RFTESTCNTL[25:24]`, `BLE_DIAGCNTL` & `CS.FORMAT = 28`

> **Purpose:** Apply the Hypothesis-Only Rule from [ceva_rwble_reference_guideline.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_reference_guideline.md) to three open ESP32-C3 ECO3 RW-BLE questions: (1) undocumented RW bits `RFTESTCNTL[25:24]` and adjacent test-stat registers, (2) `BLE_DIAGCNTL` (`0x60031050`) bank mappings, and (3) `CS.FORMAT = 28` (`0x1C`, `TXTEST`) repetition and the `TXLENGTHSRC = 1` single-packet quirk.
>
> **Pinned to:** ESP-IDF v6.1 (`fff9895c82d744c7237be8847347bdd1b07c6643`), ESP32-C3 ECO3 rev 0.3+/0.4, `esp32c3_rev3_rom.elf` (SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`), `libbtdm_app.a` (SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`).
>
> **Confidence tags:**
> - **CONFIRMED** — proven by pinned C3 ROM/`libbtdm_app.a` disassembly and/or live ESP32-C3 v0.4 silicon measurements.
> - **HYPOTHESIS (from `<vendor doc>`)** — inferred from third-party CEVA RW-BLE licensee documentation whose bit positions align with C3, **not** yet proven on C3 silicon.
> - **UNKNOWN on C3** — not present in C3 binaries and not recoverable from public licensee docs.

---

## 1. `RFTESTCNTL` (`0x600310d0`) Bits `[25:24]` & Adjacent Status Registers

### 1.1 C3 Binary & Silicon Anchor (CONFIRMED)

- **ROM & archive disassembly (`esp32c3_rev3_rom.elf`, `libbtdm_app.a`):**
  - `r_lld_test_start` (`0x4002a1ca`, `0x4002a480..0x4002a4ae`, `0x4002a700`) and `r_lld_test_stop` (`0x4002a8be`) / `r_lld_test_frm_isr_hack` (`lld_test.o`, offset `0x3a`) access `0x600310d0` (`+0xD0`), touching only bits `[11]`, `[12]`, `[13]`, and `[27]`.
  - **Zero references** exist in `esp32c3_rev3_rom.elf` or `libbtdm_app.a` to `0x600310d4` or `0x600310d8`; C3 ROM reads DTM packet counts from `CS[0]+68` (TX) and `CS[0]+74` (RX).
- **Live ESP32-C3 v0.4 silicon (`2026-12-23`, see [validation.md](file:///Volumes/Projects/esp32c3-iso/docs/validation.md)):**
  - Idle reset value: `0x00000000`; writability readback mask: **`0x8b00f9ff`**.
  - Behaviorally verified fields: `[8:0]` `TXLENGTH`, `[11]` `TXPKTCNTEN`, `[12]` `TXPLDSRC`, `[13]` `PRBSTYPE`, `[14]` `TXLENGTHSRC`, `[15]` `INFINITETX`, `[27]` `RXPKTCNTEN`, `[31]` `INFINITERX`.
  - Bits `[25:24]` (`0x03000000`) are **RW in silicon readback**, behavior untested.

### 1.2 CEVA Licensee Cross-Reference

Accounting for the known base-offset shift (`+0xD0` on C3 ECO3 vs `+0xE0` on older RW-BLE 4.2/5.0 cores), bit positions `[8:0]`, `[11]..[15]`, `[27]`, and `[31]` match onsemi `RSL15` `BB_RFTESTCNTL` and Renesas/Dialog `BLE_RFTESTCNTL_REG` 1:1.

| C3 Address / Bits | C3 Status | Cross-Reference Mapping & Tag |
| --- | --- | --- |
| `0x600310d0[8:0]` | **CONFIRMED** | `TXLENGTH` (`0..511 B` when `TXLENGTHSRC=1`) |
| `0x600310d0[11]` | **CONFIRMED** | `TXPKTCNTEN` (gates `CS[0]+68`) |
| `0x600310d0[12]` | **CONFIRMED** | `TXPLDSRC` (`0` = EM buffer, `1` = HW PRBS) |
| `0x600310d0[13]` | **CONFIRMED** | `PRBSTYPE` (`0` = PRBS9, `1` = PRBS15) |
| `0x600310d0[14]` | **CONFIRMED** | `TXLENGTHSRC` (`0` = `TXDESC`, `1` = `RFTESTCNTL.TXLENGTH`) |
| `0x600310d0[15]` | **CONFIRMED** | `INFINITETX` (`1` = continuous gapless TX burst) |
| **`0x600310d0[25:24]`** | **RW confirmed; behavior untested** | **HYPOTHESIS (from onsemi `RSL15` Hardware Reference `BB_RFTESTCNTL`)**: `PERCOUNT_MODE[1:0]` — active in RF direct RX test mode when `RXPKTCNTEN=1`:<br>• `0x0` (`PERCOUNT_MODE_0`): correctly received packets (no error)<br>• `0x1` (`PERCOUNT_MODE_1`): Access Address error detections only<br>• `0x2` (`PERCOUNT_MODE_2`): CRC error detections only (or errors leading to CRC failure, e.g., length / RX timing errors)<br>• `0x3` (`PERCOUNT_MODE_3`): reception errors (combined / alternative error count) |
| `0x600310d0[27]` | **CONFIRMED** | `RXPKTCNTEN` (gates `CS[0]+74`) |
| `0x600310d0[31]` | **CONFIRMED** | `INFINITERX` (`1` = single continuous RX capture) |
| **`0x600310d4`** | **UNKNOWN on C3** (never referenced) | **HYPOTHESIS (from onsemi `RSL10`/`RSL15` `BB_RFTESTTXSTAT`)**: TX packet count register latched on `RFTEST_ABORT` (note: offset shift relative to RSL10/15's absolute base) |
| **`0x600310d8`** | **UNKNOWN on C3** (never referenced) | **HYPOTHESIS (from onsemi `RSL10`/`RSL15` `BB_RFTESTRXSTAT`)**: RX packet/PER count register latched on `RFTEST_ABORT` |

### 1.3 Proposed C3 v0.4 Verification Test

1. In `FORMAT=29` RX on a busy ambient channel (e.g., ch 37 1M) with `RXPKTCNTEN=1` (`bit 27`) and `INFINITERX=0`, sweep `bits [25:24] = 0, 1, 2, 3` over identical 200 ms windows and compare `CS[0]+74` against actual `RXDESC` valid vs `CRC_ERR` (`d[1] & 0x0008`) counts (inject one intentional CRC error packet from a second board or `WHIT_DSB=1` mismatch to distinguish modes `0x1`/`0x2`/`0x3`).
2. Read `0x600310d4` and `0x600310d8` immediately before and after `RFTEST_ABORT` in both `FORMAT=28` TX (`TXPKTCNTEN=1`) and `FORMAT=29` RX (`RXPKTCNTEN=1`) to check whether they mirror `CS[0]+68`/`CS[0]+74` or return `0` / RAZ.

---

## 2. `BLE_DIAGCNTL` (`0x60031050`) & `BLE_DIAGSTAT` (`0x60031054`) Bank Mapping

### 2.1 C3 Binary Anchor (CONFIRMED)

| Location | Access & Exact Value Written | Notes |
| --- | --- | --- |
| `libbtdm_app.a(lld.o):r_lld_core_init` (`0x70`, `0x130`) | `sw zero, 80(a3)` then `sw s1, 80(a5)` (`0x60031050`) | Clears and initializes `BLE_DIAGCNTL` |
| `libbtdm_app.a(arch_main.o)` (`.L194`, `0x36..0x48`) | Writes **`0x87828180`** (banks `0x00, 0x01, 0x02, 0x07`) to `0x60031050`, reads `0x60031054` | Asserts (line `936`) if `((*(uint32_t *)a3) & 4) \| diagstat != 0` after `0xf4240` iterations |
| `libbtdm_app.a(lld_debug_snap.o):ble_debug_controller_snap` (`0x368..0x37e`) | Saves `0x60031050`, writes **`0x83828180`** (`0x00, 0x01, 0x02, 0x03`), reads `0x60031054`, writes **`0x838295a8`** (`0x28, 0x15, 0x02, 0x03`), reads `0x60031054`, restores `0x60031050` | Snapshots two fixed bank sets for crash diagnostics |
| `esp32c3_rev3_rom.elf:r_rwble_isr` (`0x4002e76e..0x4002e7a4`) | On `ERRORINT` (bit 8): writes `s6` to `0x60031050`, prints `DIAG0 %08x` (`0x3ff1b3c4`), writes **`0x838295a8`**, prints `DIAG1 %08x` (`0x3ff1b3d0`), then dumps BT-BB `0x6001106c..0x60011080` | Note: `s6` is saved at `0x4002e666` (caller-supplied register) |
| `0x60031058` / `0x6003105c` | **Zero references** in C3 ROM or `libbtdm_app.a` | Dialog `BLE_DIAGCNTL2_REG` / `BLE_DIAGCNTL3_REG` equivalents unreferenced on C3 (**UNKNOWN on C3**) |

ESP32-C3 GPIO Matrix (`soc/gpio_sig_map.h`, **CONFIRMED**) exposes `GPIO_LC_DIAG0_IDX (114)`, `GPIO_LC_DIAG1_IDX (115)`, and `GPIO_LC_DIAG2_IDX (116)` alongside `DATA_EN_IDX (105)`, `DATA_IDX (106)`, `CLK_GPIO_IDX (121)`, `SYNCFOUND_FLAG_IDX (102)`, `RW_TX_ON_IDX (109)`, and `RW_RX_ON_IDX (110)`.

### 2.2 CEVA Licensee Cross-Reference

- **Register bitfield layout — HYPOTHESIS (from onsemi `RSL10`/`RSL15` `BB_DIAGCNTL` & Renesas `DA14531`/`DA14585`/`DA1469x` `BLE_DIAGCNTL_REG`)** *(aligns with all C3 packed values `0x87828180`, `0x83828180`, `0x838295a8` where bit 7 of each byte is set and bit 6 is clear)*:
  - Byte 0 (`[7:0]`): `DIAG0_EN` (`[7]`), reserved (`[6]`), `DIAG0` 6-bit selector (`[5:0]`) → `BLE_DIAGSTAT[7:0]` (`ble_dbg0[7:0]`)
  - Byte 1 (`[15:8]`): `DIAG1_EN` (`[15]`), reserved (`[14]`), `DIAG1` 6-bit selector (`[13:8]`) → `BLE_DIAGSTAT[15:8]` (`ble_dbg1[7:0]`)
  - Byte 2 (`[23:16]`): `DIAG2_EN` (`[23]`), reserved (`[22]`), `DIAG2` 6-bit selector (`[21:16]`) → `BLE_DIAGSTAT[23:16]` (`ble_dbg2[7:0]`)
  - Byte 3 (`[31:24]`): `DIAG3_EN` (`[31]`), reserved (`[30]`), `DIAG3` 6-bit selector (`[29:24]`) → `BLE_DIAGSTAT[31:24]` (`ble_dbg3[7:0]`)
- **Bank selector table (`0x00..0x3F`) — PUBLIC-DOC CEILING / UNKNOWN on C3:**
  - onsemi's public `RSL10` and `RSL15` Hardware Reference manuals document the `BB_DIAGCNTL` bitfields but **omit the proprietary CEVA `0x00..0x3F` hex-to-signal mapping table**.
  - Renesas/Dialog public datasheets and `UM-B-045` document the same 6-bit selector structure and cite a few bank codes for debug/FEM routing — **HYPOTHESIS (from Renesas/Dialog `UM-B-045` & `DA145xx`/`DA146xx` docs)**:
    - `0x03`: RF/transceiver debug signal group
    - `0x1F`: `event_in_progress`
    - `0x20..0x28`: radio-controller / FEM TX/RX enable signals (e.g., `extrc_txen`, `radcntl_txen`, `radcntl_rxen`)
    - These manuals explicitly note that selector assignments vary across RW-BLE IP revisions and vendor wrappers.
  - **Exact signal names on ESP32-C3 for the observed banks (`0x00, 0x01, 0x02, 0x03, 0x07, 0x15, 0x28`) and which bank (if any) exposes raw demodulated RX bits / clock remain `UNKNOWN on C3`.**

### 2.3 Proposed C3 v0.4 Bank Sweep Protocol

1. While idle, run readback/writability checks on `0x60031050` (`BLE_DIAGCNTL`), `0x60031054` (`BLE_DIAGSTAT`), and `0x60031058` (to check whether a second diag bank register exists in silicon).
2. During active `FORMAT=29` RX (`INFINITERX=1`, `WHIT_DSB=1`, 2M PHY) and `FORMAT=28` TX, sweep `DIAG0 = 0x00..0x3F` (`0x60031050 = 0x80 | bank`, restoring the original value afterwards), prioritizing C3-observed and Dialog-hinted banks (`0x00..0x03`, `0x07`, `0x15`, `0x1F`, `0x24`, `0x25`, `0x28`).
3. Sample both `BLE_DIAGSTAT[7:0]` and `GPIO_LC_DIAG0..2_IDX (114..116)` via internal `FUN_IE=1` loopback (counting edge rates against `RW_TX_ON`/`RW_RX_ON` and `SYNCFOUND_FLAG_IDX`). Any bank showing ~2 MHz edges pre-sync during `FORMAT=29` RX is the primary 127 B IEEE 802.15.4 RX tap candidate.

---

## 3. `CS.FORMAT = 28` (`0x1C`, `TXTEST`) Repetition, `TXLENGTHSRC` Quirk & Broadcaster Impact

### 3.1 C3 Binary & Silicon Anchor (CONFIRMED)

- **C3 binary (`esp32c3_rev3_rom.elf`):** `r_lld_test_start` writes literal **`28` (`0x1C`)** for `TXTEST` (`0x4002a5ca`) and **`29` (`0x1D`)** for `RXTEST` (`0x4002a232`). Across all `r_lld_*` constructors, 13 `FORMAT` values are referenced (`2, 3, 4, 5, 6, 8, 9, 10, 11, 14, 15, 28, 29`; see [ble_phy_802154_long_frames_and_raw_demod.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ble_phy_802154_long_frames_and_raw_demod.md)).
  - **Known divergence:** Public summaries of older RW-BLE 4.x cores often list `0x00..0x06` (`TXTEST`/`RXTEST` at `0x05`). That table does **not** apply to ESP32-C3 ECO3 — do not copy `CS.FORMAT` codes from third-party docs.
- **Live ESP32-C3 v0.4 silicon (`2026-12-23`, `RW_TX_ON_IDX = 109` 1 µs edge poll, 5 ms window):**
  - `TXLENGTHSRC=0, INFINITETX=0` (`TXDESC = 32 B`): repeats every **`625 µs`** (`273 µs` HIGH, `cs68=7` when `bit 11 = 1` / `0` when `bit 11 = 0`), `txint=0`, `txdone=0`, requires `RFTEST_ABORT`.
  - `TXLENGTHSRC=1, INFINITETX=0`:
    - `TXLENGTH = 0`: `144 µs` HIGH, **`cs68=7`** (repeats every `625 µs`).
    - `TXLENGTH = 200`: `945 µs` HIGH, **`cs68=1`** (single packet, still needs `RFTEST_ABORT`).
    - `TXLENGTH = 400`: `1,744 µs` HIGH, **`cs68=1`** (single packet, still needs `RFTEST_ABORT`).
    - `TXLENGTH = 511`: `2,188 µs` HIGH, **`cs68=1`** (single packet, still needs `RFTEST_ABORT`).
  - `INFINITETX=1`: single uninterrupted gapless pulse (`4,186 µs` on 5 ms abort, `9,186 µs` on 10 ms abort).

### 3.2 CEVA Licensee Cross-Reference

- **HYPOTHESIS (from onsemi `RSL10`/`RSL15` `BB_RFTESTCNTL` & Renesas `DA145xx`/`DA1469x` `BLE_RFTESTCNTL_REG`):**
  - With `INFINITETX=0`, `TXTEST` paces discrete test packets onto the baseband **`625 µs` slot grid** until `RFTEST_ABORT` (`RWBLECNTL[26]`).
  - With `TXLENGTHSRC=1`, payload length is taken from 9-bit `RFTESTCNTL.TXLENGTH` instead of `TXDESC` (supporting up to `511`/`512 B`).
  - With `INFINITETX=1`, hardware transmits a normal packet start (preamble, AA, header) followed by an endless payload stream with no CRC24 (looping `TXLENGTH` bytes from EM when `TXPLDSRC=0`, or PRBS when `TXPLDSRC=1`).
- **Observed C3 `cs68=1` quirk at `TXLENGTH ∈ {200, 400, 511}` — UNKNOWN on C3:**
  - Public RSL10/RSL15/DA14xxx docs do **not** define a single-shot mode triggered by `TXLENGTHSRC=1`.
  - **HYPOTHESIS:** On C3 ECO3, `TXLENGTHSRC=1` still repeats when the packet fits inside one `625 µs` slot (e.g., `TXLENGTH=0 -> 144 µs < 625 µs` gave `cs68=7`), and stops after packet 1 only when airtime exceeds the `625 µs` slot boundary (`>~120 B` on 2M PHY; `200 B -> 945 µs > 625 µs` gave `cs68=1`).
  - **Quick check:** Probe `TXLENGTH = 60, 100, 120, 130` (on 2M PHY) with `TXLENGTHSRC=1, INFINITETX=0` in a 5 ms window — a sharp transition from `cs68 > 1` to `cs68 = 1` near `625 µs` confirms slot-overrun termination rather than a true single-shot feature.
- **Direct Auracast BIS Broadcaster (`c3_bis_tx_driver.c`) implication:**
  - Do **not** rely on `TXLENGTHSRC=1` to auto-stop single-shot BIS PDUs (standard LC3 frames are `<=100 B`, i.e., `<625 µs` on 2M PHY, so they are expected to re-trigger on the next `625 µs` slot).
  - Instead, terminate every BIS TX subevent explicitly with a timed **`RFTEST_ABORT` (`0x60031000 |= 0x04000000`)** immediately after packet airtime and verify **`CS+68 == 1`** (`TXPKTCNTEN=1`).

---

## 4. Ranked Silicon Verification Queue (ESP32-C3 v0.4)

| Priority | Target | Probe | Why It Matters |
| --- | --- | --- | --- |
| **1** | `TXLENGTHSRC=1` cutoff | Sweep `TXLENGTH = 60, 100, 120, 130` (`INFINITETX=0`, 2M PHY, 5 ms) | Confirms whether `cs68=1` is a `625 µs` slot-overrun artifact; finalizes `c3_bis_tx_driver.c` Gate #1 termination design |
| **2** | `BLE_DIAGCNTL` (`0x60031050`) bank sweep | Sweep `DIAG0 = 0x00..0x3F` + readback `0x60031058` during `FORMAT=29` RX & `FORMAT=28` TX (`GPIO_LC_DIAG0..2`) | Identifies exact C3 bank codes (incl. `0x00..0x03`, `0x07`, `0x15`, `0x28`) and tests whether raw pre-sync 2 Mbps RX chips are exposed |
| **3** | `RFTESTCNTL[25:24]` (`PERCOUNT_MODE`) & `0x600310d4`/`d8` | Sweep `[25:24] = 0..3` in `FORMAT=29` RX (`RXPKTCNTEN=1`); read `0x600310d4/d8` after `RFTEST_ABORT` | Upgrades or refutes RSL15 `PERCOUNT_MODE` and `RFTEST{TX,RX}STAT` hypotheses |
| **4** | `INFINITETX=1` dynamic EM re-fetch (OTA) | Second C3 running `FORMAT=29` RX (`WHIT_DSB=1`) capturing mid-burst overwrite (Probe 2C) | Proves whether `INFINITETX=1` enables arbitrary-length (>255 B / 127 B 802.15.4) TX |
