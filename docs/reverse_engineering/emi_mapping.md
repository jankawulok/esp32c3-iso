# EMI mapping internals

This note records static archive/ROM evidence for how the controller maps byte offsets to memory addresses. It does not define a public API or authorize calling these routines from application code. No controller function or mapped address was accessed at runtime.

## Evidence sources

- Selected archive extracted at `/tmp/c3_btdm_extract`; archive SHA-256 is recorded in `findings.md`.
- Disassembly/relocations: `/tmp/c3cis/emi.dis`, generated from `emi.o` with ESP RISC-V binutils 14.2.0.
- Platform table relocations: `/tmp/c3_btdm_extract/plf_funcs.o`.
- ROM: C3 revision 3 ELF `/Users/jankawulok/.espressif/tools/esp-rom-elfs/20241011/esp32c3_rev3_rom.elf`.
- The ROM symbol `em_base_reg_lut` is at `0x3ff1f518`; dump covers 51 four-byte entries (mapping indices 0..50). Each entry's byte `+0` is used as a base-register selector and its halfword `+2` as a region offset.

## Offset translation

`plf_funcs.o` relocation `+0xbc` resolves `r_plf_funcs_p+188` to archive `r_emi_get_mem_addr_by_offset`; rev3 ROM stub `0x40000ccc` reaches body `0x40006976`.

Raw entry flow:

1. Input `a0` is retained as the requested byte offset; mapping index is `a0 >> 10`.
2. Index selects LUT entry `em_base_reg_lut + 4*index`. The selector byte chooses a register from the base-register block beginning at MMIO `0x60031204` (later selectors use subsequent register blocks); halfword `+2` is read as the region-relative offset.
3. The body checks index limits and compares the runtime register-derived base with the LUT offset. Error branches call platform callback slots; exact logging/assert meaning is unknown.
4. Return is formed as `0x3fc00000 + ((base_register_word << 2) & 0x000ffffc) + (a0 - lut_offset)`.

Callsites pass `0`, `0x400`, `0x1000`, and `0x1400`, all as offsets. The output is a derived pointer. A return value in the `0x3fc00000` range does not show application ownership or a safe read/write window.

The ROM LUT entries give this raw correspondence:

| Input offset | LUT index (`offset >> 10`) | Register selector (entry byte `+0`) | LUT offset (entry halfword `+2`) |
|---:|---:|---:|---:|
| `0x0000` | 0 | 0 | `0x0000` |
| `0x0400` | 1 | 1 | `0x0400` |
| `0x1000` | 4 | 3 | `0x1000` |
| `0x1400` | 5 | 4 | `0x1400` |

These inputs therefore select four distinct EMI base-register slots and have zero residual offset after the body's subtraction. The table establishes the selector mapping only; it does not name or assign semantic roles to those windows.

## Initialization

`r_emi_init` calls platform-table slot `+0xa8`, relocation-confirmed as `r_emi_em_base_init`, and then `+0xac`, `r_emi_em_base_reg_show`. The initializer obtains several zeroed blocks through `r_osi_funcs_p+120`, writes values into EMI/baseband MMIO beginning at `0x60031204` and continuing through `0x60031248`, sets corresponding enable bits at `0x600314c4`, and fills additional indexed register ranges. The allocator object layouts, exact size purpose, upstream configuration source, and protocol meanings of the written registers are not recovered.

`r_emi_em_base_init` has multiple allocation-failure exits; observed code routes failures to `r_emi_em_base_deinit`. Calling init independently could allocate, modify MMIO, enable controller mappings, or tear down state. It is not an application initialization API.

Several requested allocation sizes line up arithmetically with LLD record accesses for the corresponding selectors. The initialization calls and LLD consumers are independent machine-code evidence; this is not proof of higher-level record semantics:

| Offset / selector | Init allocation size | Observed LLD access | Arithmetic relationship |
|---|---:|---|---|
| `0x0000` / register selector 0 | 328 bytes | `r_rw_v9_init_em_radio_table` repeatedly translates offset zero and writes fixed 32-bit values at offsets `0..64` in the returned region. | At least 68 bytes of a 328-byte region are explicitly initialized by this producer. The table's actual radio-field meanings are UNKNOWN; its symbol name is a hint only. |
| `0x0400` / register selector 1 | 1080 bytes | `r_lld_con_rx` computes connection-index `*90 + 80` and reads a halfword through translated offset `0x0400`. | 1080 = 12 * 90. Extent/ownership likely tied to the 90-byte per-connection area; maximum valid index is not established. |
| `0x1000` / register selector 3 | 200 bytes | `r_lld_con_rx` selects `p_lld_env+216`, multiplies its byte value by 20, and accesses records at `+2/+4` through translated offset `0x1000`. | 200 = 10 * 20. This matches ten 20-byte records if the selector range is 0..9; the range is not established here. |
| `0x1400` / register selector 4 | 1260 bytes | ACL TX routines select 14-byte records through translated offset `0x1400`, using an activity-derived index formed with multiplier 9. | 1260 = 90 * 14. This matches 90 records; the highest valid activity/index is not established here. |

The pairing above is **LIKELY** as an extent/layout relationship based on exact offsets and sizes, not a decoded field contract. The LLD code is ACL-specific. These allocations do not establish spare capacity or an independent CIS-compatible event region.

The RX buffer allocation routines also demonstrate controller use of translated offsets: they pop a buffer object from an internal free list, read its halfword at `+4`, and pass that value through `r_emi_get_mem_addr_by_offset` to validate/resolve the mapping before returning the raw offset. The ISR variant follows the same pattern. This is controller-owned buffer-pool handling and does not accept a caller-supplied arbitrary payload pointer. See the buffer lifecycle section in `acl_lifecycle.md`.

### Shared selector-zero base: unresolved overlay/lifecycle

Two independent archive paths call the offset translator with `a0=0`:

- `r_rw_v9_init_em_radio_table` writes 32-bit constants at offsets `0, 4, ..., 64` relative to the returned address.
- `r_sch_prog_init` translates zero for each slot from 0 through 15, adds `16 * slot`, reads the first halfword, clears bits 3..5 (`mask 0xffc7`), and sets those bits to `0b011` (`0x18`). `r_sch_prog_push` later translates zero, adds `16 * queue_slot`, and accesses the same 16-byte-stride records.

For an unchanged selector-zero base register, these are overlapping byte ranges, not two proven independent buffers. At overlapping positions `0,16,32,48,64`, scheduler init changes only bits 3..5 of the low halfword and preserves all other bits from the radio-table dword. The module table installs `r_rw_v9_init_em_radio_table` at `+0x1bc`; the IP table installs `r_sch_prog_init` at `+0x6c4`. No direct archive call between them or common initialization-order producer has been recovered, and the static call chain does not establish their execution order. Whether the preserved radio-table bits and scheduler status occupy intentionally shared words, whether the mapping is replaced between phases, or whether another lifecycle transition explains the overlap is UNKNOWN. Preserve this as a concrete alias/lifecycle question; do not treat selector-zero storage as disposable test scratch or write it independently.

## Mapping allocation/free flow

The functions below are controller-internal evidence only. No source prototypes are added.

| Function | Observed input/data flow | Observed state changes | Confidence / unresolved |
|---|---|---|---|
| `r_emi_alloc_em_mapping_by_offset` | `a0` is passed to platform slot `+0xb8` (`r_emi_get_em_mapping_idx_by_offset`); `a1` is saved and passed to `r_osi_funcs_p+120`. | Selects one of the allocation-bit MMIO words at `0x600312c4`, `0x600312c8`, or `0x60031300`; checks a selected bit and the low 18 bits of the indexed base register; on the successful path stores a pointer-derived base into that register and sets the bit. Observed status values include `0` on successful setup, `7` on allocator failure, and `31` on a rejected/already-occupied path. | Register/data flow CONFIRMED. Input `a1` likely allocation size by allocator call, but exact contract UNKNOWN. Status meanings beyond branch context LIKELY. Not app-safe. |
| `r_emi_overwrite_em_mapping_by_offset` | Calls `r_osi_funcs_p+120` with input `a1`, then passes input `a0` to `r_plf_funcs_p+184` (mapping-index getter). | Replaces the pointer-derived base bits in the indexed register and sets its allocation bit. Returns observed `0` on successful write, `7` if allocation returns null. | Raw flow CONFIRMED; exact ownership and status contract UNKNOWN. Not app-safe. |
| `r_emi_free_em_mapping_by_offset` | Passes input `a0` to mapping-index getter. | Checks allocation bit, derives a pointer from selected register, clears allocation bit, calls `r_osi_funcs_p+124` with that pointer, then clears the register's encoded base bits. | Raw flow CONFIRMED; double-free/invalid-input behavior and return contract UNKNOWN. Not app-safe. |
| `emi_reset_em_mapping_by_offset` | Passes input `a0` to mapping-index getter. | If the allocation bit is set, clears it, obtains the encoded pointer, calls `r_osi_funcs_p+124`, and clears register base bits. | Raw flow CONFIRMED; exact reset ownership and return contract UNKNOWN. Not app-safe. |

`plf_funcs.o` places these routines in function-table entries `+0x9c` (allocate), `+0xb4` (free), `+0xb8` (mapping-index lookup), `+0xbc` (offset translation), and `+0xc4` (overwrite). An archive-wide undefined-symbol scan finds references to the allocation/free/overwrite/reset implementations only from `plf_funcs.o`'s table construction; no direct object-to-object callsite for the allocate/free/overwrite/reset functions was found in this archive scan. Indirect platform-table consumers remain to be checked. The mapper accesses the same mapping bitmap and base registers used by address translation. The scheduler's 16-, 14-, 20-, and 90-byte record strides are internal sub-layouts relative to translated offsets, not evidence that the corresponding allocated blocks can be repurposed.

## Next static checks

- Trace indirect consumers of the platform-table mapping lifecycle slots; the direct-symbol scan found no object-level lifecycle callers.
- The controller-entry, module-table, and IP-table call-chain pass did not recover the order between `r_rw_v9_init_em_radio_table` and `r_sch_prog_init`; there is no direct caller edge in the inspected archive path. Keep the selector-zero overlap unresolved and untouched.
- Continue searching lower packet/baseband consumers for independent access-address, CRC-init, channel, direction, and packet-buffer controls; current ACL path findings are in `baseband_controls.md`.
- Keep ACL runtime, scheduler insertion, and RF milestones closed until their stated connection and object-lifecycle gates pass.
