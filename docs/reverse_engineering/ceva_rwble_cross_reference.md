# CEVA RivieraWaves BLE Cross-Reference Audit: `RFTESTCNTL[25:24]`, `BLE_DIAGCNTL` & `CS.FORMAT = 28`

> **Purpose:** Apply the Hypothesis-Only Rule from [ceva_rwble_reference_guideline.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_reference_guideline.md) to three open ESP32-C3 ECO3 RW-BLE questions: (1) `RFTESTCNTL[25:24]` and adjacent test-stat registers `0x600310d4`/`0x600310d8`, (2) `BLE_DIAGCNTL` (`0x60031050`) / `BLE_DIAGCNTL2` (`0x60031058`) bank mappings, and (3) `CS.FORMAT = 28` (`0x1C`, `TXTEST`) repetition and the `TXLENGTHSRC = 1` cutoff.
>
> **Pinned to:** ESP-IDF v6.1 (`fff9895c82d744c7237be8847347bdd1b07c6643`), ESP32-C3 ECO3 rev 0.3+/0.4, `esp32c3_rev3_rom.elf` (SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`), `libbtdm_app.a` (SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`).
>
> **Updated `2026-12-23` after live ESP32-C3 v0.4 silicon probing** (probe ELF SHA-256 `cba808758ef89b8e5a46d41188734e91163f0969ffbeeb6b4362dc833e75da68`, see [validation.md](file:///Volumes/Projects/esp32c3-iso/docs/validation.md)).
>
> **Confidence tags:**
> - **CONFIRMED** — proven by pinned C3 ROM/`libbtdm_app.a` disassembly and/or live ESP32-C3 v0.4 silicon measurements.
> - **HYPOTHESIS (from `<vendor doc>`)** — inferred from third-party CEVA RW-BLE licensee documentation, **not** yet proven on C3 silicon.
> - **UNKNOWN on C3** — not present in C3 binaries and not yet characterized on silicon.

---

## 1. `RFTESTCNTL` (`0x600310d0`) Bits `[25:24]` & Status Registers `0x600310d4`/`0x600310d8` — **CONFIRMED**

### 1.1 C3 Binary & Silicon Anchor

- **ROM & archive disassembly (`esp32c3_rev3_rom.elf`, `libbtdm_app.a`):** `r_lld_test_start` / `r_lld_test_stop` / `r_lld_test_frm_isr_hack` touch only `0x600310d0` bits `[11]`, `[12]`, `[13]`, `[27]`. Zero references exist to `0x600310d4` or `0x600310d8`; ROM reads counts from `CS[0]+68` and `CS[0]+74`.
- **Live ESP32-C3 v0.4 silicon (`2026-12-23`):** Idle reset `0x00000000`, readback mask **`0x8b00f9ff`**. **All** CEVA `RSL15` `BB_RFTESTCNTL` / `RFTEST{TX,RX}STAT` hypotheses are now **CONFIRMED on silicon**:

| C3 Address / Bits | Status | Verified Silicon Behavior (ESP32-C3 v0.4) |
| --- | --- | --- |
| `0x600310d0[8:0]` | **CONFIRMED** | `TXLENGTH` (`0..511 B` when `TXLENGTHSRC=1`) |
| `0x600310d0[11]` | **CONFIRMED** | `TXPKTCNTEN` (gates `CS[0]+68` and `0x600310d4`) |
| `0x600310d0[12]` | **CONFIRMED** | `TXPLDSRC` (`0` = EM buffer, `1` = HW PRBS) |
| `0x600310d0[13]` | **CONFIRMED** | `PRBSTYPE` (`0` = PRBS9, `1` = PRBS15) |
| `0x600310d0[14]` | **CONFIRMED** | `TXLENGTHSRC` (`0` = `TXDESC`, `1` = `RFTESTCNTL.TXLENGTH`) |
| `0x600310d0[15]` | **CONFIRMED** | `INFINITETX` (`1` = continuous gapless TX burst) |
| **`0x600310d0[25:24]`** | **CONFIRMED** | **`PERCOUNT_MODE[1:0]`** (when `RXPKTCNTEN=1` in `FORMAT=29` RX):<br>• `0x0`: valid packets (no error) — ambient `ok=5, crc=2 -> cs74=5`; forced CRC `ok=0, crc=3 -> cs74=0`; dummy AA `-> cs74=0`<br>• `0x1`: AA/sync-miss detections — `~6,870/s` (`2738`/`2711` in 400 ms, `1374` in 200 ms)<br>• `0x2`: CRC error detections — ambient `ok=8, crc=2 -> cs74=2`; forced CRC `ok=0, crc=5 -> cs74=5`; dummy AA `-> cs74=0`<br>• `0x3`: combined reception errors (AA misses + CRC errors) — ambient `2749` (400 ms), forced CRC `2665` (400 ms), dummy AA `1374` (200 ms, matches `mode=1`) |
| `0x600310d0[27]` | **CONFIRMED** | `RXPKTCNTEN` (gates `CS[0]+74` and `0x600310d8`) |
| `0x600310d0[31]` | **CONFIRMED** | `INFINITERX` (`1` = single continuous RX capture) |
| **`0x600310d4`** | **CONFIRMED** | **`RFTESTTXSTAT`**: live HW TX packet counter mirroring `CS[0]+68` (pre/post-abort `7/7`, `6/7` on in-flight 7th packet, `1/1` on single-packet `len >= 118`) |
| **`0x600310d8`** | **CONFIRMED** | **`RFTESTRXSTAT`**: live HW RX/PER counter mirroring `CS[0]+74` (`mode 0`: `5/5`, `mode 2`: `2/2` & `5/5`, `mode 1`: `0xab1/0xab2`, `mode 3`: `0xabc/0xabd`) |

---

## 2. `BLE_DIAGCNTL` (`0x60031050`), `BLE_DIAGSTAT` (`0x60031054`) & `BLE_DIAGCNTL2` (`0x60031058`)

### 2.1 C3 Binary & Silicon Anchor (CONFIRMED)

- **Binary anchors (`libbtdm_app.a`, ROM):** `r_lld_core_init` writes `0` then `s1` to `0x60031050`; `arch_main.o` (`.L194`) writes `0x87828180` (`0x00/01/02/07`); `ble_debug_controller_snap` probes `0x83828180` (`0x00/01/02/03`) and `0x838295a8` (`0x28/15/02/03`); ROM `r_rwble_isr` (`0x4002e76e..0x4002e7a4`) logs `DIAG0`/`DIAG1` and `0x6001106c..0x60011080` on `ERRORINT`.
- **Live ESP32-C3 v0.4 idle readbacks (`2026-12-23` / `2026-12-24`):**
  - `0x60031050` (`BLE_DIAGCNTL`): reset `0x00000000`, writability mask **`0xffffffff`** (**CONFIRMED** RW).
  - `0x60031058` (`BLE_DIAGCNTL2`): reset `0x00000000`, writability mask **`0xffffffff`** (**CONFIRMED** physically implemented RW register, unused by C3 ROM/archive; `0` active banks across `0x00..0x3F`).
  - `0x6003105c`: reset `0x00000000`, writability mask **`0xffffffff`** (**CONFIRMED** RW, `2026-12-24` `rx_ext.elf` `6f8e9bd159bdaeb872d05d62ab048d754cf6d5f75087e764ed450ff52e7503b3`; unused by C3 ROM/archive, likely `DEBUGADDMAX`/`DEBUGADDMIN` or unrouted debug reg — **HYPOTHESIS**).
  - `0x60031054` (`BLE_DIAGSTAT`): idle `0x00000000`.
- **Extended `0x40..0x7F` banks & `0x60031000..0x600313fc` live diff (`2026-12-24`, `rx_ext.elf` `6f8e9bd15...`, **CONFIRMED**):**
  - **`0x60031050` banks `0x40..0x7F` are NOT aliases of `0x00..0x3F`** (`alias_eq=24..26, alias_diff=38..40` across pre-sync `IDLE`/`PFF` and matched-AA `P0F`), have **`0` toggling banks**, and only **3 static non-zero banks**: `0x43=0x80`, `0x44=0x05`, `0x46=0x10` (pre- and post-sync).
  - **`0x60031000..0x600313fc` live diff** (`256` words, skipping `0x60031018` `INTACK` and `0x600312d8` IRQ FIFO, `64` snapshots/mode across `IDLE`/`P00`/`PFF`/`P0F`, `99` non-zero regs): **`0` registers changed dynamically during any capture (`c=0`)**; the 14 inter-mode diffs were strictly timers/counters/event metadata (`0x1c, 0x20, 0x24, 0xec, 0x100, 0x104, 0x108, 0x10c, 0x110, 0x178, 0x17c, 0x2cc, 0x308, 0x30c`).
  - **Matched-AA (`0x71764129`) `PAT_0F` check:** `INF1` printed `d8=0, cs74=0, SYNC=0/0, DEN=0/0, DATA=0/0, CLK=0/0` (because `tx_pat` used `INFINITETX=1` 15 ms bursts, emitting AA only once per burst; `INF0` summary line was missing before `P0_BEGIN`, while `P0` 128-bank sweep showed `42` active banks with `0x0e=0x64` static and only `0x07`/`0x3f` toggling `>=6` times). No new demodulator bitstream bank appeared. *(Note: `P00` in Test A and `P1` in Test C hit `BLE assert rwble.c 513, param 00008000` / `00400020`.)*
- **GPIO Matrix direct RX signals (`Probe 3A`):**
  - Pre-sync `FORMAT=29` (`2M ch22`, dummy AA `0x12345678`, `INFINITERX=1`, `2 ms`): `RW_RX_ON(110)` high `70%`; `DATA_EN(105)=0`, `DATA(106)=0`, `CLK_GPIO(121)=0`, `SYNCFOUND(102)=0`.
  - Ambient `FORMAT=29` (`1M ch37`, `AA=0x8e89bed6`, `150 ms`, `rxint=4, desc=5, ok=3`): `RW_RX_ON(110)` `2031` edges (`98%` high); `CLK_GPIO(121)` **`3552` edges (`~11 kHz`)**; `DATA_EN(105)=0`, `DATA(106)=0`, `SYNCFOUND(102)=0`.
  - **Verdict:** `DATA_IDX (106)` is **not** a pre-sync raw 2 Mbps chip stream.

### 2.2 Live `BLE_DIAGCNTL` `0x00..0x3F` Bank Sweep Summary (`BLE_DIAGSTAT[7:0]`, **CONFIRMED** Activity)

Sweeping `0x60031050 = 0x80808080 | (bank * 0x01010101)` returned **41/64 active (non-zero or toggling) banks** in both pre-sync `FORMAT=29` RX (`500 µs/bank`) and `INFINITETX=1` `FORMAT=28` TX (`250 µs/bank`). (`GPIO_LC_DIAG0..2` stayed `0` throughout; routing them may require `BLE_DIAGCNTL2`/pad-enable configuration — **UNKNOWN on C3**.)

| Bank | RX `or`/`and`/`tog` & Edges (`500 µs`) | TX `or`/`and`/`tog` & Edges (`250 µs`) | Observation (**CONFIRMED** behavior; signal names **UNKNOWN**) |
| --- | --- | --- | --- |
| **`0x3f`** | `bf/80/3f`, `e=[320,308,276,254,76,76,0,0]` (`smp=709`) | `9b/9b/00` (static) | **CONFIRMED 6-bit (`0..63`) `±1`-stepping `mod 64` baseband monitor (NOT a hard-sliced 2 Mbps RX bitstream; `2026-12-24`):** Two-board `6.666 MHz` capture (`tx_3f cdc261fc...` -> `rx_3f 7d1e214e...` / `122512fe...`): Run 1 `PAT_00`/`PAT_FF`/`PAT_0F`/`PAT_55` `h` centered at `57.13`/`57.46`/`56..58`/`57.42`; Run 2 shifted `+2` counts to `59.13`/`60.49`/`58..61`/`60.11` (`IDLE` uniform `0..63`). `PAT_0F` (`250 kHz`) swung `±1..1.5` LSBs at `27`-sample (`4.05 µs` = `246.9 kHz`) period, `step deltas = ±1` only. `F25`/`F127` NCO Mode B decode failed (`no_sfd`, best `18..27` err). `GPIO_LC_DIAG0..2` stuck `h=[4096,0,4096], e=[0,0,0]`. |
| **`0x04`** | `6f/00/6f`, `e=[375,499,251,126,0,124,126,0]` (`smp=563`) | `6f/00/6f`, `e=[183,248,131,66,0,54,56,0]` (`smp=285`) | Exact binary-divider ratios (`~1 MHz / 500 kHz / 250 kHz`) in both RX & TX |
| **`0x07`** | `08/00/08`, `e[3]=250` | `18/00/18`, `e[3]=126, e[4]=2` | Periodic toggle in RX & TX |
| **`0x08` / `0x34`** | `0a/02/08`, `e[3]=356` | `0a/02/08`, `e[3]=178` | Identical clock/strobe toggle in RX & TX |
| **`0x12`** | `00/00/00` (silent) | `f0/00/f0`, `e=[0,0,0,0,174,68,141,36]` (`smp=401`) | **TX-only high-rate 4-bit toggling bus** |
| **`0x25`** | `41/41/00` (static) | `32/02/30`, `e[4]=213, e[5]=152` (`smp=423`) | **TX-only toggling** (2 bits) |
| **`0x35`** | `00/00/00` (silent) | `1c/00/1c`, `e=[0,0,87,87,243,0,0,0]` (`smp=405`) | **TX-only toggling** (3 bits) |
| `0x00`..`0x03`, `0x15`, `0x28` | Static (only `0x00` had 1–2 edge transition) | Static | Control/FSM snapshot banks used by `ble_debug_controller_snap` & `r_rwble_isr` (not bitstreams) |

*(Exact CEVA internal signal names for `0x3f`, `0x04`, `0x12`, `0x25`, `0x35` remain **UNKNOWN on C3** because public onsemi `RSL10`/`RSL15` manuals omit the `0x00..0x3F` bank table.)*

---

## 3. `CS.FORMAT = 28` (`0x1C`, `TXTEST`) `TXLENGTHSRC = 1` `625 µs` Cutoff — **CONFIRMED**

- **Live ESP32-C3 v0.4 sweep (`2M PHY, ch 22, WHIT_DSB=1, INFINITETX=0, 5 ms` window, `RW_TX_ON` `1 µs` edge poll):**
  - `TXLENGTH = 0, 32, 60, 100, 110, 115` (`pw = 144, 272, 384, 544, 584, 604 µs`): **`pulses = 7, per = 625 µs, cs68 = 7, d4 = 6..7/7`**.
  - **`TXLENGTH = 118, 120, 122, 125, 130, 150, 200` (`pw = 616, 624, 632, 644, 664, 744, 944 µs`): `pulses = 1, per = 0 µs, cs68 = 1, d4 = 1/1`**.
- **Mechanism (**CONFIRMED**):** `TXLENGTHSRC=1` does **not** implement a dedicated single-shot mode. It still paces packets onto the `625 µs` baseband slot grid, and stops after packet 1 when airtime leaves `<~20 µs` before the next `625 µs` slot edge (`115 B -> 604 µs` repeats; `118 B -> 616 µs` stops after 1). `RFTEST_ABORT` (`RWBLECNTL[26]`) is still required in every case to complete `ENDEVTINT`.
- **Direct Auracast BIS Broadcaster (`c3_bis_tx_driver.c`) implication:** Standard LC3 PDUs (`<=100 B`, `<=544 µs` on 2M PHY) **will repeat every `625 µs`** even with `TXLENGTHSRC=1`. Single-shot BIS TX must terminate explicitly with a timed `RFTEST_ABORT` (`0x60031000 |= 0x04000000`) immediately after packet airtime and verify `CS[0]+68 == 1` (or `0x600310d4 == 1`).

---

## 4. Remaining Follow-Up Probes (ESP32-C3 v0.4)

| Priority | Target | Probe | Why It Matters |
| --- | --- | --- | --- |
| **1** | `c3_bis_tx_driver.c` Gate #1 | Add timed `RFTEST_ABORT` + `CS[0]+68 == 1` check, then execute Gates #2–#5 | Unblocks live Auracast BIS Broadcaster RF TX |
| **2** | `BLE_DIAGCNTL` `bank = 0x3f` & `GPIO_LC_DIAG0..2` | Test `BLE_DIAGCNTL2` (`0x60031058`) routing for `GPIO_LC_DIAG0..2` and capture `bank = 0x3f` at higher rate against a known 2M packet from a second C3 | Determines whether `0x3f` carries usable 2 Mbps demodulated RX bits for 127 B IEEE 802.15.4 RX |
| **3** | `INFINITETX=1` dynamic EM re-fetch (OTA) | Second C3 running `FORMAT=29` RX (`WHIT_DSB=1`) capturing mid-burst overwrite (Probe 2C) | Proves whether `INFINITETX=1` enables arbitrary-length (>255 B / 127 B 802.15.4) TX |
