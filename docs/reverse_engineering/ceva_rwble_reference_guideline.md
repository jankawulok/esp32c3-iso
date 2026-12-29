# Reverse-Engineering Guideline: Cross-Referencing CEVA RivieraWaves BLE IP Documentation

## Background

Espressif omits the Bluetooth baseband MMIO (`0x60031000+`) and Exchange Memory (EM) hardware descriptors from the ESP32-C3 Technical Reference Manual. However, the ESP32-C3 BLE Link Layer (`r_rwip_*`, `r_rwble_*`, `r_sch_arb_*`, `r_sch_prog_*`, `r_lld_*`) is built on a licensed **CEVA RivieraWaves BLE (RW-BLE)** IP core.

Because static disassembly of `esp32c3_rev3_rom.elf` and `libbtdm_app.a` only reveals registers and bitfields actively touched by Espressif's ROM/controller code, **unused-by-ROM silicon capabilities** (such as `RFTESTCNTL[15]` `INFINITETX`, `RFTESTCNTL[14]` `TXLENGTHSRC`, `RFTESTCNTL[8:0]` `TXLENGTH`, or `BLE_DIAGCNTL` diagnostic bank mappings) cannot be discovered from ESP32-C3 binaries alone. You may cross-reference public documentation from other CEVA RW-BLE silicon licensees to form **testable hypotheses**.

---

## High-Value Public Reference Sources

When investigating undocumented fields in the `0x60031000+` RW-BLE aperture, Control Structures (`CS`), Exchange Table (`ET`), `TXDESC`/`RXDESC`, or `BLE_DIAGCNTL` (`0x60031050`), check these licensee documents and open SDK headers:

1. **onsemi `RSL15` Hardware Reference** *(BLE 5.2 RW-BLE core — closest IP generation to ESP32-C3 ECO3)*
   - Search prefix: `BB_*` (e.g., `BB_RWBLECNTL`, `BB_RFTESTCNTL`, `BB_DIAGCNTL`, `BB_DIAGSTAT`, `BB_ERRORTYPESTAT`, `BB_ACTSCHCNTL`, `BB_INTCNTL0`).
   - Useful for BLE 5.0+ register layouts, diagnostic port banks, and newer bitfields (e.g., investigating unknown RW bits like `RFTESTCNTL[25:24]`).

2. **onsemi `RSL10` Hardware Reference** *(BLE 5.0 RW-BLE core)*
   - Full bit-level register descriptions and prose explanations of test-mode and baseband FSM behavior (`BB_RFTESTCNTL`, `BB_RWBLECNTL`, etc.).

3. **Renesas (formerly Dialog Semiconductor) Datasheets & Hardware Manuals** (`DA14535`, `DA14531`, `DA14585`, `DA14681` / `DA14683`, `DA1469x`)
   - Search prefix: `BLE_*_REG` (e.g., `BLE_RFTESTCNTL_REG`, `BLE_RWBLECNTL_REG`, `BLE_DIAGCNTL_REG`, `BLE_ERRORTYPESTAT_REG`) plus Exchange Memory descriptor bitfield tables (`EM_BLE_CS`, `EM_BLE_TXDESC`, `EM_BLE_RXDESC`).
   - Especially clear on `RFTESTCNTL` (`TXLENGTH`, `TXLENGTHSRC`, `INFINITETX`, `INFINITERX`) and `DIAGCNTL` bank definitions.

4. **Open-Source CEVA-Generated Register Headers**
   - Standard RW-BLE generated header filenames to search for in public SDKs (e.g., Bouffalo Lab BL602/BL702/BL616, Beken, or public ESP32 BT RE repos):
     - `reg_blecore.h` / `reg_ipcore.h` (baseband MMIO registers)
     - `reg_em_et.h` (Exchange Table entries)
     - `reg_em_ble_cs.h` (Control Structure halfwords & `FORMAT` codes)
     - `reg_em_ble_tx_desc.h`, `reg_em_ble_rx_desc.h`, `reg_em_ble_tx_iso_desc.h`

---

## Known Divergences on ESP32-C3 (Do NOT Copy Blindly)

CEVA IP varies across core revisions and vendor integrations. Never assume 1:1 equivalence without checking C3 binaries:

- **Register offset shifts across IP versions:** For example, older BLE 4.2/5.0 cores place `RFTESTCNTL` at base `+0xE0`, while ESP32-C3 ECO3 places it at `0x600310d0` (`+0xD0`) with the same bit layout. Always anchor the exact register address from `esp32c3_rev3_rom.elf` / `libbtdm_app.a` first.
- **Synthesized RTL options differ per vendor:** Control Structure stride (`90 B` on C3), supported `CS.FORMAT` values, EM pool sizes, CTE/AoA blocks, and hardware ISO engines are synthesis-time options.
- **Espressif-proprietary blocks (NOT in Dialog/onsemi manuals):**
  - EMI 1 KB virtual EM paging (`0x60031204..0x60031300`, `em_base_reg_lut`)
  - Hardware IRQ FIFO (`0x600312d8`)
  - Per-activity COEX/PTI config (`0x6003132c + 4 * act_id`)
  - RF timing / calibration controls (`0x60031080..0x6003109c`, `0x600310f8`)
  - Espressif BT-BB modem/PHY (`0x60011000+`, `libbtbb.a`) and MAC dump engine (`0x60033d5c..0x60033d90`)

---

## Mandatory Verification Workflow (Hypothesis-Only Rule)

1. **Anchor in pinned C3 binaries first:** Extract every register offset, descriptor offset, and bitmask referenced by `esp32c3_rev3_rom.elf` and `libbtdm_app.a`.
2. **Match bit positions before borrowing names:** Only use a third-party CEVA register/descriptor map when the bit positions already observed in C3 disassembly match that map (e.g., bits `11`, `12`, `13`, `27` in `0x600310d0` matching `TXPKTCNTEN`, `TXPLDSRC`, `PRBSTYPE`, `RXPKTCNTEN`).
3. **Never mark third-party docs as `CONFIRMED`:** Any bitfield, `FORMAT` code, or `DIAGCNTL` bank taken from RSL10/RSL15/DA14xxx/`reg_blecore.h` that is **not** exercised by C3 ROM/archive code must be tagged **HYPOTHESIS (from `<vendor doc>`)** or **UNKNOWN on C3**.
4. **Prove on live ESP32-C3 v0.4 silicon before using in production code:**
   - Run a readback/writability mask check while the baseband is idle (e.g., `0x600310d0` readback `0x8b00f9ff`).
   - Verify physical on-air or GPIO-matrix behavior (`RW_TX_ON`, `PKT_TX_ON`, `GPIO_LC_DIAG0..2`, or a second receiver) before upgrading a field to **CONFIRMED** in `docs/reverse_engineering/` and `docs/validation.md`.

---

## Related Reports

- [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md) — Applied cross-reference audit for `RFTESTCNTL[25:24]`, `BLE_DIAGCNTL` banks, and `CS.FORMAT = 28` (`TXTEST`).
- [c3_ble_controller_handbook.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/c3_ble_controller_handbook.md) — Pinned ESP32-C3 RW-BLE controller, EMI, MMIO, and descriptor handbook.
- [esp_open_radio_audit.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/esp_open_radio_audit.md) — External reference audit of `simantic-dev/esp-open-radio` (analog-bus PLL/FE/RF register maps, `RWBLECNTL` `MD_DSB` CIS hypothesis, S3 equivalence, and imported bench tools).
