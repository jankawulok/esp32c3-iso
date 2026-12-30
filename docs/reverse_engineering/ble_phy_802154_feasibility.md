# Static RE Audit: Feasibility of IEEE 802.15.4 TX/RX via ESP32-C3 ECO3 RW-BLE 2M PHY

> **Scope:** Read-only static reverse-engineering audit evaluating whether the ESP32-C3 ECO3 RivieraWaves BLE (RW-BLE) baseband (2M PHY, fixed channel, no hopping) can transmit and receive arbitrary IEEE 802.15.4 2450 MHz O-QPSK chip streams (2.0 Mchip/s, DSSS performed in software) using Exchange Memory Control Structures (CS) and RX/TX descriptors, without full raw I/Q SDR. No C source files, tests, or firmware images were modified in this pass.

---

## 0. Pinned Provenance & Related Documentation

| Artifact | Value |
|---|---|
| SoC / Silicon Revision | ESP32-C3 ECO3 rev 0.3+ / 0.4 *(no ECO7 overlay symbols mixed)* |
| ESP-IDF | `v6.1`, commit `fff9895c82d744c7237be8847347bdd1b07c6643` |
| Controller Archive | `libbtdm_app.a` (SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`) |
| PHY / BT-BB Archives | `libphy.a`, `libbtbb.a` (under `components/esp_phy/lib/esp32c3/`) |
| ROM ELF | `esp32c3_rev3_rom.elf` (`20241011`, SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`) |
| Toolchain | `riscv32-esp-elf` `esp-14.2.0_20260121` |

Confidence tags:
- **CONFIRMED** — proven directly by disassembly + relocations of `esp32c3_rev3_rom.elf` / `libbtdm_app.a` / `libphy.a` / `libbtbb.a` (and/or prior live C3 v0.4 evidence recorded in repo docs).
- **LIKELY** — strongly supported by instruction dataflow, mask comparisons, or RF/spec physics, lacking direct silicon proof.
- **UNKNOWN** — unrecovered hardware consumer or untested silicon behavior.

Existing references (not duplicated here):
- [rom_symbols.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/rom_symbols.md)
- [baseband_controls.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/baseband_controls.md)
- [emi_mapping.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/emi_mapping.md)
- [c3_ble_controller_handbook.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/c3_ble_controller_handbook.md)
- [bis_tx_and_per_adv_re.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/bis_tx_and_per_adv_re.md)
- [c3_rx_record_re.c](file:///Volumes/Projects/esp32c3-iso/components/c3_cis_re/c3_rx_record_re.c)
- [c3_dtm_probe.c](file:///Volumes/Projects/esp32c3-iso/components/c3_cis_re/c3_dtm_probe.c)
- [c3_acl_bis_single.c](file:///Volumes/Projects/esp32c3-iso/components/c3_cis_re/c3_acl_bis_single.c)

> **Note:** ROM linker-map entries (`0x4000xxxx`) are jump stubs; all findings below were resolved to their actual ECO3 ROM bodies and verified against `libbtdm_app.a` overrides.

---

## 1. Control Structure (`CS`) Whitening Bypass & Arbitrary-Buffer TX

### 1.1 Critical Finding: Whitening Bypass Is Global MMIO, Not a CS Bit (CONFIRMED)

No per-activity Control Structure bit disables whitening. Both DTM RX and TX disable whitening through the **global** baseband control register `RWBLECNTL` (`0x60031000`):

- **`r_lld_test_start`** (`0x40001330 -> 0x4002a0ec`):
  - **RX branch** (`0x4002a1b8..0x4002a1c8`): reads `0x60031000`, clears/sets **bit 14 (`0x4000`, `WHIT_DSB = 1`)**, writes back.
  - **TX branch** (`0x4002a480..0x4002a492`): identically sets `0x60031000 |= 0x4000`.
- **`r_lld_test_stop`** (`0x40001334 -> 0x4002a888`, `0x4002a8c2..0x4002a8ca`) and `lld_test.o:r_lld_test_stop_hack`: clear `0x60031000 &= ~0x4000`.
- **`r_lld_adv_start`** (`0x40001058 -> 0x40018578`), **`r_lld_adv_start_set_cs`** (`0x40001b64 -> 0x40017dac`), **`r_lld_per_adv_start`**, and **`r_lld_con_start`** contain zero writes to any whitening-disable field in `CS` or `RWBLECNTL`.

**Operational impact:** Setting `RWBLECNTL[14] = 1` turns off whitening globally across all BLE activities on the chip. This is clean for dedicated 802.15.4 operation; coexisting with normal whitened BLE requires toggling bit 14 per scheduled event.

### 1.2 Critical Finding: Fixed Channel Encoding Uses BLE *Logical* Channel Index (CONFIRMED)

`r_lld_test_start` (`0x4002a3bc..0x4002a422`) passes the linear HCI RF channel `k = (f_MHz - 2402) / 2` (`0..39`) into **`r_lld_test_freq2chnl`** (`0x40001318 -> 0x40029c9e..0x40029cca`) and writes the return value into `CS+22[5:0]` (preserving `[15:6]`):

| Linear RF index `k` | Frequency (MHz) | `r_lld_test_freq2chnl(k)` (`CS+22[5:0]`) |
|---|---|---|
| `0` | `2402` | `37` (`0x25`) |
| `1..11` | `2404..2424` | `k - 1` (`0..10`) |
| `12` | `2426` | `38` (`0x26`) |
| `13..38` | `2428..2478` | `k - 2` (`11..36`) |
| `39` | `2480` | `39` (`0x27`) |

> **Pitfall:** For IEEE 802.15.4 **channel 20 (2450 MHz)**, linear RF index is `k = 24`, so **`CS+22[5:0]` MUST be `22` (`0x16`)**, **not `24`**. Writing `24` tunes the synthesizer to `2454 MHz`.

### 1.3 Side-by-Side CS Bitfield Table (`EM 0x0400 + 90 * act_id`)

Sources: `r_lld_test_start` (`0x4002a0ec`), `r_lld_test_evt_start_cbk` (`0x40029ccc`), `r_lld_adv_start_set_cs` (`0x40017dac`, `0x40017de0..0x40017ec8`, `0x400181da..0x400181e8`), `r_lld_adv_start` (`0x40018578`, `0x4001861e..0x40018942`), `r_lld_adv_ext_chain_none_construct` (`0x40014dca..0x40015054`).

| CS Off | Name | `lld_test` RX (`FORMAT=29`) | `lld_test` TX (`FORMAT=28`) | `lld_adv` TX (`FORMAT=4,5,6`) | Confidence |
|---|---|---|---|---|---|
| `+0` | `CNTL` | `[4:0]=29` (`RXTEST`), `[6]` `ant_rx`, `[7]` `ant_tx` | `[4:0]=28` (`TXTEST`), `[6]` `ant_rx`, `[7]` `ant_tx` | `[4:0]=4` (scannable/ext), `5` (conn), `6` (non-conn/non-scan ext & per_adv); `[6]` `ant_rx`, `[7]` `ant_tx`, `[10:8]` coex (`rwip_coex_cfg+2`) | **CONFIRMED** |
| `+2` | `LINKCNTL` | Untouched (activity 0) | Untouched (activity 0) | `0x0800 \| ((params[30]&1)<<7) \| act_id` (`0x4001880a..0x40018858`) | **CONFIRMED** |
| `+4` | `THRCORR`/`PHY` | `0x1000 \| ((phy-1)<<2)`; **2M = `0x1004`** (`0x4002a79a..0x4002a800`) | `0x1000 \| (phy-1)`; **2M = `0x1001`** (`0x4002a430..0x4002a43c`, `0x4002a7a8..0x4002a800`) | `(aux_phy<<4) \| (pri_phy<<2) \| pri_phy` (`0x40018782..0x40018806`; `aux_phy` updated in `0x40014fcc..0x40015040`). Codes: `0`=1M, `1`=2M, `2`=S8, `3`=S2 | **CONFIRMED** |
| `+6/+8/+10` | `BDADDR` | Unused | Unused | 6-byte advertiser address (`0x4001885c..0x400188ca`) | **CONFIRMED** |
| `+12/+14` | `SYNCWL/H` | `0x4129`/`0x7176` (`0x71764129`, customizable; `0x4002a36c..0x4002a38a`) | `0x4129`/`0x7176` (customizable) | `0xBED6`/`0x8E89` (`0x8E89BED6`; `0x400186cc..0x400186f0`) | **CONFIRMED** |
| `+16/+18` | `CRCINIT0/1` | `0x5555`/`0x0055` (`0x555555`, customizable; `0x4002a39c..0x4002a3b8`) | `0x5555`/`0x0055` (customizable) | `0x5555`/`0x0055` (`0x555555`; `0x40018708..0x4001872a`) | **CONFIRMED** |
| `+22` | `HOPCNTL` | `[5:0] = freq2chnl(k)`, `[15:6]` preserved (`0x4002a3f6..0x4002a422`) | Same | `0x8027` (`[5:0]=39`, `[15]=1`; `0x40018628..0x40018634`) | **CONFIRMED** |
| `+24` | `TXRXCNTL` | Untouched | `[7:0]` TX power index (`r_lld_test_set_tx_power` `0x40029bd2`) | Zeroed at `0x40018678`; rule registered via `MOD+508` (`r_bt_rtp_register_rule_cs_idx`) | **CONFIRMED** |
| `+26` | `RXWINSZDEF` | `0x8026` (`0x4002a31c..0x4002a322`) | Unused | Unused | **CONFIRMED** |
| `+28` | `ACLTXDESCPTR` | Unused | `0x1400` (`0x4002a5aa..0x4002a5b0`) | `0x1400 + (act_id*9)*14` (`0x40018684..0x400186b8`) | **CONFIRMED** |
| `+32` | `MAX_EVT_TIME` | Unused | Unused | `((props>>4)&8)` (`0x40018762..0x4001877e`) | **CONFIRMED** |
| `+38` | `CHMAP2` | Unused | Unused | `[7:5]` primary adv chmap bits (`0x400188ce..0x40018942`); `lld_per_adv` puts `aux_ch_idx` in `[15:10]` | **CONFIRMED** |
| `+40` | `RXMAXBUF` | `255` (`0x00FF`; `0x4002a334..0x4002a338`) | Unused | `0` (`0x40018746`) | **CONFIRMED** |
| `+42` | `RXMAXTIME` | `0` (`0x4002a352`) | Unused | `0` (`0x4001875e`) | **CONFIRMED** |
| `+52` | `AUXTXDESCPTR` | Unused | Unused | First `AUX_ADV_IND` TXDESC EM offset (`0x40015044..0x40015054`) | **CONFIRMED** |
| `+68/+70/+72` | TX counters | Unused | Zeroed (`0x4002a4bc..0x4002a4dc`); `CS+68` = TX count (`r_lld_test_frm_isr_hack`) | Unused | **CONFIRMED** |
| `+74/+76/+78` | RX counters | Zeroed (`0x4002a1f6..0x4002a21a`); `CS+74` = RX count (`r_lld_test_frm_isr`) | Zeroed (`0x4002a812..0x4002a836`) | Unused | **CONFIRMED** |

### 1.4 Arbitrary EM Payload Buffer TX & Mandatory 2-Byte PDU Header (CONFIRMED)

- **`r_lld_test_start` TX payload path** (`0x4002a43e..0x4002a728`):
  1. Allocates a 255-byte EM buffer via `IP+0xc4` (`r_ble_util_buf_acl_tx_alloc(255)`, pool `EM 0x9C00 + i*0x400`), storing the EM offset in `TXDESC[0]+4` (`TXDATAPTR`).
  2. Sets `RFTESTCNTL` (`0x600310d0`) bit 11 (`0x0800`, **`TXPKTCNTEN = 1`** — enables `CS+68` TX counter; corrected by 2026-12-23 C3 v0.4 silicon test, NOT `INFINITETX`).
  3. Tests `(1 << payload_type)`:
     - `payload_type ∈ {0, 3}` (mask `0x09`, PRBS9/PRBS15): sets `RFTESTCNTL[12] = 1` (`TXPLDSRC = 1`, HW PRBS generator) and `RFTESTCNTL[13] = payload_type & 1` (`PRBSTYPE`).
     - `payload_type ∈ {1, 2, 4, 5, 6, 7}` (mask `0xF6`, fixed byte patterns): `memcpy`s `data_len` bytes to `mapper(em_buf)` and **clears `RFTESTCNTL[12] = 0` (`TXPLDSRC = 0`, `0x4002a6fc..0x4002a70a`)** — hardware reads and transmits arbitrary payload bytes directly from `TXDATAPTR` in EM.
  4. Sets `TXDESC[0]+2` (`TXPHCE`) = `(data_len << 8) | (payload_type & 0x0F)` and clears `TXDESC[0]+0` bit 15 (`TXDONE = 0`).
- **Mandatory 2-byte BLE PDU header:** Both `TXDESC+2` (`FORMAT=28` `TXPHCE`) and `TXDESC+2` (`FORMAT=4/5/6` `TXPHADV` in `r_lld_adv_ext_pkt_prepare_set` `0x400148e2..0x40014950`) unconditionally emit a 2-byte BLE PDU header (`[7:0]` byte 0, `[15:8]` 8-bit length) after the 2-byte 2M preamble + 4-byte AA, followed by payload and a 3-byte BLE CRC24.
- **Why `lld_test` (`FORMAT=28`) beats `lld_adv` (`FORMAT=4/5/6`) for 802.15.4 TX:**
  - `lld_adv` on 2M PHY requires secondary `AUX_ADV_IND` chaining and mandatory extended-header metadata (`TXAEHEADER` `TXDESC+6`, `TXAUXPTR0/1` `TXDESC+8/+10`, `TXAEDATAPTR` `TXDESC+12`), shrinking usable raw bytes and adding primary-channel overhead.
  - `FORMAT=28` is TX-only (no RX window, no `T_IFS` gap), supports arbitrary AA/CRCInit/2M/channel + `TXPLDSRC=0` EM buffer, and emits only the minimal 2-byte BLE header before payload bytes. *(Single-shot `INFINITETX=0` auto-termination and non-zero `act_id` remain **UNKNOWN** until bench-tested.)*
- **802.15.4 TX framing & modulation note:**
  - Place the 802.15.4 SHR (`preamble + SFD 0xA7`) + PHR + PSDU directly inside the 255-byte EM payload after BLE's 2-byte header (any 802.15.4 receiver ignores BLE's preamble/AA/header while hunting for SFD).
  - **Modulation caveat (physical layer):** IEEE 802.15.4 uses 2.0 Mchip/s half-sine O-QPSK (equivalent to MSK, ±500 kHz deviation), while BLE 2M uses 2.0 Msym/s GFSK (`h ≈ 0.5`, ±500 kHz deviation). Software must encode O-QPSK chips into MSK frequency-deviation bits `d_k = ±(-1)^k · c_k · c_{k-1}` (exact `+df`/`-df` sign polarity to be locked down in Bench Step #3).

---

## 2. Continuous Single-Channel RX, CRC-Error Tolerance & 255-Byte Ceiling

### 2.1 Continuous RX Survives CRC Errors (CONFIRMED)

- `r_lld_test_start` RX sets `CS+0[4:0] = 29`, `CS+26 = 0x8026`, `CS+40 = 255`, `CS+42 = 0`, and `RFTESTCNTL[27] = 1` (`0x08000000`, **`RXPKTCNTEN`**, `0x4002a1ca..0x4002a1e0` — corrected by 2026-12-23 C3 v0.4 silicon test; `INFINITERX` is **bit 31** `0x80000000`).
- `r_lld_test_frm_cbk` (`0x4000131c -> 0x4002a090..0x4002a0ea`):
  - `status == 2` (`RXINT`) dispatches to `r_lld_test_rx_isr` (`0x40001328 -> 0x40029f16..0x40029f4a`), which simply loops `while (r_lld_rxdesc_check(0)) { r_lld_rxdesc_free(); }`. It never checks `d[1]` error bits and never stops the event.
  - `status == 0/1` dispatches to `r_lld_test_frm_isr_hack` (`lld_test.o`) → `r_lld_test_frm_isr` (`0x40029f68..0x4002a08e`), which terminates **only** when `env->state == 2` (set by `r_lld_test_stop_hack` via `RWBLECNTL |= 0x04000000` `RFTEST_ABORT`); otherwise it increments priority and re-inserts into `sch_arb`.
- **Live corroboration:** Existing repo evidence ([baseband_controls.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/baseband_controls.md), 2026-09-30) already confirmed `FORMAT=29` remains continuous until `RFTEST_ABORT`; [c3_dtm_probe.c](file:///Volumes/Projects/esp32c3-iso/components/c3_cis_re/c3_dtm_probe.c) `observation_push()` records both clean and CRC-error `error_nonempty` descriptors inside the same RX event.

### 2.2 RX Descriptor Layout (`EM 0x1000 + 20 * cursor`, `d[0..9]`)

Cross-verified across `r_lld_rxdesc_check` (`0x4002022c`), `r_lld_rxdesc_free` (`0x4001ffe8`), `lld.o:lld_le_pkt_err_set`, `r_lld_con_rx` (`0x4001a214`), `r_lld_con_rx_channel_assess` (`0x40019d70`), `r_lld_scan_process_pkt_rx` (`0x4002581a`, error mask `0x402d`), `r_lld_sync_process_pkt_rx_pkt_check` (`0x40028240`, mask `0x403d`), and `r_lld_adv_pkt_rx` (`0x400165ae`, mask `0x403d`).

| Word / Off | Name | Bits / Meaning | Evidence & Confidence |
|---|---|---|---|
| `d[0]` (`+0`) | `RXPTR` | `[15]` `RXDONE` (`1` = HW filled, `0` = armed); `[14:0]` next RXDESC EM offset | `r_lld_rxdesc_check` `0x40020288`, cleared in `r_lld_rxdesc_free` `0x40020212..0x40020226` — **CONFIRMED** |
| `d[1]` (`+2`) | `RXSTAT` | `[0]` (`0x0001`): `SYNC_ERR` — skips `sync_time_update`, increments `err[act][0]` | `r_lld_con_rx` `0x4001a2d8`, `lld_le_pkt_err_set` `0x52` — **CONFIRMED** |
| | | `[1]` (`0x0002`): ACL-only error bit (in `0x0066`; absent from `0x402d`/`0x403d`) | `r_lld_con_rx` `0x4001a318` — mask **CONFIRMED**; name `RXTIME`/`NESN_ERR` **LIKELY** |
| | | `[2]` (`0x0004`): Common error bit (in `0x0066`, `0x402d`, `0x403d`, `0x000f`) | Mask **CONFIRMED**; name `LEN_ERR` **LIKELY** |
| | | `[3]` (`0x0008`): `CRC_ERR` — runs after `sync_time_update`, skips supervision refresh, increments `err[act][1]` | `r_lld_con_rx` `0x4001a30e`, `lld_le_pkt_err_set` `0x70` — **CONFIRMED** |
| | | `[4]` (`0x0010`): `MIC_ERR` (ACL) / `PRIV_ERR` (Adv/Sync); absent from scan `0x402d` | `r_lld_con_rx` `0x4001a31e..0x4001a334` (`env+143=2`, `env+132\|=0x80`) — **CONFIRMED** |
| | | `[5]` (`0x0020`): Common error bit (in `0x0066`, `0x402d`, `0x403d`) | Mask **CONFIRMED**; name `LLID`/`TYPE_ERR` **LIKELY** |
| | | `[6]` (`0x0040`): ACL-only error bit (in `0x0066` only) | Mask **CONFIRMED**; name `SN`/`NESN_ERR` **LIKELY** |
| | | `[14]` (`0x4000`): Adv/Sync/Scan-only error/filter bit (in `0x402d`/`0x403d` only) | Mask **CONFIRMED**; name `DEVFILTER`/`RXBUF_OVFL` **LIKELY** |
| | | `[15]` (`0x8000`): `RXEMPTY` / SW-owned guard (set in `rxdesc_free`, inverted in `rxdesc_check`) | `0x400200e6..0x40020106`, `0x400203c4..0x400203ca` — **CONFIRMED** |
| `d[2]` (`+4`) | `RXPH` | `[7:0]` header byte 0; `[15:8]` captured 8-bit length (`0..255`) | `r_lld_con_rx` `0x4001a34a`, `r_lld_sync_process_pkt_rx_pkt_check` `0x4002831e` — **CONFIRMED** |
| `d[3]` (`+6`) | `RXCHASS` | `[7:0]` signed 8-bit RSSI (dBm); `[13:8]` 6-bit RX channel index | `r_lld_con_rx_channel_assess` `0x40019dbc..0x40019dd4` — **CONFIRMED** |
| `d[6]` (`+12`) | `RXLINKLBL` | `[15:11]` 5-bit `act_id` | `r_lld_rxdesc_check` `0x400203aa..0x400203b0` — **CONFIRMED** |
| `d[9]` (`+18`) | `RXDATAPTR` | `[15:0]` EM byte offset of payload buffer (`0x7805 + i*0x400`, 267 B usable in 272 B block) | `r_lld_rxdesc_free` `0x40020028..0x40020080` — **CONFIRMED** |

**EM payload retention on CRC failure:**
- Software path (**CONFIRMED**): `r_lld_rxdesc_check` does not filter or wipe on `d[1] & 0x0008`; `r_lld_rxdesc_free` unconditionally frees `d[9]` and zeroes it. Note that [c3_dtm_probe.c](file:///Volumes/Projects/esp32c3-iso/components/c3_cis_re/c3_dtm_probe.c#L366-L374) intentionally skipped copying when `error_flags_raw != 0u`.
- Hardware DMA retention (**LIKELY**, verify in Bench Step #2): RW-BLE streams payload bytes into `EM[d[9]]` prior to evaluating the trailing 3-byte CRC24, so payload bytes should remain intact when `d[1] & 0x0008` is set.

### 2.3 `RFTESTCNTL` (`0x600310d0`) Extended TX Lengths & `INFINITETX` (UPDATED 2026-12-23 — Silicon Verified!)

Live ESP32-C3 rev v0.4 testing (`RFTESTCNTL` readback mask `0x8b00f9ff`) **corrected** the earlier static assumption that `FORMAT=28` is strictly capped at 255 B:
- `RFTESTCNTL` implements **all** CEVA test-mode fields: `TXLENGTH[8:0]`, `TXPKTCNTEN[11]`, `TXPLDSRC[12]`, `PRBSTYPE[13]`, `TXLENGTHSRC[14]`, `INFINITETX[15]`, `RXPKTCNTEN[27]`, and `INFINITERX[31]` (plus unknown RW bits `[25:24]`).
- **9-bit `TXLENGTH` (`TXLENGTHSRC=1`, `INFINITETX=0`) CONFIRMED:** `RW_TX_ON` matched `(11 + len) * 4 + 100` µs on 2M PHY to the microsecond (`0 -> 144 µs`, `200 -> 945 µs`, `400 -> 1,744 µs` from a 1652 B ADV TX EM buffer, `511 -> 2,188 µs`). This alone supports up to **`511 B` (~63 B 802.15.4 PSDU)** in a single `FORMAT=28` TX packet.
- **Uninterrupted `INFINITETX` (`bit 15 = 1`) CONFIRMED:** Single gapless `RW_TX_ON` pulse of **`4,186 µs`** (5 ms abort) and **`9,186 µs`** (10 ms abort) with both `TXPLDSRC=0` (EM buffer) and `TXPLDSRC=1` (PRBS9). Dynamic EM ping-pong re-fetch (Task 2C) remains **UNKNOWN** pending a second ESP32-C3 / SDR capture.
- **RX ceiling unchanged (CONFIRMED):** `CS+40` (`RXMAXBUF`) is capped at `255`, `RXPH[15:8]` is 8-bit, and `EM DATA RX BUFFER` holds `267 B` usable (`272 B` block minus 5 B prefix).

### 2.4 SFD Access-Address Alignment Trick for Standard 802.15.4 RX (CONFIRMED Mathematically)

Because RW-BLE RX always parses the 2 bytes immediately following the matched 32-bit Access Address as `(hdr0, BLE_length)`, matching at the *end* of the 802.15.4 SFD (`0xA7`) causes random PHR chips to be interpreted as `BLE_length`, truncating packets. Aligning the AA **6 bytes before the end of SFD** (overlapping `sym0` + `sym7`/`symA`) locks `BLE_length` onto deterministic SFD chips near 255 bytes with zero sender changes:

| Chip→GFSK Bit Mapping | Offset `i` in `2×sym0 + sym7 + symA` | `CS+12..14` AA | `hdr0` | Fixed `BLE_len` | Remaining SFD | Usable 802.15.4 Bytes |
|---|---:|---:|---:|---:|---:|---|
| Direct chip (LSB-first) | `53` | `0x2561CBA2` | `0xBA` | `245 B` | `27` chips | ~30 B (PHR+PSDU) / 29 B PSDU |
| **MSK O-QPSK→GFSK `+df`** | `72` | `0x9B464C50` | `0x03` | `247 B` | `7` chips | **~30 B (PHR+PSDU) / 29 B PSDU** |
| **MSK O-QPSK→GFSK `-df`** | `64` | `0xB9B3AF70` | `0x64` | `252 B` | `15` chips | **~31 B (PHR+PSDU) / 30 B PSDU** |

*(Computed from IEEE 802.15.4-2015 Table 12-1: `sym0 = 11011001110000110101001000101110`, `sym7 = 10011100001101010010001011101101`, `symA = 01111011100011001001011000000111`.)*

---

## 3. RSSI & TX Power Encoding

### 3.1 RSSI (CONFIRMED)

- **`r_lld_con_rssi_get`** (`0x400010f8 -> 0x4001ce72`): enters OS critical section, reads signed byte `lld_con_env[link_id] + 149` (`lb a0, 149(a5)` at `0x4001ce9a`).
- **`r_lld_con_rx_channel_assess`** (`0x40019d70`, `0x40019dbc..0x40019dd4`): reads `RXDESC[cursor] + 6` (`d[3]`), passes `d[3] & 0x00FF` to `rwip_rf+32` (`0x3fcdfbe8`), stores result at `env+149`, and extracts 6-bit channel from `d[3] >> 8 & 0x3F`.
- **`r_rf_rssi_convert`** (`0x40001418 -> 0x4002e026..0x4002e02a`): `slli a0, a0, 24; srai a0, a0, 24; ret`. Thus `RXDESC+6[7:0]` is directly **signed 8-bit dBm (`int8_t`)** with no scaling — ready for 802.15.4 ED / synthetic LQI.

### 3.2 TX Power (CONFIRMED)

- **`r_lld_con_set_tx_power`** (`0x4000111c -> 0x4001910a`) and **`r_lld_test_set_tx_power`** (`0x4000132c -> 0x40029bd2`) have identical implementations: call `rwip_rf+28` (`0x3fcdfbe4` → `r_bt_rtp_get_txpwr_idx_by_act` / `rf_txpwr.o:_hack`) and write the returned 8-bit index into **`CS[act_id] + 24` (`TXRXCNTL`) `[7:0]`**, preserving `[15:8]`.
- **ROM fallback table `RF_TX_PW_CONV_TBL`** (`0x3ff1f790`, read by `r_rf_txpwr_cs_get` `0x4002e02c` / `r_rf_txpwr_dbm_get` `0x4002e076`): 9 bytes `f4 f7 fa fd 00 03 06 09 0c` → `[-12, -9, -6, -3, 0, +3, +6, +9, +12]` dBm.
- **Runtime override** (`rf_espressif.o:r_rf_txpwr_{cs,dbm}_get_hack`, `libbtbb.a:bt_bb_v2.o:bt_bb_get_tx_pwr_table`, `rf_txpwr.o:bt_controller_txpwr_index_2_level`): 16-entry extended table (`idx = 0..15`, `-24..+21` dBm nominal 3 dB steps clamped via `g_phyFuns+40` to `[-24..+20]` dBm), versus 8 legacy levels (`0..7`).

---

## 4. Stretch Check: Even/Odd 802.15.4 Channels & Instantaneous RSSI (CCA)

### 4.1 Even 802.15.4 Channels (12..26) — Exact Alignment (CONFIRMED)

| 802.15.4 Ch | Freq (MHz) | Linear BLE `k` | `CS+22[5:0]` (`freq2chnl(k)`) |
|---:|---:|---:|---:|
| `12` | `2410` | `4` | `3` (`0x03`) |
| `14` | `2420` | `9` | `8` (`0x08`) |
| `16` | `2430` | `14` | `12` (`0x0C`) |
| `18` | `2440` | `19` | `17` (`0x11`) |
| **`20`** | **`2450`** | **`24`** | **`22` (`0x16`)** |
| `22` | `2460` | `29` | `27` (`0x1B`) |
| `24` | `2470` | `34` | `32` (`0x20`) |
| `26` | `2480` | `39` | `39` (`0x27`) |

All 8 even channels align exactly to the BLE 2 MHz grid with zero PHY modifications.

### 4.2 Odd 802.15.4 Channels (11..25, +1 MHz Offset) — **CONFIRMED GO (`2026-12-29`)**

- **`r_rf_em_init` (`0x4002dfc4`) + `libphy.a:get_rf_freq_init` (`CONFIRMED` on ESP32-C3 v0.4):**
  - `libphy.a:get_rf_freq_init` pre-calibrates and writes all **85 × 1 MHz** channels (`2400..2484 MHz`) into hardware RFPLL frequency RAM (`wr_rf_freq_mem`, `0x6000e0c4`/`0x6000e148`).
  - `r_rf_em_init` populates the 40-byte frequency table at **`EM[0x0100..0x0127]`** (`0, 2, 4, ..., 78` = 1 MHz offsets above `2402 MHz`), indexed by linear RF channel `k = 0..39` (NOT logical `CS+22[5:0]`; verified via `IDX_CHK` `CS+22=37`: editing `ft[37]=1` left LO at `2404000 kHz`, whereas editing `ft[0]` stepped LO cleanly).
  - **Live C3 v0.4 synthesizer receipts (`c3_i154_odd_probe`, ELF `c228717a7`, reading analog blocks `0x62.1` + `0x63.3/.4/.5` via `0x6000e004`):**
    - **`FORMAT=29` RX (`+2.0 MHz` high-side Low-IF):** `em_ft[0] = 0 -> 2404000 kHz`, `1 -> 2405000 kHz`, `3 -> 2407000 kHz` (`ch 11 = 2405 MHz`), `13 -> 2417000 kHz` (`ch 13`), `23 -> 2427000 kHz` (`ch 15`), `33 -> 2437000 kHz` (`ch 17`), `43 -> 2447000 kHz` (`ch 19`), `53 -> 2457000 kHz` (`ch 21`), `63 -> 2467000 kHz` (`ch 23`), `73 -> 2477000 kHz` (`ch 25`), `78 -> 2482000 kHz` — exact `1000 kHz` steps with factory-calibrated VCO coarse code `r62.1` (`0xdf..0xa7`).
    - **`FORMAT=2` TX (`0 MHz` zero-IF):** `em_ft[24] = 0 -> 2402000 kHz`, `1 -> 2403000 kHz`, `3 -> 2405000 kHz` (`ch 11`), `23 -> 2425000 kHz` (`ch 15`), `48 -> 2450000 kHz` (`ch 20`), `49 -> 2451000 kHz`, `53 -> 2455000 kHz` (`ch 21`), `73 -> 2475000 kHz` (`ch 25`), `78 -> 2480000 kHz` — exact `1000 kHz` steps with factory `r62.1` (`0xe0..0xa8`).
  - **Live third-party OTA receipt (`c3_z2m_ch11_sniff`, Zigbee2MQTT network on IEEE 802.15.4 ch 11 = `2405 MHz`, `em_ft[1] = 3`):**
    - `POS_DF` (`AA=0x9B464C50`, 12 s): `raw=8, ok=0, crc_err=8`.
    - **`NEG_DF` (`AA=0xB9B3AF70`, 12 s):** `raw=120`, **`ok=2` CRC-16 valid IEEE 802.15.4 Imm-ACKs** (`len=5 type=ACK fcf=0200 seq=48 rssi=-72 lqi=97 hex=020030` and `seq=55 rssi=-71 lqi=102 hex=020037`; remaining `118` raw hits are primarily `>30 B` Zigbee NWK/APS frames truncated past RW-BLE's 255 B cap).
    - **Polarity locked:** Standard IEEE 802.15.4 half-sine O-QPSK maps to **`C3_I154_POLARITY_NEG_DF`** (`AA = 0xB9B3AF70`, `d_k = -(-1)^k · c_k · c_{k-1}`), now the default in `c3_i154_mac_init()`.
  - **BLE coexistence hygiene:** `c3_i154_radio.c` patches the single byte `EM[0x0100 + linear_k] = 3 + 5*(ch - 11)` on odd-channel event start (using non-advertising slots `linear_k ∈ {1, 6, 11, 16, 21, 26, 31, 36}`) and restores `2 * linear_k` unconditionally in `i154_hygiene_clear_hw()` on event end, cancel, abort, and disable — zero analog-I2C pokes and zero global RFPLL shift required.

### 4.3 Instantaneous Packet-Less RSSI (CCA)

- `libbtbb.a:bt_bb_v2.o:bt_bb_tx_cca_set` and `lld_cca.o:r_lld_cca_set_thresh` configure BT-BB CCA registers `0x600110b8` (`[31]` enable, `[8:1]` threshold, `[0]` latch) and `0x600110bc` (`[30]`) — **CONFIRMED**.
- `rwble.o:r_ble_sw_cca_check_isr` (`0x40000b3c -> 0x4002e620`) reads **`0x60031360`**: `[19:12]` = 8-bit RSSI (`p_lld_env+260`), `[10:4]` = 7-bit channel (`p_lld_env+261`), `[29]` = status/valid flag, forwarded to `r_lld_sw_cca_isr` (`0x40021b58`) and `r_lld_process_cca_data` (`0x40021a6c`) — **CONFIRMED**.
- **Verdict:** Hardware RSSI sampling register **CONFIRMED** and **LIKELY** reusable for 802.15.4 ED/CCA; trigger/enable lifecycle (`rom_phy_enable_cca`, `r_lld_cca_alloc`) remains **UNKNOWN**.

---

## 5. Go / No-Go Verdict & Minimum Silicon Proof-of-Concept (Ch 20 / 2450 MHz)

> **2026-12-24 Two-Board Silicon Update (ESP32-C3 v0.4 -> ESP32-C3 v0.4):**
> - **`FORMAT=28` (`TXTEST`) arbitrary payload TX is NO-GO:** Over-the-air capture proved `FORMAT=28` always emits hardware-generated DTM patterns selected by `TXDESC+2[3:0]` (`0=PRBS9, 1=0x0F, 2=0x55, 4=0xFF, 8/15=0xAA`) and **never** reads `EM[TXDATAPTR]`, even with `act_id=0`, `TXPLDSRC=0`, or `TXLENGTHSRC=1`.
> - **`FORMAT=2` (`CONN MASTER`) arbitrary unwhitened 2M TX is CONFIRMED GO (≤ 255 B = 25 B PSDU):** Transmitted exact EM payloads (`32 B` and `248 B`, `CRC OK`), auto-terminated in `375–406 µs` (`32 B`) / `1238 µs` (`248 B`) without `RFTEST_ABORT`, and passed `hdr0` bits `[5:4]` and `[1:0]` (`0x3D -> 0x31`, clearing `[3:2]`).
> - **`FORMAT=29` `CRC_ERR` EM payload retention is CONFIRMED:** With `INFINITERX=0` (`0x08000000`), `CRCInit=0x123456` captured `34–40` ambient `len > 0` packets per 500 ms (`d1=0x0048`, `d9 != 0`) with byte-for-byte intact BLE ADV payloads in `EM[d[9]]`.
> - **C3-to-C3 Mode A 802.15.4 OTA (`FORMAT=2 -> FORMAT=29`, ch 20 / `CS+22=22`) CONFIRMED:** `11/12` frames decoded cleanly (`crc_err=0, drop=0`, `-88..-90 dBm`) across `5 B`, `18 B`, `20 B`, and `25 B` PSDU.

| Capability | Verdict | Ceiling / Constraint | Primary Primitive |
|---|---|---|---|
| Arbitrary-payload unwhitened 2M **TX** | **CONFIRMED GO** (via **`FORMAT=2`**, ≤ `255 B`) / **NO-GO** via `FORMAT=28` | `25 B` max 802.15.4 PSDU (`248 B` encoded); `FORMAT=28` ignores `EM[TXDATAPTR]` on C3 v0.4 | **`CS.FORMAT = 2`**, `CS+4 = 0x0005`, `CS+22[5:0] = 22`, `CS+26 = 0x0010`, `RWBLECNTL[14] = 1`, `RFTESTCNTL = 0` |
| Continuous single-channel 2M **RX** surviving CRC errors | **CONFIRMED GO** (short frames) / **NO-GO** (127 B MTU) | ≤ **29–30 B PSDU** via SFD AA-alignment trick (`BLE_len = 247` or `252 B`). Must use **`INFINITERX=0` (`0x08000000`)** so capture continues past 1 descriptor. | `FORMAT = 29`, `CS+4 = 0x1004`, `CS+22[5:0] = 22`, `CS+40 = 255`, `RFTESTCNTL = 0x08000000` (`RXPKTCNTEN=1, INFINITERX=0`), `RWBLECNTL[14] = 1` |
| Even channels (`12..26`) | **GO** | Exact 2 MHz grid match (`CS+22[5:0] = 3, 8, 12, 17, 22, 27, 32, 39`) | Standard `CS+22[5:0]` |
| Odd channels (`11..25`) | **CONFIRMED GO (`2026-12-29`)** | Exact 1 MHz HW RFPLL freq-RAM lookup (`EM[0x0100 + linear_k] = 3 + 5*(ch - 11)`), restored to `2 * linear_k` on event end; live OTA verified on Zigbee2MQTT ch 11 (`2405 MHz`) | `EM[0x0100 + linear_k]` (`C3_I154_POLARITY_NEG_DF` confirmed for standard 802.15.4) |
| Packet-less CCA / ED | **LIKELY** | Trigger sequence unverified | `0x600110b8` / `0x60031360` |

### Minimum Concrete Next Step — 4-Step Silicon PoC (C3 v0.4, Ch 20 / 2450 MHz / `CS+22[5:0] = 22`)

1. **Step 1 — `FORMAT=28` TX sanity & single-shot termination:** Configure `CS.FORMAT = 28`, `CS+4 = 0x1001`, `CS+22[5:0] = 22`, `RWBLECNTL[14] = 1`, `RFTESTCNTL = 0` (`INFINITETX = 0`, `TXPLDSRC = 0`), and `TXDESC+4` pointing to a known EM test pattern. Confirm 1 packet TX, `TXDONE`, and whether `ENDEVTINT` fires automatically or requires `gptimer` `RFTEST_ABORT`.
2. **Step 2 — `FORMAT=29` CRC-error payload retention:** Reuse `c3_rx_record_re_dtm_plan()` + `c3_rt_sched` on C3 RX (`CS+22[5:0] = 22`, `RWBLECNTL[14] = 1`), transmit a packet with mismatched CRCInit, temporarily remove `c3_dtm_probe.c`'s `error_flags_raw == 0u` copy gate in a bench-only build, and verify `d[1] & 0x0008 != 0`, `d[9] != 0`, exact payload bytes in `EM[d[9]]`, and signed `int8_t` RSSI in `d[3][7:0]`.
3. **Step 3 — Real 802.15.4 TX → C3 RX (MSK polarity & CER):** Transmit a real IEEE 802.15.4 frame on ch 20 (2450 MHz) from a reference radio (ESP32-C6 / H2 / nRF52840 / Zigbee dongle) and test C3 RX with both MSK candidate AAs (`0x9B464C50` for `+df` and `0xB9B3AF70` for `-df`) to lock down GFSK frequency-sign polarity and measure chip error rate (CER).
4. **Step 4 — C3 TX → real 802.15.4 RX:** Encode a 5-byte 802.15.4 ACK or 20-byte beacon using the verified MSK polarity inside the 255-byte `FORMAT=28` EM payload (`CS+22[5:0] = 22`, 2450 MHz) and confirm the external 802.15.4 receiver locks SFD and passes IEEE 802.15.4 CRC-16.
