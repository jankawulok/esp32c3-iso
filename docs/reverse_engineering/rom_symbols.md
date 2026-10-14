# ESP32-C3 Bluetooth ROM and controller symbol inventory

Status: static inventory and ROM disassembly completed for the read-only candidates. Both recovered read-only ABIs are wired into the guarded probe and were exercised during a 60-second live ACL/GATT session on C3 v0.4. Event counter and controller time advanced; no scheduler/controller state was changed.

## Environment

- ESP-IDF checkout: `v6.1`, commit `fff9895c82d744c7237be8847347bdd1b07c6643`.
- Target under investigation: ESP32-C3 v0.4, queried on `/dev/cu.usbmodem1301`. A generated baseline firmware build is available under `baseline/build2`.
- ROM address inputs: `components/esp_rom/esp32c3/ld/esp32c3.rom.bt_funcs.ld`, `esp32c3.rom.eco3_bt_funcs.ld`, and `esp32c3.rom.eco7_bt_funcs.ld`.
- Static map entries below are addresses supplied by ESP-IDF for ROM linkage; they are not evidence by themselves of a callable ABI or behavior.

## Requested symbols

| Symbol | Address | Source | Initial purpose / evidence | Confidence |
|---|---:|---|---|---|
| `r_rwip_time_get` | `0x400014b4` | `esp32c3.rom.bt_funcs.ld` | ROM Bluetooth function table entry, grouped with RWIP time/timer functions. The archive defines an `r_rwip_time_get` symbol in `rwip_driver.o` and has references from `modules_funcs.o`. Signature, result encoding, and callers remain to be recovered. | LIKELY: role by neighboring named entries; ABI UNKNOWN |
| `r_lld_con_event_counter_get` | `0x400010ac` | `esp32c3.rom.bt_funcs.ld` | ROM Bluetooth function table entry among LLD connection functions. The archive defines this name in `lld_con.o`; `ip_funcs.o` also has an undefined reference. Argument and return format remain unknown. | LIKELY: role by name/table neighborhood; ABI UNKNOWN |
| `r_llc_llcp_send` | `0x40000f4c` | `esp32c3.rom.bt_funcs.ld` | ROM function table entry. The archive has a definition in `llc_llcp.o`, plus `r_llc_llcp_send_eco` at `0x40001cf4` in the ECO7 overlay. Do not assume interchangeable signatures or revisions. | CONFIRMED address; semantics/ABI UNKNOWN |
| `r_llcp_pdu_handler_tab_p_get` | `0x40000fe8` | `esp32c3.rom.bt_funcs.ld` | ROM function table entry. Archive `llc_llcp.o` defines the symbol and has dispatcher-related helper names. No table layout or pointer ownership inferred. | CONFIRMED address; ABI UNKNOWN |
| `r_llc_msg_handler_tab_p_get` | Stub `0x40000f80` -> rev3 ROM body `0x4001305c` | `esp32c3.rom.bt_funcs.ld`; rev3 ROM ELF | Body consumes no input registers, returns `0x3ff1ab88` in `a0`; ROM ELF labels this address `llc_msg_handler_tab`. The selected table contains 29 eight-byte message/handler records. Runtime read-only probe reproduced the `0x020b` and `0x020c` entries. | Address, zero-argument/result ABI, and two entries CONFIRMED on C3 v0.4; table mutability UNKNOWN |
| `r_sch_arb_insert` | `0x40001500` | `esp32c3.rom.bt_funcs.ld` | ROM scheduler-arbiter entry. Archive defines the symbol in `sch_arb.o`; archive also exposes `r_sch_arb_insert_hook` as a separate symbol. The hook name does not establish its invocation ABI. | CONFIRMED address; ABI/layout UNKNOWN |
| `r_sch_arb_remove` | `0x40001508` | `esp32c3.rom.bt_funcs.ld` | ROM scheduler-arbiter entry. Archive defines it in `sch_arb.o`. Parameters and cancellation semantics unknown. | CONFIRMED address; ABI/layout UNKNOWN |
| `r_sch_prog_push` | `0x40001540` | `esp32c3.rom.bt_funcs.ld` | ROM scheduler-programming entry. Archive defines it in `sch_prog.o`. Descriptor layout and side effects unknown. | CONFIRMED address; ABI/layout UNKNOWN |
| `r_sch_prog_ble_push` | `0x40001b8c` | `esp32c3.rom.eco3_bt_funcs.ld` | ECO3 Bluetooth overlay entry. Archive references/defines BLE scheduler push names, including a distinct `_hack` symbol. Revision dispatch must be established from the selected ROM linkage and silicon revision. | CONFIRMED address in ECO3 table; ABI UNKNOWN |
| `r_emi_get_mem_addr_by_offset` | `0x40000ccc` | C3 rev3 ROM ELF symbol map (`__call_` stub); archive called via `r_plf_funcs_p+188` | ROM body at `0x40006976` maps a 1 KiB-granularity byte offset through `em_base_reg_lut` and selected EMI base-register contents. Relocation in `plf_funcs.o` resolves the opaque table slot to this function. See `controller_abi.md` and `scheduler_layout.md`; do not call from application code. | Address/offset transform CONFIRMED; mapping configuration and safe external use UNKNOWN |
| `r_lld_con_evt_start_cbk` | `0x400010c0` | `esp32c3.rom.bt_funcs.ld` | ROM LLD connection event-start entry. A distinct ECO7 overlay symbol `r_lld_con_evt_start_cbk_eco` is at `0x40001d1c`; archive has normal, `_eco`, and `_hook` names. | CONFIRMED address entries; exact selection/ABI UNKNOWN |

## Connection LLD ROM-map family

The following entries are present in `esp32c3.rom.bt_funcs.ld`, selected as the base C3 Bluetooth ROM map. Addresses confirm linker aliases only; the archive also defines same-named relocatable bodies in `lld_con.o`. Except where disassembly evidence is cited in `controller_abi.md` / `acl_lifecycle.md`, purpose is **LIKELY from name and local table grouping**, and no prototypes are implied.

| Address | Symbol | Evidence note |
|---:|---|---|
| `0x40001088` | `r_lld_con_activity_act_offset_compute` | Address confirmed; ABI unknown. |
| `0x4000108c` | `r_lld_con_activity_offset_compute` | Address confirmed; ABI unknown. |
| `0x40001090` | `r_lld_con_ch_map_update` | Address confirmed; ABI unknown. |
| `0x40001094` | `r_lld_con_cleanup` | Address confirmed; ABI unknown. |
| `0x40001098` | `r_lld_con_current_tx_power_get` | Address confirmed; ABI unknown. |
| `0x4000109c` | `r_lld_con_data_flow_set` | Address confirmed; ABI unknown. |
| `0x400010a0` | `r_lld_con_data_len_update` | Address confirmed; ABI unknown. |
| `0x400010a4` | `r_lld_con_data_tx` | Address confirmed; ABI unknown. |
| `0x400010a8` | `r_lld_con_enc_key_load` | Address confirmed; ABI unknown. |
| `0x400010ac` | `r_lld_con_event_counter_get` | Disassembled ABI documented above. |
| `0x400010b0` | `r_lld_con_evt_canceled_cbk` | Callback role likely by name; caller/storage evidence in `acl_lifecycle.md`; ABI/context unknown. |
| `0x400010b4` | `r_lld_con_evt_duration_min_get` | Address confirmed; ABI unknown. |
| `0x400010b8` | `r_lld_con_evt_max_eff_time_cal` | Address confirmed; ABI unknown. |
| `0x400010bc` | `r_lld_con_evt_sd_evt_time_get` | Address confirmed; ABI unknown. |
| `0x400010c0` | `r_lld_con_evt_start_cbk` | Disassembly and scheduler producer path documented in `acl_lifecycle.md` / `scheduler_layout.md`; ABI is internal. |
| `0x400010c4` | `r_lld_con_evt_time_update` | Address confirmed; ABI unknown. |
| `0x400010c8` | `r_lld_con_free_all_tx_buf` | Address confirmed; ABI unknown. |
| `0x400010cc` | `r_lld_con_frm_cbk` | Scheduler callback target evidence; callback context/status semantics remain unknown. |
| `0x400010d0` | `r_lld_con_frm_isr` | Frame-ISR dispatch evidence in `acl_lifecycle.md`; not an application hook. |
| `0x400010d4` | `r_lld_con_frm_skip_isr` | Address confirmed; ABI unknown. |
| `0x400010d8` | `r_lld_con_init` | Address confirmed; ABI unknown. |
| `0x400010dc` | `r_lld_con_llcp_tx` | Address confirmed; ABI unknown. |
| `0x400010e0` | `r_lld_con_max_lat_calc` | Address confirmed; ABI unknown. |
| `0x400010e4` | `r_lld_con_offset_get` | Address confirmed; ABI unknown. |
| `0x400010e8` | `r_lld_con_param_update` | Address confirmed; ABI unknown. |
| `0x400010ec` | `r_lld_con_phys_update` | Address confirmed; ABI unknown. |
| `0x400010f0` | `r_lld_con_pref_slave_evt_dur_set` | Address confirmed; ABI unknown. |
| `0x400010f4` | `r_lld_con_pref_slave_latency_set` | Address confirmed; ABI unknown. |
| `0x400010f8` | `r_lld_con_rssi_get` | Address confirmed; ABI unknown. |
| `0x400010fc` | `r_lld_con_rx` | RX dispatch path documented in `acl_lifecycle.md`; packet callback semantics unknown. |
| `0x40001100` | `r_lld_con_rx_channel_assess` | Address confirmed; ABI unknown. |
| `0x40001104` | `r_lld_con_rx_enc` | Address confirmed; ABI unknown. |
| `0x40001108` | `r_lld_con_rx_isr` | ISR table dispatch path documented in `acl_lifecycle.md`; ABI internal. |
| `0x4000110c` | `r_lld_con_rx_link_info_check` | Address confirmed; ABI unknown. |
| `0x40001110` | `r_lld_con_rx_llcp_check` | Address confirmed; ABI unknown. |
| `0x40001114` | `r_lld_con_rx_sync_time_update` | Address confirmed; ABI unknown. |
| `0x40001118` | `r_lld_con_sched` | Base ROM alias; archive reset path installs an internal `_hack` replacement in its table. Not a proven application hook. |
| `0x4000111c` | `r_lld_con_set_tx_power` | Address confirmed; ABI unknown. |
| `0x40001120` | `r_lld_con_start` | Environment-slot indexing evidence in `controller_abi.md`; API contract unknown. |
| `0x40001124` | `r_lld_con_stop` | Address confirmed; ABI unknown. |
| `0x40001128` | `r_lld_con_tx` | TX dispatch path documented in `acl_lifecycle.md`; packet callback semantics unknown. |
| `0x4000112c` | `r_lld_con_tx_enc` | Address confirmed; ABI unknown. |
| `0x40001130` | `r_lld_con_tx_isr` | ISR table dispatch path documented in `acl_lifecycle.md`; ABI internal. |
| `0x40001134` | `r_lld_con_tx_len_update` | Address confirmed; ABI unknown. |
| `0x40001138` | `r_lld_con_tx_len_update_for_intv` | Address confirmed; ABI unknown. |
| `0x4000113c` | `r_lld_con_tx_len_update_for_rate` | Address confirmed; ABI unknown. |
| `0x40001140` | `r_lld_con_tx_prog` | TX programming dispatch path documented in `acl_lifecycle.md`; packet/program ABI unknown. |

### Hook-like aliases and overlays

The base map exports `r_lld_con_evt_canceled_cbk_hook=0x40001c94`, `r_lld_con_frm_isr_hook=0x40001c98`, `r_lld_con_tx_hook=0x40001c9c`, `r_lld_con_rx_hook=0x40001ca0`, `r_lld_con_evt_start_cbk_hook=0x40001ca4`, and `r_lld_con_tx_prog_new_packet_hook=0x40001cac`. Archive inspection shows the TX, RX, and event-start hook bodies are four-byte zero-return stubs; symbol presence does not establish a registration ABI. The start-hook body is separately executable code and is not equivalent to a writable application callback slot. See `acl_lifecycle.md`.

The ECO3 map adds `r_lld_con_tx_prog_new_packet_coex=0x40001b70` and `r_lld_con_tx_prog_new_packet=0x40001b74`. The ECO7 map contains different patch entries, including `r_lld_con_sched_hack=0x40001118`, `r_lld_con_stop_hack=0x40001124`, and ECO replacements `r_lld_con_evt_time_update_eco=0x40001d0c`, `r_lld_con_start_eco=0x40001d10`, `r_lld_con_frm_isr_eco=0x40001d14`, `r_lld_con_tx_eco=0x40001d18`, and `r_lld_con_evt_start_cbk_eco=0x40001d1c`. These ECO7-only names/addresses must not be substituted for the ECO3 map selected by the v0.4 build. The `0x40001118` and `0x40001124` ECO7 aliases share addresses with base names; map selection and archive-installed table contents determine behavior.

Additional disassembly evidence: archive `r_lld_con_evt_start_cbk` reads the 16-bit values at offsets 124 and 126 from its first-argument environment object, adds them, and stores the halfword result back at offset 124. The accessor `r_lld_con_event_counter_get` reads offset 124. Field 126's meaning remains unknown, so this is recorded as update mechanics rather than assigned a source-level field name.

For `r_llc_llcp_send`, the archive body uses `a0` as a 4-byte-stride index into `llc_env[]`, reads the PDU opcode from `a1`, and preserves `a2` in an allocated record before queueing/copying the PDU. The base function validates opcode range and uses an opcode-indexed 12-byte-stride table to select a PDU size. This is register-flow evidence only: the three argument meanings, table layout, ownership contract, and return semantics remain UNKNOWN; no prototype is declared.

## Resolved ROM bodies for read-only candidates

The C3 rev3 ROM ELF is `/Users/jankawulok/.espressif/tools/esp-rom-elfs/20241011/esp32c3_rev3_rom.elf`. The exported BT map entries are jump stubs into the ROM bodies, so static disassembly of only the map address is insufficient.

| Symbol | Map stub | Rev3 ROM body | Evidence and remaining uncertainty |
|---|---:|---:|---|
| `r_rwip_time_get` | `0x400014b4` | `0x4002ee5c` | ELF disassembly and linked archive body agree. No args; returns low 28 bits of MMIO snapshot word at `0x6003101c` in `a0` and `624 -` the word at `0x60031020` in `a1`. Existing `lld_read_clock_us` uses `625*a0+a1`, then divides by 2 for microseconds; `r_rwip_half_slot_2_lpcycles` multiplies half-slot count by 625 before HUS conversion. Thus coarse = half-slots and fine = half-microsecond ticks (0..624), confirmed from callsite arithmetic. |
| `r_lld_con_event_counter_get` | `0x400010ac` | `0x4001c8f2` | ELF disassembly and archive body agree. One input index in `a0`; table `lld_con_env` at `0x3fcdfc9c`, pointer stride 4; NULL -> 0, else zero-extended 16-bit object field at offset 124. Internal-ID semantics and zero ambiguity remain UNKNOWN. |

## Hook and overlay observations

- `esp32c3.rom.bt_funcs.ld` lists several symbols whose names end in `_hook`, including `r_lld_con_tx_hook`, `r_lld_con_rx_hook`, `r_lld_con_evt_start_cbk_hook`, and `r_sch_arb_insert_hook`. These are address-table entries, not proof that they are writable function-pointer slots or safe extension points.
- The selected archive defines `r_sch_arb_insert_hook` as a separate two-instruction stub (`li a0,0; ret`) in `sch_arb.o`; `ip_funcs.o` installs it at internal `r_ip_funcs_p +0x860`. Static caller analysis confirms `lld_con.o:r_lld_con_frm_cbk` dispatches statuses 0 and 1 through that slot, swapping the first two incoming arguments and passing the status as `a2`, then returning the hook result directly. This call is separate from the `r_sch_arb_insert` implementation; it establishes an internal ACL frame callback seam, not a user registration mechanism or safe insertion API. Argument pointer layouts, return semantics, execution context, and replacement support remain UNKNOWN. See `scheduler_layout.md`.
- `esp32c3.rom.eco3_bt_funcs.ld` maps `r_sch_prog_ble_push` to `0x40001b8c`.
- `esp32c3.rom.eco7_bt_funcs.ld` contains newer patch/overlay names including `r_llc_llcp_send_eco` and `r_lld_con_evt_start_cbk_eco`. Do not assume ECO7 entries apply to an ECO3 target.
- `components/esp_rom/CMakeLists.txt` selects C3 ECO3 linker inputs when `CONFIG_ESP32C3_REV_MIN_FULL >= 3`, and ECO7 inputs when the minimum revision is at least `101`. Verify the actual configured minimum and silicon revision before relying on either overlay.

## Binary inventory

- The controller archive selected for ESP32-C3 is chosen in `components/bt/controller/CMakeLists.txt`: `libbtdm_app.a` by default, or `libbtdm_app_flash.a` when `CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY=y`.
- SHA-256 `libbtdm_app.a`: `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
- SHA-256 `libbtdm_app_flash.a`: `7b17f76f7e63554ecc4cbb72cc94e1203a80804bebf68461a888817d28ce6ecf`.
- `nm` confirms the symbol names above occur in the archive's symbol tables. Archive member symbol values are zero because these are relocatable objects; they are not runtime addresses.
- ESP RISC-V binutils are present at `/Users/jankawulok/.espressif/tools/riscv32-esp-elf/esp-14.2.0_20260121/riscv32-esp-elf/bin`. `readelf` identifies archive members as ELF32 little-endian RISC-V relocatable objects with the RVC flag. Disassembly provides preliminary machine-level evidence for the two read-only candidate functions; see [controller_abi.md](controller_abi.md).
- Baseline build `components/c3_cis_re/baseline/build` selects the normal archive and ECO3 ROM linker files for configured minimum silicon revision 0.3; physical chip queried as revision 0.4. The active compact trace-on test image ELF SHA-256 is `0029e4c721820c5b64d3af2126785b5d7613a6cf70ad1c3fad34e8fbfbda077d`; app binary SHA-256 is `e3fe2d42c1f7e61536ec0c0f95170ad291bb613d9327a6643bf873a2ad00716b`. It passed a 60-second ACL/GATT run with zero reported trace-ring drops and startup reset reason `11` (the expected USB serial reset used to start the test). A prior high-volume trace image, ELF `5d8511ff59dfc1543bb30c1b37253d9f430e5922bfc1bfc7b449c10cbe96b5fb`, binary `e70f96197343c2bd85cae76b0a11dc306b42ed116e2638cd5d0ded80a19b891c`, rebooted during an ACL; cause UNKNOWN. A trace-off 60-second probe control also passed.
- Confirmed controller-time conversion from binary callsites: `time_us = ((uint64_t)coarse_half_slots * 625 + fine_hus) / 2`; coarse counter is 28-bit modulo and fine field is 0..624. Monotonic progression and task-side calls are now observed in this run; wrap and safety in other task/configuration contexts remain untested.

## Evidence rules for the next pass

Recover prototypes and layouts only from relocations plus disassembly of archive callers/callees, matching ROM revisions/maps, and comparison with applicable implementations. Until then, no prototype or C structure is confirmed.
