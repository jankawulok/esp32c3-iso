# Static RE: `lld_test` TX & `lld_per_adv` `AUX_SYNC_IND` ACAD Layout

> **Purpose:** Complete static reverse-engineering findings for building an ESP32-C3 BIS Broadcaster (Auracast Sender) — covering raw baseband TX via `lld_test` (`CS.FORMAT = 28`) and periodic advertising `AUX_SYNC_IND` extended-header / ACAD construction (`lld_per_adv`) for live `BIGInfo` injection.
>
> Companion architecture, EMI, MMIO, and descriptor reference: [c3_ble_controller_handbook.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/c3_ble_controller_handbook.md). CEVA RW-BLE cross-reference guideline & applied audit: [ceva_rwble_reference_guideline.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_reference_guideline.md) and [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md).
>
> **Pinned to:** ESP-IDF v6.1 (`fff9895c82d744c7237be8847347bdd1b07c6643`), ESP32-C3 ECO3 rev 0.3+/0.4, `esp32c3_rev3_rom.elf` (SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`), `libbtdm_app.a` (SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`). Read-only static analysis; no runtime firmware changes or RF TX tests performed in this pass.

---

## 1. `lld_test` TX Path Static RE

### 1.1 Runtime Function-Table Wiring (CONFIRMED)

`ble_dtm_funcs_reset` (`arch_main.o`) overrides only two DTM slots; the remaining `lld_test` functions execute directly from ROM:

| IP Slot | Active Implementation | Location |
|---|---|---|
| `IP+0x218` (`536`) | `r_lld_test_start` | ROM `0x4002a0ec..0x4002a886` |
| `IP+0x21c` (`540`) | `r_lld_test_stop_hack` | `libbtdm_app.a(lld_test.o)` |
| `IP+0x208` (`520`) | `r_lld_test_frm_isr_hack` | `libbtdm_app.a(lld_test.o)` `.iram1.1` |
| `IP+0x204` (`516`) | `r_lld_test_frm_cbk` | ROM `0x4002a090..0x4002a0ea` |
| `IP+0x1fc` (`508`) | `r_lld_test_evt_start_cbk` | ROM `0x40029ccc..0x40029e64` |
| `IP+0x1f8` (`504`) | `r_lld_test_evt_canceled_cbk` | ROM `0x40029e66..0x40029f14` |
| `IP+0x1f4` (`500`) | `r_lld_test_cleanup` | ROM `0x40029c48..0x40029c9c` |
| `IP+0x214` (`532`) | `r_lld_test_set_tx_power` | ROM `0x40029bd2..0x40029c46` |
| `IP+0x200` (`512`) | `r_lld_test_freq2chnl` | ROM `0x40029c9e..0x40029cca` |

### 1.2 `lld_test_env` Layout (44 Bytes, CONFIRMED)

Allocated via `MOD+0x120` (`r_ke_malloc(44, 0)`) and stored at `0x3fcdffa4`.

| Offset | Type | Field | Notes |
|---|---|---|---|
| `+0..+35` | `struct sch_arb_elt_tag` | Arbiter node | `+4` time (`hs`), `+8` hus (`0`), `+16` duration (`0x9c4` = 2500 HUS), `+20` prio/mode (`0x6000 \| rwip_priority[13]`), `+22` `current_prio` (`rwip_priority[12]`), `+24` `evt_start_cbk`, `+32` `evt_canceled_cbk` |
| `+36` | `uint16_t` | `em_buf` | EM byte offset returned by `r_ble_util_buf_acl_tx_alloc(255)` (TX mode only) |
| `+38` | `uint8_t` | `type` | `0` = RX, `1` = TX |
| `+39` | `uint8_t` | `channel` | RF channel index (`0..39`, passed to `r_lld_test_freq2chnl`) |
| `+40` | `uint8_t` | `data_len` | TX payload length (`params[2]`, up to 255) |
| `+41` | `uint8_t` | `payload_type` | TX payload pattern (`params[3]`, `0..7`) |
| `+42` | `uint8_t` | `state` | `0` = WAIT, `1` = ACTIVE, `2` = STOPPING |

### 1.3 `r_lld_test_start` TX Branch Trace (`0x4002a43e..0x4002a848`, CONFIRMED)

1. **Allocate TX payload buffer (`0x4002a444..0x4002a47c`):**
   - Calls `IP+0xc4` (`r_ble_util_buf_acl_tx_alloc(255)`). Returns `7` (Memory Capacity Exceeded) on failure.
   - Stores EM offset in `env+36` and `TXDESC[0]+4` (`0x1400 + 4`, `TXDATAPTR`).
2. **Enter test mode MMIO (`0x4002a480..0x4002a4ae`):**
   - `0x60031000` (`RWBLECNTL`): sets bit 14 (`0x4000`, `WHIT_DSB = 1` — disables whitening).
   - `0x600310d0` (`RFTESTCNTL`): clears bit 11, sets bit 11 (`0x0800`, **`TXPKTCNTEN = 1`** — enables TX packet counter in `CS+68`; **corrected by live C3 v0.4 silicon test on 2026-12-23, NOT `INFINITETX`**).
   - **Silicon-confirmed `RFTESTCNTL` (`0x600310d0`) register map (ESP32-C3 ECO3 v0.4, readback mask `0x8b00f9ff`):**
     - `[8:0]` `TXLENGTH` (RW, **CONFIRMED**): 9-bit TX payload length (`0..511 B`) when `TXLENGTHSRC = 1` (`RW_TX_ON` measured exact `(11 + len) * 4 + 100` µs on 2M PHY: `0 -> 144 µs`, `200 -> 945 µs`, `400 -> 1,744 µs`, `511 -> 2,188 µs`).
     - `[11]` `TXPKTCNTEN` (RW, **CONFIRMED**): enables `CS[0]+68` TX counter (`cs68=7` vs `0` in 5 ms).
     - `[12]` `TXPLDSRC` (RW, **CONFIRMED**): `0` = EM buffer (`TXDATAPTR`), `1` = HW PRBS.
     - `[13]` `PRBSTYPE` (RW, **CONFIRMED**): `0` = PRBS9, `1` = PRBS15.
     - `[14]` `TXLENGTHSRC` (RW, **CONFIRMED**): `0` = 8-bit `TXDESC` length, `1` = 9-bit `RFTESTCNTL.TXLENGTH`. *(Silicon-confirmed `625 µs` slot-overrun cutoff on 2M PHY: `TXLENGTH <= 115` (`<=604 µs`) repeats every `625 µs` with `cs68=7`/`d4=7`; `TXLENGTH >= 118` (`>=616 µs`) emits 1 packet with `cs68=1`/`d4=1`. `ENDEVTINT` still requires `RFTEST_ABORT`.)*
     - `[15]` `INFINITETX` (RW, **CONFIRMED**): `1` = uninterrupted continuous TX burst (`RW_TX_ON` HIGH `4,186 µs` in 5 ms window and `9,186 µs` in 10 ms window with zero gaps, works with `TXPLDSRC=0/1` and `TXLENGTHSRC=0/1`).
     - `[25:24]` `PERCOUNT_MODE[1:0]` (RW, **CONFIRMED** on C3 v0.4 `2026-12-23`): `0` = good packets, `1` = AA/sync misses (`~6,870/s`), `2` = CRC errors, `3` = combined RX errors (`0x600310d4`/`0x600310d8` also confirmed live mirroring `CS+68`/`CS+74`).
     - `[27]` `RXPKTCNTEN` (RW, **CONFIRMED**): enables `CS[0]+74` RX counter (`rxint=16/cs74=16` vs `rxint=16/cs74=0`).
     - `[31]` `INFINITERX` (RW, **CONFIRMED**): changes `FORMAT=29` RX termination to single continuous capture (`rxint=1/rxdesc=1` over 200 ms vs `rxint=16/rxdesc=16` when `0`).
3. **Zero TX counters (`0x4002a4b2..0x4002a4dc`):**
   - Zeroes `CS[0]+68`, `CS[0]+70`, `CS[0]+72`.
4. **Payload source selection (`0x4002a4e0..0x4002a728`):**
   - Tests `(1 << payload_type)`:
     - Mask `0x09` (`payload_type ∈ {0, 3}` — PRBS9 / PRBS15): sets `0x600310d0` bit 12 (`TXPLDSRC = 1`, hardware PRBS generator) and bit 13 (`PRBSTYPE = payload_type & 1`).
     - Mask `0xF6` (`payload_type ∈ {1, 2, 4, 5, 6, 7}` — fixed byte patterns via jump table `0x3ff19d6c`: `0xAA`, `0xFF`, `0x0F`, `0x55`, `0xF0`, `0x00`): fills stack buffer, `memcpy`s `data_len` bytes to `mapper(env+36)`, and **clears** `0x600310d0` bit 12 (`TXPLDSRC = 0` — **hardware transmits payload bytes directly from `TXDATAPTR` in EM**).
5. **TX Descriptor `TXDESC[0]` (`0x1400`, `0x4002a520..0x4002a59c`):**
   - `TXDESC[0]+2` (`TXPHCE`): `(data_len << 8) | (payload_type & 0x0F)` (asserts `payload_type < 16`).
   - `TXDESC[0]+0` (`TXPTR`): clears bit 15 (`&= 0x7fff`, `TXDONE = 0`).
6. **Control Structure `CS[0]` (`0x0400`, `0x4002a5a0..0x4002a6b8` & `0x4002a35a..0x4002a43c`):**
   - `CS[0]+28` (`ACLTXDESCPTR`) = `0x1400`.
   - `CS[0]+0` (`CNTL`) = `28 | (ant_tx << 7) | (ant_rx << 6)` (`FORMAT = 28` = `TXTEST`).
   - `CS[0]+4` (`PHY`) = `0x1000 | (params[4] - 1)` (`0x4002a430..0x4002a43a`, `0x4002a7a8..0x4002a800`: `tx_phy` in bits `[1:0]` = `0`=1M, `1`=2M, `2`=S8, `3`=S2; `rx_phy` bits `[3:2]` = `0`).
   - `CS[0]+12/+14` (`SYNCWL`/`SYNCWH`) = `0x4129` / `0x7176` (DTM AA `0x71764129`).
   - `CS[0]+16/+18` (`CRCINIT0`/`CRCINIT1`) = `0x5555` / `0x0055` (DTM CRCInit `0x555555`).
   - `CS[0]+22` (`HOPCNTL` `[5:0]`) = `r_lld_test_freq2chnl(params[1])`.
   - `CS[0]+24` (`TXRXCNTL` `[7:0]`) = TX power index via `IP+0x214` (`r_lld_test_set_tx_power(0, 28)`).
   - `CS[0]+74/+76/+78` = `0`.
7. **Schedule (`0x4002a83a..0x4002a848`):**
   - `env+4 = r_lld_read_clock()`, calls `IP+0x6b0` (`r_sch_arb_insert(env)`), sets `env+42 = 0` (`WAIT`).

### 1.4 Stop & Cleanup Path (CONFIRMED)

- **`r_lld_test_stop_hack` (`lld_test.o`):**
  - Calls `rwip_rf+4` (`1`), clears `0x60031000` bit 14 (`WHIT_DSB`).
  - If `state == 1` (`ACTIVE`): sets `0x60031000 |= 0x04000000` (`RFTEST_ABORT`) and sets `state = 2` (`STOPPING`).
  - If `state == 0` (`WAIT`): removes from `sch_arb`, clears `0x600310d0 = 0`, posts `lld_test_end_ind` (`0x020a`), calls `r_lld_test_cleanup(0)`.
- **`r_lld_test_frm_isr_hack` (`lld_test.o`, `.iram1.1`):**
  - Unconditionally writes `0x600310d0 = 0` (`RFTESTCNTL = 0`).
  - When `state == 2` and `type == 1`: calls `sch_arb_remove(env, 1)`, reads TX packet count from **`CS[0]+68`**, posts `ke_msg` `0x020a` (4 B) with count at `+2`, calls `r_lld_test_cleanup(1)`.
- **`r_lld_test_cleanup(in_isr)` (`0x40029c48`):**
  - If `type == 1`: frees `env+36` via `IP+0xd0` (`r_ble_util_buf_acl_tx_free_in_isr`) when `in_isr != 0`, or `IP+0xcc` (`r_ble_util_buf_acl_tx_free`) when `in_isr == 0`.
  - Frees `env` via `MOD+0x110` (`r_ke_free`) and clears `lld_test_env = NULL`.

### 1.5 BIS Data PDU TX Design Comparison

For transmitting **unframed/framed BIS Data PDUs** (`PDU Header = [LLID(2) | CSSN(3) | CSTF(1) | RFU(2)] + [Length(8)]`, arbitrary BIS AA, arbitrary BIS CRCInit, 2M PHY, CSA#2 channel):

| Aspect | Candidate A: `CS.FORMAT = 28` (`TXTEST`) | Candidate B: `CS.FORMAT = 2` (`MASTER_CONNECT`) |
|---|---|---|
| Radio direction | **TX-only** — no RX window, no 150 µs `T_IFS` dead time | TX followed by short RX window (`CS+26 = 0x0010`) — **auto-terminates cleanly without `RFTEST_ABORT`** (`375–406 µs` for 32 B, `1238 µs` for 248 B on 2M PHY) |
| Payload source | **DEFINITIVELY NO-GO on C3 v0.4 (`2026-12-24`):** `act_id=0` full `TXDESC+2[3:0]` sweep `0x00..0x0F` (`TXPLDSRC=0`, `WHIT_DSB=1`, TX `30a1500d...` -> RX `50c1921b...`) confirmed **16/16 nibbles emit hardware DTM patterns** (`0x00=PRBS9`, `0x01=0x0F`, `0x02=0x55`, `0x03=PRBS15`, `0x04=0xFF`, `0x05=0x00`, `0x06=0xF0`, `0x07..0x0F=0xAA`), **never** `EM[TXDATAPTR]` (`0xDEADBEEF...`) | **CONFIRMED** arbitrary EM payload TX at `TXDATAPTR` (byte-for-byte exact, CRC24 OK at 32 B and 248 B; `RFTESTCNTL[14]`/`[15]` also work on `FORMAT=2` with dynamic EM re-fetch wrapping at `td_len <= 255 B`) |
| Header byte 0 (`CSSN`/`CSTF`/`LLID`) | DTM pattern selector (`TXDESC+2[3:0]`), not arbitrary payload header | **CONFIRMED (`2026-12-24`):** `0x02 -> 0x02`, `0x21 -> 0x21`, `0x3D -> 0x31` — HW clears bits `[3:2]` (`SN`/`NESN`) and passes bits `[5:4]` and `[1:0]` verbatim |
| Whitening | Controlled by `RWBLECNTL[14]` (`WHIT_DSB`) | **CONFIRMED** controllable via `RWBLECNTL[14]` (`WHIT_DSB = 0` or `1`) |
| Arbitrary AA / CRCInit / 2M / channel | `CS+12/+14`, `CS+16/+18`, `CS+4`, `CS+22[5:0]` | Same (`cs[2]=0x0005` for 2M TX+RX) |
| Activity slot isolation | Verified on `act_id = 7` | **CONFIRMED** working on `act_id = 7` alongside `c3_rt_sched` |
| Overall fit | **NO-GO for arbitrary BIS payload TX** (update `c3_bis_tx_driver.c` to `FORMAT=2`) | **Primary verified arbitrary-payload TX primitive** (note `[3:2]` `CSSN` mask — `LLID`, `CSTF`, and `CSSN[2]`/`bit 4` pass verbatim) |

---

## 2. `lld_per_adv` & `AUX_SYNC_IND` ACAD Static RE

### 2.1 Runtime Function-Table Wiring (CONFIRMED)

`ble_ext_adv_funcs_reset` (`arch_main.o`) overrides:
- `IP+0x230` (`560`) ← `r_lld_ch_idx_get_hack`
- `IP+0x2d8` (`728`) ← `r_lld_per_adv_data_update_hack`
- `IP+0x2f0` (`752`) ← `r_lld_per_adv_frm_isr_hack`
- `IP+0x300` (`768`) ← `r_lld_per_adv_sched_hack`

Critically, **`IP+0x798` (`r_lld_per_adv_evt_start_chm_upd`, ROM body `0x40022a24`, `r_ip_funcs_ro` trampoline `0x40001b7c`) is NOT overridden** and is invoked on every periodic event start from `r_lld_per_adv_evt_start_cbk` (`0x40022d88`) **immediately before** `r_sch_prog_push` (`0x40022eda`). Note: `IP+0x844/0x848/0x84c` (`r_lld_per_adv_*_hook`) are unused 2-instruction stubs (`li a0,0; ret`) in this image. The pinned `r_ip_funcs_ro` callback slots for `lld_per_adv` are `0x2e0` = `0x400011d0` (`evt_canceled_cbk`), `0x2e4` = `0x400011d4` (`evt_start_cbk`), and `0x2ec` = `0x400011dc` (`frm_cbk`).

### 2.2 `lld_per_adv_env` Layout (96 Bytes, CONFIRMED)

Allocated via `r_ke_malloc(96, 0)` in `r_lld_per_adv_start` (`0x400234ee`), stored in `lld_per_adv_env[act_id]` (`0x3fcdfc6c`).

| Offset | Type | Field | Verified Provenance |
|---|---|---|---|
| `+0..+35` | `struct sch_arb_elt_tag` | Arbiter node | `+4` `pa_tx_hs` (next anchor in HS), `+8` hus (`0`), `+16` `duration_min` (HUS), `+20` prio/mode (`0x2000 \| rwip_priority[19]`), `+22` `current_prio` (`rwip_priority[18]`), `+24` `evt_start_cbk`, `+32` `evt_canceled_cbk` |
| `+36` | `uint16_t` | `new_data_len` | Pending data update length (`r_lld_per_adv_data_update`, `0x40023eb6`) |
| `+38` | `uint16_t` | `new_data_buf` | Pending data update EM offset (`0x40023eb2`) |
| `+40..+43` | `uint8_t[4]` | `aa[4]` | Access Address generated by `r_lld_aa_gen` (`0x40023a64`) |
| `+44..+46` | `uint8_t[3]` | `crc_init[3]` | CRCInit from `r_osi_funcs_p+136` random (`0x40023a76..0x40023a94`) |
| `+47..+51` | `uint8_t[5]` | `chm[5]` | Active channel map |
| `+52..+56` | `uint8_t[5]` | `new_chm[5]` | Pending channel map (`r_lld_per_adv_ch_map_update`, `0x40023ffc`) |
| `+58` | `uint16_t` | `chm_instant` | Channel map update instant (`paEventCounter + 10`, `0x40022aa0..0x40022ab2`) |
| `+60` | `uint8_t` | `chm_upd_req` | Pending channel map update request flag |
| `+61` | `uint8_t` | `chm_upd_ind` | Active Channel Map Update ACAD flag (transmitted until `paEventCounter == chm_instant`) |
| `+64` | `uint32_t` | `intv` | Periodic interval in half-slots (`params.intv << 2`, `0x4002355a`) |
| `+68` | `uint32_t` | `total_dur_us` | Total chain duration in µs (`r_lld_per_adv_chain_construct`) |
| `+72` | `uint16_t` | `properties` | `params[2]` (bit 6 = include TxPower in extended header) |
| `+74` | `uint16_t` | `aux_offset` | Computed `AuxPtr` offset (in 30 µs units) |
| `+76` | `uint16_t` | `evt_cnt` | `paEventCounter` (written to `CS+80` on every event start) |
| `+78` | `uint16_t` | `data_len` | Active periodic AdvData length |
| `+80` | `uint16_t` | `data_buf` | Active periodic AdvData EM offset |
| `+82` | `uint8_t` | `act_id` | Activity index (`0..9`) |
| `+83` | `uint8_t` | `state` | `0` = WAIT, `1` = ACTIVE, `2` = STOPPING |
| `+84` | `uint8_t` | `params_b10` | Raw `params[10]` (bit 0 also written to `CS+2` bit 7) |
| `+85` | `uint8_t` | `phy` | Periodic PHY (`params[12] - 1` unless `>2` and `p_lld_env[218] != 0`) |
| `+86` | `uint8_t` | `tx_power` | Signed TX power dBm (`params[11]`; `0x7F` = default) |
| `+87` | `uint8_t` | `aux_ch_idx` | Next `AUX_SYNC_IND` / chain channel index from `r_lld_ch_idx_get` |
| `+88` | `uint8_t` | `nb_pkt` | Number of packets in chain (1 = `AUX_SYNC_IND` only) |
| `+89` | `uint8_t` | `chm_acad_off` | Byte offset inside `ext_hdr_buf` where ChMap Update ACAD (`9` B) is staged (`0x4002231c`) |
| `+90` | `uint8_t` | `base_ext_hdr_len` | Extended header byte length *without* ChMap ACAD (`0x400225cc`) |
| `+91` | `uint8_t` | `first_pkt_data_len` | Periodic AdvData bytes placed in the first `AUX_SYNC_IND` PDU (`0x400225d0`) |

### 2.3 Key `lld_per_adv` Function Traces (CONFIRMED)

1. **`r_lld_per_adv_start(act_id, params)` (`0x400234ac..0x40023d70`):**
   - `params` input layout: `+0` u16 interval (1.25 ms), `+2` u16 properties, `+4` u16 data_len, `+6` u16 data_buf EM offset, `+8` u16 init_offset (shifted `<< 1` HS), `+10` u8 (`env+84`), `+11` s8 tx_power, `+12` u8 phy.
   - Builds `CS[act_id]`: `FORMAT = 6` (`+0`), `CS+2 = 0x0800 | ((params[10] & 1) << 7) | act_id`, `CS+4 = (phy << 4) | (phy << 2) | phy`, `CS+12..18 = AA/CRCInit`, `CS+22 = 0xC027`, `CS+32 = (total_dur_us / 625) + 1`, `CS+34..38 = chmap`, `CS+52 = 0x1400 + (act_id * 9) * 14`.
   - Programs COEX register `0x6003132c + 4 * act_id` using `r_bt_rf_coex_st_param_get(4)`.
   - Aligns initial anchor past `r_lld_read_clock() + rwip_prog_delay + 1` and retries `sch_arb_insert` up to 15 intervals.

2. **`r_lld_per_adv_chain_construct(act_id)` (`0x400226d0..0x4002296c`):**
   - **Extended header EM buffer:** `ext_hdr_em = 0x2000 + act_id * 75` (**75 B per activity**).
   - **TXDESC base index:** `desc_base = act_id * 9` (up to 9 chained PDUs per periodic event).
   - Links chain via `TXDESC+0[14:0]`, writes first descriptor EM offset into `CS+52`, writes `aux_ch_idx` into `CS+38[15:10]`, updates `CS+4[5:4] = phy`.
   - Computes arbiter occupancy: `env+16 = max(626, total_dur_us * 2 + sdk_cfg_priv_opts[0x32])` (in HUS).

3. **`r_lld_per_adv_ext_pkt_prepare(...)` (`0x400221fc..0x400226ce`):**
   - Clears `TXDESC+0` `TXDONE` bit.
   - If `properties & (1 << 6)` (TxPower enabled): sets `TXAEHEADER` bit 14 (`TXPOW`), writes 1-byte TX power (`env[86] + tx_path_comp/10`) into `ext_hdr_buf[ext_hdr_len++]`.
   - On the **first packet** (`desc_idx == act_id * 9`):
     - Saves `env[89] = ext_hdr_off` (byte offset right after TxPower / AuxPtr).
     - Pre-stages the **9-byte Channel Map Update Indication ACAD**:
       `[0x08, 0x28, new_chm[0..4], chm_instant_lo, chm_instant_hi]` (built from `0x2808` LE at `0x40022310..0x40022354`).
     - Saves `env[90] = base_ext_hdr_len` (without ACAD) and `env[91] = first_pkt_data_len`.
   - Writes `TXDESC+6` (`TXAEHEADER`), `TXDESC+8/+10` (`TXAUXPTR0/1`), `TXDESC+12` (`TXAEDATAPTR`), `TXDESC+2` (`TXPHADV = ((1 + TXAELENGTH + pkt_data_len) << 8) | 0x27`), `TXDESC+4` (`TXDATAPTR`).

4. **`r_lld_per_adv_evt_start_chm_upd(env)` (`0x40022a24..0x40022d38`):**
   - Runs **every periodic event** from `r_lld_per_adv_evt_start_cbk` (`0x40022d88`) right before `r_sch_prog_push` (`0x40022eda`).
   - On `env[60]` (`chm_upd_req != 0`): writes `chm_instant = env.evt_cnt + 10`, copies `new_chm[5]` and `chm_instant` into `ext_hdr_buf + env[89] + {2,7,8}`, sets `TXAELENGTH = (base_ext_hdr_len ? base_ext_hdr_len : 1) + 9`, updates `TXADVLEN = 1 + TXAELENGTH + env[91]`, sets `env[61] = 1`, clears `env[60] = 0`.
   - On `env[61]` and `evt_cnt == chm_instant`: copies `new_chm[5]` into `CS+34/+36/+38` and `env+47..51`, clears `env[61] = 0`, restores `TXAELENGTH = env[90]` and `TXADVLEN = 1 + env[90] + env[91]`.

5. **`r_lld_per_adv_frm_isr` (`0x40022f74`) & `r_lld_per_adv_sched_hack` (`lld_per_adv.o`):**
   - Clears `TXDONE` across all descriptors in the chain (`env[88]` packets), refreshes `aux_ch_idx` via `r_lld_ch_idx_get`, increments `paEventCounter`, updates arbiter priority, and calls `r_lld_per_adv_sched_hack` to skip past `r_lld_read_clock()` and re-insert into `sch_arb`.

---

## 3. Concrete BIGInfo ACAD Injection Blueprint

ESP32-C3 can reuse **stock NimBLE / ESP-IDF Extended + Periodic Advertising** (`ADV_EXT_IND` → `AUX_ADV_IND` with `SyncInfo` → `AUX_SYNC_IND` carrying Auracast BASE data) and add dynamic `BIGInfo` ACAD with a single narrow table hook:

1. **Hook point:** Wrap **`r_ip_funcs_p + 0x798`** (`r_lld_per_adv_evt_start_chm_upd`), verifying and saving the original `r_ip_funcs_ro` trampoline **`0x40001b7c`** (`__call_r_lld_per_adv_evt_start_chm_upd` → ROM body `0x40022a24`).
   - Call the stock ROM routine first so `chm_upd_req`/`chm_upd_ind` state stays coherent.
   - Read live `env->pa_tx_hs` (`env+4`, upcoming `AUX_SYNC_IND` half-slot anchor), `env->act_id` (`env+82`), `TXDESC[act_id * 9]` (`EM 0x1400 + act_id * 126`), and `ext_hdr_buf` (`EM 0x2000 + act_id * 75`).
2. **Stamp `BIGInfo` AD structure into `ext_hdr_buf`:**
   - **Important verified correction (`r_lld_per_adv_ext_pkt_prepare`, `0x4002227a..0x400225d0`):** `ext_hdr_buf` (`TXDESC+12`) does **NOT** store the 1-byte `Extended Header Flags` field — hardware synthesizes it from `TXDESC+6` (`TXAEHEADER[15:8]`) whenever `TXAELENGTH > 0`. Therefore, write `BIGInfo` AD bytes at **`ext_hdr_buf + env[89] + (chm_upd_ind ? 9 : 0)`** (`env[89] = 0` when `base_ext_hdr_len == 0`, `1` for `TxPower`-only, `3` for `AuxPtr`-only, `4` for `AuxPtr+TxPower`). Never write a dummy `ext_hdr_buf[0] = 0x00` and never index `ext_hdr_buf` by `TXAELENGTH`.
   - **Unencrypted (35 B):** `[0x22, 0x2C, <33-byte BIGInfo>]`
   - **Encrypted (59 B):** `[0x3A, 0x2C, <57-byte BIGInfo>]`
   - Compute live `BIG_Offset` / `BIG_Offset_Units` from `(next_big_anchor_hs - env->pa_tx_hs)` and stamp the matching `BIS_Payload_Count` (39-bit).
   - Update on-air lengths (counting the HW-synthesized flags byte when `base_ext_hdr_len == 0`):
     - `cur_ota_len = (base_ext_hdr_len == 0 ? 1 : base_ext_hdr_len) + (chm_upd_ind ? 9 : 0)`
     - `TXDESC+6[5:0]` (`TXAELENGTH = cur_ota_len + ad_len`)
     - `TXDESC+2[15:8]` (`TXADVLEN = 1 + TXAELENGTH + env[91]`)
3. **Byte-budget math (hard limits):**
   - `EM ADV EXT HDR TX BUFFER`: **75 B** per activity (`0x2000 + act_id * 75`).
   - `TXAEHEADER` `TXAELENGTH` bitfield (`TXDESC+6[5:0]`): **63 B max** (also the Bluetooth Core Spec extended header limit).
   - **Unencrypted BIGInfo (35 B):** `1 (ExtHdrFlags) + 1 (TxPower) + 9 (ChMap ACAD) + 35 (BIGInfo) = 46 B ≤ 63 B` — coexists with both `TxPower` and `ChMap` updates simultaneously.
   - **Encrypted BIGInfo (59 B):** `1 (ExtHdrFlags) + 1 (TxPower) + 59 (BIGInfo) = 61 B ≤ 63 B` (or `60 B` without `TxPower`). Cannot share the same `AUX_SYNC_IND` with a 9 B `ChMap` ACAD (`70 B > 63 B`); defer `BIGInfo` on those 10 transition events or keep `ChMap` updates out of the same packet.
4. **Air-time reservation adjustment:**
   - `lld_per_adv_chain_construct` computes `env+16` (`duration_min` in HUS) and `CS+32` (slots) **without** knowing about injected `BIGInfo` bytes.
   - Add the extra TX air-time when active:
     - **Unencrypted (+35 B):** `+140 µs` (`+280` HUS) on 2M PHY, `+280 µs` (`+560` HUS) on 1M PHY.
     - **Encrypted (+59 B):** `+236 µs` (`+472` HUS) on 2M PHY, `+472 µs` (`+944` HUS) on 1M PHY.

---

## 4. Consolidated Confidence Ledger & Minimal Silicon Bench Gate

| Item | Status | Evidence / Next Action |
|---|---|---|
| `r_lld_test_start` TX branch, `CS[0]`, `TXDESC[0]`, `RFTESTCNTL`, `WHIT_DSB` | **CONFIRMED** | ROM `0x4002a43e..0x4002a848` |
| `r_lld_test_stop_hack` / `frm_isr_hack` / `cleanup` | **CONFIRMED** | `lld_test.o` + ROM `0x40029c48` |
| `lld_per_adv_env` (96 B) & `EM 0x2000 + act_id * 75` | **CONFIRMED** | ROM `0x400221fc..0x40023d70` |
| `r_lld_per_adv_evt_start_chm_upd` (`IP+0x798`) unpatched & runs every event before `sch_prog_push` | **CONFIRMED** | `arch_main.o` + ROM `0x40022d88` |
| `TXAEHEADER` 63 B cap & `TXADVLEN` update contract | **CONFIRMED** | ROM `0x40022b0c..0x40022bb6` |
| `FORMAT = 28` single-packet termination via timed `RFTEST_ABORT` | **CONFIRMED** | On C3 v0.4 (`2026-12-24`), `c3_bis_tx_abort_budget_us(len, 1)` (`air_us + 45 µs`) emitted exactly 1 untruncated `RW_TX_ON` pulse for `len ∈ {0, 16, 60, 100, 120}` (`145/209/391/545/625 µs` vs `144/208/384/544/624 µs` expected), `CS[act_id]+68 == 1`, `RFTESTTXSTAT (0x600310d4) == 1`, `txdone == 0`, `txptr == 0x0000`, `fault == 0`. |
| `FORMAT = 28` header byte 0 bits `[7:4]` (`CSSN`/`CSTF`) unmodified on air | **LIKELY** (on-chip **CONFIRMED**, OTA pending) | `txphce` preserved `0x1005/0x1021/0x103d` on C3 v0.4 (`2026-12-24`, `cs68=1, d4=1, pw=209 µs`); OTA verification awaits a 2nd BLE 5.2+ receiver/sniffer. |
| `FORMAT = 28` whitening works with `WHIT_DSB = 0` and custom AA/CRCInit | **LIKELY** (on-chip **CONFIRMED**, OTA pending) | `rw_arm=0x0010070f`, `rw_aft=0x0010070f`, `cs68=1`, `d4=1`, `pw=209 µs` on C3 v0.4 (`2026-12-24`); OTA CRC24 lock verification awaits a 2nd BLE 5.2+ receiver/sniffer. |
| `FORMAT = 28` supports non-zero `act_id` + `TXDESC[act_id * 9]` | **CONFIRMED** | `10/10` single-shot TX on `act_id = 7` passed alongside live NimBLE ExtAdv + PerAdv (`act_id = 1`) on C3 v0.4 (`2026-12-24`), leaving `CS[0]`/`TXDESC[0]` untouched (`cs0_fmt=1030`, `cs0_cs68=1`, `td0_hdr=0x0727`) with `ends=21->42`, `adv=6->13`, `per_adv=6->11`, `fault=0`. |
| Live `AUX_SYNC_IND` with stamped `BIGInfo` ACAD accepted by BLE 5.2+ scanner | **LIKELY** (on-chip EM stamping **CONFIRMED**, OTA pending) | `IP+0x798` hook (`0x40001b7c`) stamped `24` consecutive events (`sk=0/0/0`, `td6=0x4025`, `td2=0x2e27`, `td12=0x204b`, idempotent `dur=928`, `cs32=2`), `c3_biginfo_decode()` returned `C3_BIGINFO_OK` (`pcnt=129..329`, `+10`/event), clean uninstall restored `0x40001b7c`, `fault=0`. OTA scanner decode awaits a 2nd BLE 5.2+ receiver/sniffer. |

### Minimal Silicon Bench Gate (Next Hardware Step)

1. **Single-shot `FORMAT=28` TX (Gate #1 — updated after 2026-12-23 silicon test):** Because `bit 11` is `TXPKTCNTEN` (not `INFINITETX`), `TXINT` does **not** fire (`txint=0`), `TXDONE` stays `0`, and `TXLENGTHSRC=0` repeats every `625 µs` until `RFTEST_ABORT`, **single-shot BIS TX must terminate explicitly via a timed `RFTEST_ABORT` (`0x60031000 |= 0x04000000`)** immediately after packet airtime (or test whether `TXLENGTHSRC=1, TXLENGTH=payload_len` cleanly guarantees 1-packet emission for BIS PDU lengths `<=251 B` before `RFTEST_ABORT`).
2. **Header passthrough:** Capture on a second C3 (or nRF/MT7925 sniffer) to confirm `TXDESC+2[7:0]` bits `[7:0]` (`LLID`, `CSSN`, `CSTF`) appear verbatim on air.
3. **Whitening & custom AA/CRCInit:** Verify `WHIT_DSB=0` with a non-DTM AA/CRCInit on 2M PHY passes CRC on the receiver.
4. **Non-zero `act_id`:** Confirm `CS[act_id]` + `TXDESC[act_id * 9]` coexists with an active advertising/ACL slot without touching `CS[0]`/`TXDESC[0]`.
5. **Live `BIGInfo` ACAD:** Wrap `IP+0x798` in an idle periodic-advertising test, stamp a static 35 B unencrypted `BIGInfo` AD structure (updating `TXAELENGTH`/`TXADVLEN`), and confirm a BLE 5.2+ scanner / phone parses `AD Type 0x2C`.
