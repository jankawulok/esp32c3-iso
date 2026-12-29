# ESP32-C3 RW-BLE Controller Architecture & Hardware Handbook

> **Purpose:** Self-contained, reusable static reverse-engineering reference for the ESP32-C3 RivieraWaves BLE (RW-BLE) controller — covering software dispatch tables, Exchange Memory (EM) hardware paging, baseband MMIO registers, Exchange Table / Control Structure / TX Descriptor layouts, and event lifecycle. Use alongside [bis_tx_and_per_adv_re.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/bis_tx_and_per_adv_re.md) for BIS broadcaster / TX / periodic advertising ACAD details, and follow [ceva_rwble_reference_guideline.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_reference_guideline.md) (applied audit: [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md)) when cross-referencing third-party CEVA licensee docs.

---

## 1. Pinned Binary & Hardware Provenance

All addresses, offsets, bitmasks, and disassembly citations in this document are strictly pinned to:

| Artifact | Value |
|---|---|
| SoC / Silicon Revision | ESP32-C3 ECO3 rev 0.3+ / 0.4 |
| ESP-IDF | v6.1, commit `fff9895c82d744c7237be8847347bdd1b07c6643` |
| ROM ELF | `esp32c3_rev3_rom.elf` (`20241011`), SHA-256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c` |
| Controller Archive | `libbtdm_app.a`, SHA-256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7` |
| Toolchain | `riscv32-esp-elf` (`esp-15.2.0_20251204`) |

Confidence notation used throughout:
- **CONFIRMED** — directly proven by ROM ELF / `libbtdm_app.a` disassembly, relocations, and/or live hardware observation.
- **LIKELY** — strongly supported by instruction dataflow, standard BLE spec constants, or cross-activity comparisons, but lacking direct hardware read/write proof.
- **UNKNOWN** — unrecovered hardware consumer, untested silicon behavior, or ambiguous field name.

> **Important:** Linker-map ROM addresses (`0x40000xxx..0x40001xxx`) are jump trampolines; actual ROM function bodies reside in `.bt_text` (`0x40002ea0..0x40031xxx`). Always verify both ROM bodies and `libbtdm_app.a` runtime table overrides (`_hack` / `_eco` functions).

---

## 2. Controller Software Architecture & Function-Table Dispatch

The ESP32-C3 controller splits code between mask ROM and RAM-copied function tables initialized by `btdm_controller_init` (`arch_main.o`). Every cross-module call inside ROM dispatches indirectly through four DRAM table pointers, allowing `libbtdm_app.a` (and custom firmware) to patch individual routines at runtime without rebuilding ROM.

### 2.1 Global DRAM Pointers & Environments (CONFIRMED)

Source: `esp32c3_rev3_rom.elf` symbol table + `arch_main.o:btdm_controller_init`.

| Address | Symbol | Size / Notes |
|---|---|---|
| `0x3fcdff80` | `r_plf_funcs_p` | Pointer to writable platform/EMI/assert/ISR function table |
| `0x3fcdff84` | `r_osi_funcs_p` | Pointer to OS interface table (`+20` critical enter, `+24` critical exit, `+120` malloc, `+124` free, `+136` random) |
| `0x3fcdff88` | `r_modules_funcs_p` | Pointer to writable modules table (976 B: `co_list`, `ke_msg`, `ke_mem`, coex, antenna, sleep) |
| `0x3fcdff8c` | `r_ip_funcs_p` | Pointer to writable RW-BLE IP table (`0x9e4` B copied from `r_ip_funcs_ro`) |
| `0x3fcdff98` | `p_llm_env` | Link Layer Manager environment pointer |
| `0x3fcdff9c` | `p_lld_env` | Link Layer Driver global environment pointer (`+212` u16, `+216` rxdesc index, `+218` u8 2M/coded/ext flag, `+219` u8, `+256` u8) |
| `0x3fcdffa0` | `p_ble_util_buf_env` | Buffer pool environment (444 B; `+8` RX list, `+16` ACL TX list, `+24` ADV TX list, `+440` u16 rx_buf_size, `+442` u8 rx_buf_nb, `+443` u8 acl_tx_static_nb) |
| `0x3fcdffa4` | `lld_test_env` | Pointer to active 44-byte DTM state object (NULL when idle) |
| `0x3fcdffac` | `lld_scan_env` | Scanner environment pointer |
| `0x3fcdfaa0` | `sch_prog_env` | 260 B: 16×16 B software FIFO (`+0..+255`), `+256` u8 `et_idx_current`, `+257` u8 `et_idx_next_prog`, `+258` u8 `nb_prog` |
| `0x3fcdfbc8` | `rwip_rf` | RF driver struct (`+4` test-mode hook, `+24` `txpwr_cs_get`, `+28` `txpwr_idx_get`, `+32` `rssi_convert`) |
| `0x3fcdfc00` | `rwip_prog_delay` | `uint8_t`, programming lead delay in half-slots (312.5 µs units) |
| `0x3fcdfc6c` | `lld_per_adv_env` | `void *[10]` (40 B) — periodic advertising activity environments |
| `0x3fcdfc9c` | `lld_con_env` | `void *[10]` (40 B) — ACL connection activity environments |
| `0x3fcdfcc4` | `lld_adv_env` | `void *[10]` (40 B) — advertising activity environments |
| `0x3ff1ee94` | `rwip_priority` | ROM rodata priority table (`+12/+13` DTM init/inc, `+18/+19` per_adv init/inc) |
| `0x3ff1eeac` | `rwip_coex_cfg` | ROM rodata coex config (`+2` at `0x3ff1eeae`, read by `lld_adv` / `lld_per_adv`) |
| `0x3ff1f518` | `em_base_reg_lut` | ROM rodata 51×4 B virtual-EM-page to `EM_BASE_REG` lookup table |

### 2.2 Verified `r_ip_funcs_p` (`0x3fcdff8c`) Slots (CONFIRMED)

Source: `libbtdm_app.a(ip_funcs.o)` `.rodata.r_ip_funcs_ro` relocations.

| Offset (hex / dec) | Relocation Symbol | Category |
|---|---|---|
| `0x0c4` / `196` | `r_ble_util_buf_acl_tx_alloc` | Buffer pool |
| `0x0cc` / `204` | `r_ble_util_buf_acl_tx_free` | Buffer pool |
| `0x0d0` / `208` | `r_ble_util_buf_acl_tx_free_in_isr` | Buffer pool |
| `0x0d8` / `216` | `r_ble_util_buf_adv_tx_free` | Buffer pool |
| `0x0dc` / `220` | `r_ble_util_buf_adv_tx_free_in_isr` | Buffer pool |
| `0x1f4` / `500` | `r_lld_test_cleanup` | DTM / Test |
| `0x1f8` / `504` | `r_lld_test_evt_canceled_cbk` | DTM / Test |
| `0x1fc` / `508` | `r_lld_test_evt_start_cbk` | DTM / Test |
| `0x200` / `512` | `r_lld_test_freq2chnl` | DTM / Test |
| `0x204` / `516` | `r_lld_test_frm_cbk` | DTM / Test |
| `0x208` / `520` | `r_lld_test_frm_isr` *(patched → `_hack`)* | DTM / Test |
| `0x210` / `528` | `r_lld_test_rx_isr` | DTM / Test |
| `0x214` / `532` | `r_lld_test_set_tx_power` | DTM / Test |
| `0x218` / `536` | `r_lld_test_start` | DTM / Test |
| `0x21c` / `540` | `r_lld_test_stop` *(patched → `_hack`)* | DTM / Test |
| `0x220` / `544` | `r_lld_aa_gen` | LLD common |
| `0x230` / `560` | `r_lld_ch_idx_get` *(patched → `_hack`)* | LLD common |
| `0x264` / `612` | `r_lld_read_clock` | LLD common |
| `0x2a4` / `676` | `r_lld_rxdesc_check` *(patched → `_hack`)* | RX descriptor |
| `0x2a8` / `680` | `r_lld_rxdesc_free` | RX descriptor |
| `0x2b8` / `696` | `r_lld_update_rxbuf_isr` | RX descriptor |
| `0x2c4` / `708` | `r_lld_per_adv_chain_construct` | Periodic Adv |
| `0x2c8` / `712` | `r_lld_per_adv_ch_map_update` | Periodic Adv |
| `0x2cc` / `716` | `r_lld_per_adv_cleanup` | Periodic Adv |
| `0x2d0` / `720` | `r_lld_per_adv_coex_env_reset` | Periodic Adv |
| `0x2d4` / `724` | `r_lld_per_adv_data_set` | Periodic Adv |
| `0x2d8` / `728` | `r_lld_per_adv_data_update` *(patched → `_hack`)* | Periodic Adv |
| `0x2dc` / `732` | `r_lld_per_adv_dynamic_pti_process` | Periodic Adv |
| `0x2e0` / `736` | `r_lld_per_adv_evt_canceled_cbk` | Periodic Adv |
| `0x2e4` / `740` | `r_lld_per_adv_evt_start_cbk` | Periodic Adv |
| `0x2e8` / `744` | `r_lld_per_adv_ext_pkt_prepare` | Periodic Adv |
| `0x2ec` / `748` | `r_lld_per_adv_frm_cbk` | Periodic Adv |
| `0x2f0` / `752` | `r_lld_per_adv_frm_isr` *(patched → `_hack`)* | Periodic Adv |
| `0x2f4` / `756` | `r_lld_per_adv_frm_skip_isr` | Periodic Adv |
| `0x2f8` / `760` | `r_lld_per_adv_init` | Periodic Adv |
| `0x2fc` / `764` | `r_lld_per_adv_init_info_get` | Periodic Adv |
| `0x300` / `768` | `r_lld_per_adv_sched` *(patched → `_hack`)* | Periodic Adv |
| `0x304` / `772` | `r_lld_per_adv_set_tx_power` | Periodic Adv |
| `0x308` / `776` | `r_lld_per_adv_start` | Periodic Adv |
| `0x30c` / `780` | `r_lld_per_adv_stop` | Periodic Adv |
| `0x310` / `784` | `r_lld_per_adv_sync_info_get` | Periodic Adv |
| `0x4f8` / `1272` | `r_llm_tx_path_comp_get` | LLM |
| `0x6b0` / `1712` | `r_sch_arb_insert` | Scheduler |
| `0x6b8` / `1720` | `r_sch_arb_remove` | Scheduler |
| `0x6c0` / `1728` | `r_sch_prog_end_isr` *(patched → `_hack`)* | Scheduler |
| `0x6c8` / `1736` | `r_sch_prog_push` | Scheduler |
| `0x6cc` / `1740` | `r_sch_prog_rx_isr` | Scheduler |
| `0x6d0` / `1744` | `r_sch_prog_skip_isr` | Scheduler |
| `0x6d4` / `1748` | `r_sch_prog_tx_isr` | Scheduler |
| `0x738` / `1848` | `r_misc_free_em_buf_in_isr` | EM buffer |
| `0x790` / `1936` | `r_lld_con_tx_prog_new_packet` | ACL TX |
| `0x794` / `1940` | `r_lld_per_adv_dynamic_pti_get` | Periodic Adv |
| `0x798` / `1944` | `r_lld_per_adv_evt_start_chm_upd` | Periodic Adv |
| `0x7a8` / `1960` | `r_sch_prog_ble_push` *(patched → `_hack`)* | Scheduler |
| `0x844` / `2116` | `r_lld_per_adv_evt_start_cbk_hook` *(unused 2-insn stub)* | Hook slot |
| `0x848` / `2120` | `r_lld_per_adv_frm_isr_hook` *(unused 2-insn stub)* | Hook slot |
| `0x84c` / `2124` | `r_lld_per_adv_start_hook` *(unused 2-insn stub)* | Hook slot |

### 2.3 Verified `r_modules_funcs_p` (`0x3fcdff88`) Slots (CONFIRMED)

Source: `libbtdm_app.a(modules_funcs.o)`.

| Offset (hex / dec) | Relocation Symbol |
|---|---|
| `0x004` / `4` | `r_co_ble_pkt_dur_in_us` |
| `0x03c` / `60` | `r_co_list_pool_init` |
| `0x040` / `64` | `r_co_list_pop_front` |
| `0x044` / `68` | `r_co_list_push_back` |
| `0x04c` / `76` | `r_co_list_push_front` |
| `0x0c8` / `200` | `r_ke_msg_alloc` |
| `0x0e0` / `224` | `r_ke_msg_send` |
| `0x110` / `272` | `r_ke_free` |
| `0x120` / `288` | `r_ke_malloc` |
| `0x1a0` / `416` | `r_bt_rf_coex_st_param_get` |
| `0x1bc` / `444` | `r_rw_v9_init_em_radio_table` |
| `0x1e0` / `480` | `r_bt_rma_get_ant_by_act` |
| `0x1fc` / `508` | `r_bt_rtp_register_rule_cs_idx` |
| `0x2b0` / `688` | `r_rwip_prevent_sleep_clear` |

### 2.4 Verified `r_plf_funcs_p` (`0x3fcdff80`) Slots (CONFIRMED)

Source: `libbtdm_app.a(plf_funcs.o)`.

| Offset (hex / dec) | Relocation Symbol |
|---|---|
| `0x008` / `8` | `r_assert_err` |
| `0x00c` / `12` | `r_assert_param` |
| `0x010` / `16` | `r_assert_warn` |
| `0x038` / `56` | `r_sdk_config_get_opts` |
| `0x09c` / `156` | `r_emi_alloc_em_mapping_by_offset` |
| `0x0b4` / `180` | `r_emi_free_em_mapping_by_offset` |
| `0x0bc` / `188` | `r_emi_get_mem_addr_by_offset` |
| `0x0c4` / `196` | `r_emi_overwrite_em_mapping_by_offset` |
| `0x0f0` / `240` | `r_sdk_config_get_opts_ext` |

### 2.5 Runtime Overrides Installed by `arch_main.o` (CONFIRMED)

After copying `r_ip_funcs_ro` to DRAM, `btdm_controller_init` invokes reset helpers that overwrite specific slots:

- **`ble_dtm_funcs_reset`**:
  - `IP+0x21c` (`540`) ← `r_lld_test_stop_hack`
  - `IP+0x208` (`520`) ← `r_lld_test_frm_isr_hack`
- **`ble_ext_adv_funcs_reset`**:
  - `IP+0x230` (`560`) ← `r_lld_ch_idx_get_hack`
  - `IP+0x2d8` (`728`) ← `r_lld_per_adv_data_update_hack`
  - `IP+0x2f0` (`752`) ← `r_lld_per_adv_frm_isr_hack`
  - `IP+0x300` (`768`) ← `r_lld_per_adv_sched_hack`
  - plus `r_lld_adv_ext_pkt_prepare_set_hack`, `r_lld_adv_ext_chain_{none,scannable}_construct_hack`, `r_lld_adv_pkt_rx_send_scan_req_evt_hack`, `r_lld_ext_adv_dynamic_aux_pti_process_eco`.
  - **Note:** `IP+0x798` (`r_lld_per_adv_evt_start_chm_upd`) is **NOT** overridden by `ble_ext_adv_funcs_reset` and points straight to the ROM implementation (`0x40022a24`).
- **`ble_base_funcs_reset`**:
  - `IP+0x12c` (`300`) ← `r_rwble_isr_hack`
  - `IP+0x2a4` (`676`) ← `r_lld_rxdesc_check_hack`
  - `IP+0x4e4` (`1252`) ← `r_llm_le_features_get_hack`
  - `IP+0x6a8` (`1664+40`) ← `r_sch_arb_event_start_isr_hack`
  - `IP+0x6c0` (`1728`) ← `r_sch_prog_end_isr_hack`
  - `IP+0x748` (`1864`) ← `r_llc_hci_command_handler_hack`
  - `IP+0x7a8` (`1960`) ← `r_sch_prog_ble_push_hack`
  - plus `r_ke_task_schedule_hack`, `r_rwbtdm_isr_wrapper_hack`, `r_bt_bb_isr_hack`, `r_rwip_{assert,wakeup_end,prevent_sleep_set,prevent_sleep_clear}_hack`, `r_sch_plan_set_hack`, and RF txpwr helpers.

---

## 3. Exchange Memory (EM) & EMI Hardware Paging

Unlike RivieraWaves designs with a single contiguous SRAM EM block, **ESP32-C3 virtualizes EM across 51 1 KB pages (`0x0000..0xCBFF`) backed by DRAM heap allocations** through the EMI (Exchange Memory Interface) hardware mapping registers.

### 3.1 EMI Mapping Registers & Translation Formula (CONFIRMED)

Source: `esp32c3_rev3_rom.elf:r_emi_get_mem_addr_by_offset` (`0x40006976`), `emi.o:r_emi_em_base_init` and `r_emi_em_base_deinit`, and ROM table `em_base_reg_lut` (`0x3ff1f518`).

- **Base registers (`EM_BASE_REG[0..55]`):**
  - `reg 0..47`: `0x60031204 + 4 * reg_idx` (`0x60031204..0x600312c0`)
  - `reg 48..55`: `0x600312e0 + 4 * (reg_idx - 48)` (in `r_emi_get_mem_addr_by_offset` at `0x40006a8c`: `0x1800c488 + reg_idx << 2`)
- **Enable/status bitmaps** (1 = statically enabled / mapped; 0 = dynamic or free):
  - `reg 0..31`: `0x600312c4` (bit `reg_idx`)
  - `reg 32..47`: `0x600312c8` (bit `reg_idx - 32`)
  - `reg 48..55`: `0x60031300` (bit `reg_idx - 48`)
- **`EM_BASE_REG[reg_idx]` word format:**
  - Bits `[31:18]`: `em_base_offset >> 2` (aligned EM base offset)
  - Bits `[17:0]`: `(dram_ptr - 0x3fc00000) >> 2` (DRAM word offset from `0x3fc00000`)
- **`em_base_reg_lut[page]`** (`page = em_offset >> 10`, `0..50`, at `0x3ff1f518`, 4 B per entry):
  - Byte `+0`: `reg_idx` (`0..38` used for BLE)
  - Halfword `+2`: `em_base_offset` (e.g., `0x0400` for pages 1 and 2, `0x1400` for pages 5 and 6)
- **Address translation (`r_emi_get_mem_addr_by_offset(em_offset)`):**
  ```c
  uint32_t page = em_offset >> 10;           // 0..50
  uint8_t  reg_idx = lut[page].b0;
  uint16_t em_base = lut[page].h2;
  uint32_t reg_val = EM_BASE_REG[reg_idx];
  // Asserts (reg_val >> 18) << 2 == em_base
  uint32_t dram_base = 0x3fc00000u | ((reg_val << 2) & 0x000ffffcu);
  return (void *)(dram_base + (em_offset - em_base));
  ```

> **Trap for custom projects:** Virtual EM offsets are **NOT** contiguous in DRAM. Always translate each descriptor/buffer address via `r_emi_get_mem_addr_by_offset` (or cache the translated region base pointers after controller init). Passing a raw `dram_ptr` to baseband hardware — or indexing past one region into another — triggers an EMI access fault (`0x60031060` bit 9, faulting index in `0x600312cc`).

### 3.2 Complete 11-Region BLE EM Memory Map (CONFIRMED)

Source: `emi.o:r_emi_em_base_init`, `em_base_reg_lut` (`0x3ff1f518`), and `rom_ble_util_buf.dis`.

| `EM_BASE_REG` | LUT Pages | EM Offset | DRAM Size | Allocation | Region / Contents |
|---:|---|---|---|---|---|
| `0` | `0` | `0x0000` | `328` B | Static | **`EM ET`** — 16×16 B Exchange Table (`0x0000..0x00FF`). *(Note: `r_rw_v9_init_em_radio_table` writes 80 B channel-freq bytes `0..79` into `mapper(0)+0..76` and clears `0x60031078[15:0]`; `r_sch_prog_init` initializes `ET[0..15]` at `0x0000..0x00FF`. Purpose of remaining 72 B is **UNKNOWN**.)* |
| `1` | `1..2` | `0x0400..0x0BFF` | `1080` B | Static | **`EM CS`** — 12 × 90 B activity Control Structures (`0x0400 + 90 * act_id`) |
| `2` | `3` | `0x0C00` | `616` B | Static | **`EM WL/RAL`** — White List & Resolving Address List |
| `3` | `4` | `0x1000` | `200` B | Static | **`EM RXDESC`** — 10 × 20 B RX descriptors (`0x1000 + 20 * idx`) |
| `4` | `5..6` | `0x1400..0x1BFF` | `1260` B | Static | **`EM TXDESC`** — 90 × 14 B TX descriptors (10 activities × 9 desc = 126 B/act) |
| `5` | `7` | `0x1C00` | `540` B | Static | **`EM LLCP TX BUFFER`** — 20 × 27 B (`r_ble_util_buf_llcp_tx_alloc/free`) |
| `6` | `8` | `0x2000` | `750` B | Static | **`EM ADV EXT HDR TX BUFFER`** — 10 × 75 B (`0x2000 + 75 * act_id`) |
| `7..16` | `9..28` | `0x2400 + i*0x800` | `≤1652` B each | Dynamic (on demand) | **`EM ADV DATA TX BUFFER[0..9]`** — 2 pages/slot (`r_ble_util_buf_adv_tx_alloc/free`, max 1652 B) |
| `17` | `29` | `0x7400` | `102` B | Static | **`EM AUX CONNECT REQ TX BUFFER`** |
| `18..26` | `30..38` | `0x7800 + i*0x400` | `272` B each | Static | **`EM DATA RX BUFFER[0..8]`** — 9 buffers (`r_ble_util_data_rx_buf_reset` stores `0x7805 + i*0x400`, reserving 5-byte prefix) |
| `27..38` | `39..50` | `0x9C00 + i*0x400` | `256` B each | Static `< sdk_cfg_priv_opts[16]`, else Dynamic | **`EM ACL TX BUFFER[0..11]`** — 12 buffers (`r_ble_util_buf_acl_tx_alloc/free`, max 256 B; also used by `lld_test` TX) |

---

## 4. Baseband Hardware MMIO Register Map (`0x60031000`)

Every entry below is verified from `esp32c3_rev3_rom.elf` or `libbtdm_app.a` (`bt_rw_v9.o`, `rwble.o`, `emi.o`, `lld_test.o`, `lld_per_adv.o`, `lld_adv.o`, `sch_prog.o`).

| Address | Symbolic Name (RW-BLE / RE) | Verified Bits & Behavior | Confidence |
|---|---|---|---|
| `0x60031000` | `RWBLECNTL` | Idle `0x0010070f`, `rw_mask_0_23 = 0x001ff7ff`. `[3:0]` `RXWINSZDEF`; `[8]` BLE enable (`r_rf_rw_v9_le_enable/disable`); `[10:9]` adv/WL filter; `[13]` `CRC_DSB`; `[14]` `WHIT_DSB` (1 = disable whitening, set in `lld_test`); `[18]` `NESN_DSB` (1 = SW forces `TXDESC+2[2]`, freezes `CS+24[12]`); `[19]` `SN_DSB` (1 = SW forces `TXDESC+2[3]`); `[20]` `MD_DSB` (default `1` in `r_lld_core_init`: SW forces `TXDESC+2[4]`, `0` = HW auto-MD from TX queue); `[25]` adv / per_adv abort (`r_lld_per_adv_stop`); `[26]` `RFTEST_ABORT` (`r_lld_test_stop_hack`); `[31]` `MASTER_SOFT_RST`. | CONFIRMED |
| `0x6003100c` | `INTCNTL0` | Interrupt mask register (cleared to `0` in `r_rwble_hw_disable`). | CONFIRMED |
| `0x60031010` | `INTSTAT0` | Interrupt status register (`r_rwble_isr_hack`). | CONFIRMED |
| `0x60031018` | `INTACK0` | Write-1-to-clear interrupt ack: bit `1` TXINT (`sch_prog_tx_isr`), bit `2` RXINT (`sch_prog_rx_isr`), bit `5` ENDEVTINT (`sch_prog_end_isr`), bit `6` SKIPEVTINT (`sch_prog_skip_isr`), bit `8` ERRORINT, bit `18` `RXBUF_UPDATE_INT`, bits `21/22` HW FIFO. | CONFIRMED |
| `0x6003101c` | `FINETIMECNT` / `BASETIMECNT` | Coarse 28-bit half-slot counter (`312.5 µs/tick`; write high bit to latch, wait clear, read). | CONFIRMED |
| `0x60031020` | `FINECNT` | Fine counter inside half-slot; `hus = 624 - reg` (`0..624`, `0.5 µs/tick`). | CONFIRMED |
| `0x60031050` | `BLE_DIAGCNTL` | 4 × 8-bit diagnostic bank selectors; C3 v0.4 readback **`0xffffffff`** (`2026-12-23`). `r_lld_core_init`, `arch_main.o` `.L194` (`0x87828180`), `ble_debug_controller_snap` (`0x83828180`/`0x838295a8`), ROM `r_rwble_isr`. Live sweep found 41/64 active banks incl. RX-only toggling `0x3f` (`tog=0x3f`) and TX-only `0x12`/`0x25`/`0x35`; see [ceva_rwble_cross_reference.md](file:///Volumes/Projects/esp32c3-iso/docs/reverse_engineering/ceva_rwble_cross_reference.md). | CONFIRMED |
| `0x60031054` | `BLE_DIAGSTAT` | Live 32-bit snapshot of selected diagnostic banks (`arch_main.o`, `ble_debug_controller_snap`, ROM `r_rwble_isr` `0x4002e776`/`0x4002e79a`). | CONFIRMED |
| `0x60031058` | `BLE_DIAGCNTL2` | C3 v0.4 idle `0x00000000`, readback **`0xffffffff`** (`2026-12-23`); unused by C3 ROM/archive. Purpose (e.g., `GPIO_LC_DIAG0..2` routing) **UNKNOWN on C3**. | CONFIRMED (RW) |
| `0x60031060` | `ERRORTYPESTAT` | Baseband error flags (`[9]` EM access fault → `0x600312cc`; `[10]` → `0x600312dc`). | CONFIRMED |
| `0x60031078` | `RADIOTBL` / freq ptr | Low 16 bits cleared in `r_rw_v9_init_em_radio_table`. | CONFIRMED |
| `0x60031080..0x6003108c` | RF timing ctrl 0..3 | Written in `r_rf_rw_v9_le_init` (`byte0=100`, `byte2=100`). | CONFIRMED |
| `0x60031090..0x6003109c` | RF timing ctrl 4..7 | Written in `r_rf_rw_v9_le_init` (`0x60031098/0x6003109c` byte 2 modified by `rw_rf_le_enter/exit_test_mode`: `0x32` test vs `0x02` normal). | CONFIRMED |
| `0x600310d0` | `RFTESTCNTL` | Readback mask **`0x8b00f9ff`** (C3 v0.4 silicon-verified `2026-12-23`): `[8:0]` `TXLENGTH` (`0..511 B` when `TXLENGTHSRC=1`); `[11]` `TXPKTCNTEN` (gates `CS+68` & `0x600310d4`); `[12]` `TXPLDSRC` (1 = HW PRBS, 0 = EM buffer); `[13]` `PRBSTYPE` (0 = PRBS9, 1 = PRBS15); `[14]` `TXLENGTHSRC` (1 = 9-bit `TXLENGTH`, 0 = 8-bit `TXDESC`; repeats every `625 µs` for `len <= 115`, stops after 1 pkt for `len >= 118` on 2M PHY); `[15]` `INFINITETX` (1 = continuous gapless TX until `RFTEST_ABORT`); `[25:24]` `PERCOUNT_MODE[1:0]` (`0`=good, `1`=AA/sync misses, `2`=CRC errs, `3`=all RX errs); `[27]` `RXPKTCNTEN` (gates `CS+74` & `0x600310d8`); `[31]` `INFINITERX` (1 = single continuous RX capture). Cleared to `0` on `lld_test` stop/frm_isr. | CONFIRMED |
| `0x600310d4` | `RFTESTTXSTAT` | Live HW TX test packet counter mirroring `CS[0]+68` (C3 v0.4 verified `2026-12-23`; unused by C3 ROM). | CONFIRMED |
| `0x600310d8` | `RFTESTRXSTAT` | Live HW RX/PER test counter mirroring `CS[0]+74` per `PERCOUNT_MODE` (C3 v0.4 verified `2026-12-23`; unused by C3 ROM). | CONFIRMED |
| `0x600310f8` | Test-mode RF cal | `[11]` test mode enable (`rw_rf_le_enter/exit_test_mode`); `[0]`, `[6:4]`, `[10:8]`, `[12]` phase-match calibration (`r_cali_phase_match_p`). | CONFIRMED |
| `0x60031100` | `ET` submit / `ACTSCHCNTL` | Write `0x80000000 \| et_idx` to submit Exchange Table entry `et_idx` (`0..15`) to baseband HW (`r_sch_prog_ble_push`, `0x40030d88`). | CONFIRMED |
| `0x60031204..0x600312c0` | `EM_BASE_REG[0..47]` | EMI page base registers 0..47 (see Section 3.1). | CONFIRMED |
| `0x600312c4` | `EM_BASE_EN0` | Enable bitmap for `EM_BASE_REG[0..31]`. | CONFIRMED |
| `0x600312c8` | `EM_BASE_EN1` | Enable bitmap for `EM_BASE_REG[32..47]`. | CONFIRMED |
| `0x600312cc` | EMI fault info | Read on `ERRORTYPESTAT` bit 9 (low 14 bits logged). | CONFIRMED |
| `0x600312d8` | HW IRQ FIFO ctrl/stat | `[4:1]` status, `[9:5]` FIFO count, `[0]` pop, `[31]` reset (`r_rwble_isr_hack`). | CONFIRMED |
| `0x600312dc` | Error detail reg | Logged on `ERRORTYPESTAT` bit 10 (`r_rwble_isr_hack`). | CONFIRMED |
| `0x600312e0..0x600312fc` | `EM_BASE_REG[48..55]` | EMI page base registers 48..55. | CONFIRMED |
| `0x60031300` | `EM_BASE_EN2` | Enable bitmap for `EM_BASE_REG[48..55]`. | CONFIRMED |
| `0x6003132c + 4*act_id` | COEX / PTI config (`act_id = 0..11`) | Packed from `r_bt_rf_coex_st_param_get(act_type)` in `r_lld_per_adv_start` (`0x400236cc`) and `r_lld_adv_start_set_cs` (`0x40017f1e`); exact bitfields listed below. | CONFIRMED |

> **Exact bit positions of `0x6003132c + 4*act_id`** (from `r_lld_per_adv_start` `0x400236aa..0x4002393e`):
> - `[3:0]` ← `coex[3]` (4 bits)
> - `[7:4]` ← `coex[8]` (4 bits)
> - `[11:8]` ← `coex[1]` (4 bits)
> - `[15:12]` ← `coex[7]` (4 bits)
> - `[19:16]` ← `coex[9]` (4 bits)
> - `[22:20]` ← `*(uint16_t*)&coex[10]` (3 bits)
> - `[29]` ← `coex[2]` (mask `0xe0000000`, shifted `<< 29`)
> - `[31:30]` ← `coex[0]` (mask `0xc0000000`, shifted `<< 30`); bit `[31]` overwritten by `coex[6]` (`<< 31`).

---

## 5. Hardware Descriptor Reference (Bit-Exact)

### 5.1 Exchange Table Entry (`ET[0..15]`, 16 B at EM `0x0000 + 16 * et_idx`)

Source: `r_sch_prog_init` (`0x400307ae`), `r_sch_prog_ble_push` (`0x40030bda`), `r_sch_prog_{rx,tx,skip,end}_isr` (`0x40030824..0x40030bc8`).

| Byte Off | Halfword | Fields | Confidence |
|---|---|---|---|
| `+0` | `ET[0]` | `[2:0]` mode (`2` = BLE); `[5:3]` HW status (`0..6`: `3` = ready/wait, `4` = aborted, `5` = normal end?, `6` = skipped); `[6]` flag (`is_aux`/rsv); `[7]` `ae_nps` (from desc+27); `[8]` `is_secondary` (from desc+26); `[9]` flag (from desc+30); `[10]` `iso`/`bt` flag (`a1 << 10`); `[15:11]` `prio_1` (clamped `0..31` from desc+20). | CONFIRMED |
| `+8` | `ET[4]` | `CSPTR >> 1` = `(0x400 + 90 * act_id) >> 1` (from desc+24 `act_id`). | CONFIRMED |
| `+14` | `ET[7]` | `[1:0]` `aux_rate` (from desc+29 when `desc+28 != 0`); `[15:8]` `prio_2` (from desc+23, clamped `< 0x20`). | CONFIRMED |

**`sch_prog` ISR → LLD `frm_cbk(act_id, dummy, status)` status codes (CONFIRMED):**
- `0` — Normal event end (`r_sch_prog_end_isr`, `et_state == 3` or `5`, specifically `seqz(et_state - 4)`)
- `1` — Aborted event (`r_sch_prog_end_isr`, `et_state == 4`)
- `2` — RX event (`r_sch_prog_rx_isr`, INTACK bit 2)
- `3` — TX event (`r_sch_prog_tx_isr`, INTACK bit 1)
- `4` — Skipped event (`r_sch_prog_skip_isr`, `et_state == 6`, INTACK bit 6)

### 5.2 Control Structure (`CS[0..11]`, 90 B / 45 halfwords at EM `0x0400 + 90 * act_id`)

Consolidated across `r_lld_con_start`, `r_lld_adv_start_set_cs`, `r_lld_per_adv_start`, `r_lld_per_adv_chain_construct`, `r_lld_test_start`, and `r_lld_test_evt_start_cbk`.

| Byte Off | Word | Name | Bitfield / Observed Values | Confidence |
|---|---|---|---|---|
| `+0` | `CS[0]` | `CNTL` | `[4:0]` `FORMAT`: `2`=Master Conn, `3`=Slave Conn, `4`=ExtAdv (scannable?), `5`=Conn Adv, `6`=PerAdv / Non-conn ExtAdv, `28`=DTM TX (`TXTEST`), `29`=DTM RX (`RXTEST`); `[6]` `ant_rx`; `[7]` `ant_tx`; `[8]` `coex_en` (`rwip_coex_cfg+2 << 6 & 0x100`); `[9]` `coex_b1` (`<< 8 & 0x200`); `[10]` `coex_b0` (`<< 10 & 0x400`). | CONFIRMED |
| `+2` | `CS[1]` | `LINKCNTL` | `[4:0]` `act_id` (`LINK_ID`); `[7]` `params[10] & 1` (in `per_adv`); `[11]` `0x0800` (common base bit in ACL & `per_adv`). | CONFIRMED |
| `+4` | `CS[2]` | `THRCORR` / `PHY` | `[1:0]` `tx_phy`; `[3:2]` `rx_phy`; `[5:4]` `aux_phy` (in `per_adv`); PHY encoding: `0`=1M, `1`=2M, `2`=S8, `3`=S2. Upper bits: `0x1000` (DTM RX/TX), `0x1100` (ACL). | CONFIRMED |
| `+12..+14` | `CS[6..7]` | `SYNCWL` / `SYNCWH` | 32-bit Access Address (little-endian). Fixed `0x8E89BED6` (scan/adv), `0x71764129` (DTM), dynamic (`r_lld_aa_gen` in `per_adv`, `CONNECT_IND` in ACL, `SyncInfo` in sync). | CONFIRMED |
| `+16..+18` | `CS[8..9]` | `CRCINIT0` / `CRCINIT1` | 24-bit CRCInit (`+18` low byte; upper byte preserved/zeroed). Fixed `0x555555` (scan/adv/DTM), random (per_adv), dynamic (ACL/sync). | CONFIRMED |
| `+22` | `CS[11]` | `HOPCNTL` | `[5:0]` channel index (`0..39`, e.g., `0x27` = ch 39); `[15:14]` mode bits: `0x8000` (adv/scan), `0xC000` (per_adv), `0x4000` (sync follow-up). | CONFIRMED (`[5:0]`/`0xC000`/`0x8000`), LIKELY (CSA#2/ch-idx semantics) |
| `+24` | `CS[12]` | `TXRXCNTL` | `[7:0]` TX power index (`rwip_rf+28`); also carries SN/NESN state in ACL (initialized to `0`). | CONFIRMED |
| `+26` | `CS[13]` | `RXWINSZDEF` | DTM RX: `0x8026`; ACL: `< 16384` direct µs, else `0x8000 \| ((rx_win_us + 624)/625)`. | CONFIRMED |
| `+28` | `CS[14]` | `ACLTXDESCPTR` | Raw EM byte offset of Data/Test TX descriptor (e.g., `0x1400` in DTM TX, `0x1400 + act_id * 126` in ACL). | CONFIRMED |
| `+32` | `CS[16]` | `MAX_EVT_TIME` / slots | PerAdv: `(dur_us / 625) + 1` (initialized at `0x40023b40..0x40023b72`). | CONFIRMED |
| `+34..+38` | `CS[17..19]` | `CHMAP0/1/2` | 5-byte channel map (`+34` bytes 0..1, `+36` bytes 2..3, `+38[7:0]` byte 4). In `per_adv`, `+38[15:10]` also holds `aux_ch_idx << 10`. | CONFIRMED |
| `+40` | `CS[20]` | `RXMAXBUF` | Max RX payload length (`0x00FF` in DTM RX; `max_pdu` in ACL). | CONFIRMED |
| `+42` | `CS[21]` | `RXMAXTIME` | Max RX duration (`0` in DTM RX and `per_adv`). | CONFIRMED |
| `+52` | `CS[26]` | `AUXTXDESCPTR` | Raw EM byte offset of first Extended/Periodic Adv TX descriptor (`0x1400 + (act_id * 9) * 14`). | CONFIRMED |
| `+68/+70/+72` | `CS[34..36]` | TX counters | Zeroed on DTM TX start; `CS+68` read as TX packet count in `r_lld_test_frm_isr_hack`. | CONFIRMED |
| `+74/+76/+78` | `CS[37..39]` | RX counters | Zeroed on DTM start; `CS+74` read as RX packet count in `r_lld_test_frm_isr`. | CONFIRMED |
| `+80` | `CS[40]` | `EVTCNT` | 16-bit event counter (`connEventCounter` / `paEventCounter`). | CONFIRMED |

### 5.3 TX Descriptor (`TXDESC[0..89]`, 14 B / 7 halfwords at EM `0x1400 + 14 * idx`)

Each activity reserves 9 consecutive descriptors (`base = act_id * 9`, stride `126` B/act).

| Byte Off | Halfword | Data / Test TX (`FORMAT = 2, 3, 28`) | Extended / Periodic Adv TX (`FORMAT = 4, 5, 6`) | Confidence |
|---|---|---|---|---|
| `+0` | `TXDESC[0]` | `TXPTR`: `[15]` `TXDONE` (1 = owned by SW / done; 0 = armed for HW), `[14:0]` next TXDESC EM offset. | Same (`TXDONE` + next chain TXDESC EM offset). | CONFIRMED |
| `+2` | `TXDESC[1]` | `TXPHCE`: `[15:8]` length, `[7:0]` header byte 0 (LLID / NESN / SN / MD / CP or DTM payload type). | `TXPHADV`: `[15:8]` `TXADVLEN = 1 + TXAELENGTH + data_len`, `[7:0]` PDU header byte 0 (`0x27` = type 7 + ChSel#2 bit 5). | CONFIRMED |
| `+4` | `TXDESC[2]` | `TXDATAPTR`: EM byte offset of TX payload buffer (e.g., `0x9C00 + i*0x400`). | `TXDATAPTR`: EM byte offset of AdvData / Periodic AdvData chunk. | CONFIRMED |
| `+6` | `TXDESC[3]` | *(unused by ACL/DTM)* | `TXAEHEADER`: `[5:0]` `TXAELENGTH` (`0..63` B), `[7:6]` `AdvMode`, `[12]` `TXAUXPTR`, `[14]` `TXPOW`, `[15:8]` other ext hdr bits. | CONFIRMED |
| `+8` | `TXDESC[4]` | *(unused)* | `TXAUXPTR0`: `[5:0]` `aux_ch_idx`, `[6]` `CA` (1 if drift ≤50 ppm), `[7]` `offset_units` (0=30 µs, 1=300 µs), `[15:8]` `aux_offset[7:0]`. | CONFIRMED |
| `+10` | `TXDESC[5]` | `TXCOEX` / unused | `TXAUXPTR1`: `[4:0]` `aux_offset[12:8]`, `[7:5]` `aux_phy`, `[15:8]` coex PTI (from `r_bt_rf_coex_st_param_get(4)`). | CONFIRMED |
| `+12` | `TXDESC[6]` | *(unused)* | `TXAEDATAPTR`: EM byte offset into `EM ADV EXT HDR TX BUFFER` (`0x2000 + act_id * 75`). | CONFIRMED |

---

## 6. End-to-End Event Lifecycle

```mermaid
flowchart LR
    A["sch_arb_insert(elt)"] --> B["HUS timer fires"]
    B --> C["evt_start_cbk(elt)"]
    C --> D["Update CS + TXDESC/ACAD"]
    D --> E["sch_prog_push(desc)"]
    E --> F["sch_prog_ble_push -> ET[idx] + 0x60031100"]
    F --> G["RW-BLE Baseband HW executes RF event"]
    G --> H["r_rwble_isr_hack (0x60031010 / 0x600312d8)"]
    H --> I["sch_prog_{rx,tx,end,skip}_isr"]
    I --> J["LLD frm_cbk(act_id, dummy, status)"]
    J --> K["sch_arb_remove + clear TXDONE + reschedule"]
```

Key timing facts (CONFIRMED):
- Controller timebase: `(coarse, hus)` where `coarse` is 28-bit half-slot (`312.5 µs`) and `hus ∈ [0, 624]` (`0.5 µs`). Wrap period = `2^28 × 312.5 µs ≈ 23.301 hours`.
- Programming lead delay: `rwip_prog_delay` (`0x3fcdfc00`) half-slots prior to event anchor.
- All runtime scheduler callbacks execute with interrupts masked; zero heap allocation and zero logging in callbacks/ISRs.
