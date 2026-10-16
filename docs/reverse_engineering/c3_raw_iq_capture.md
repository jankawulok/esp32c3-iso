# ESPARGOS C3 raw-I/Q diagnostic lead

Inspected 2026-10-16, read-only. Upstream commit:
`e2b35dc593a378e4c5eb69cb8db59313117c9838`.
[Receiver](https://github.com/ESPARGOS/esp-sdr/blob/e2b35dc593a378e4c5eb69cb8db59313117c9838/main/targets/esp32c3/receiver.c),
[SRAM guards](https://github.com/ESPARGOS/esp-sdr/blob/e2b35dc593a378e4c5eb69cb8db59313117c9838/main/targets/esp32c3/sram_guard.ld),
[README](https://github.com/ESPARGOS/esp-sdr/blob/e2b35dc593a378e4c5eb69cb8db59313117c9838/README.md).

## External evidence, not locally executed

The receiver configures a raw I/Q snapshot, then transfers samples over serial.
It reserves `0x3fca0000..0x3fcc0000`, captures into `0x3fcb0000`, and limits a
burst to16380 words. The control sequence touches `0x60033d5c`, sample-routing
address `0x60033d90` and SRAM ownership `0x600c1020`; individual undocumented
field meanings remain external hypotheses until recovered locally. Two10-bit
components occupy each sample word. The linker guards protect the bank's data
and IRAM aliases. Preparation changes tuning, receiver power/clocks and gain.
The project advertises C3 snapshots at80MS/s, with gaps between transfers, not
continuous capture. Its C3 SDK pin is25fe69f946311abdaf9ad56591f25fedbc20ac98.

## Independent comparison with our pinned SDK/build

CONFIRMED by read-only `ar`/`nm`/`objdump`: our C3 `librftest.a:mac_common.o`
contains `adctrig`, whose disassembly accesses `0x60033d5c`, `0x600c1020` and
loads the `0x3fcb0000` bank address. This corroborates a local RF-test capture
path; no ABI prototype or complete register description is established here.
No undocumented function was called and no MMIO or analog register was written.

CONFIRMED by our player link map: `_bss_end=0x3fcb1950` and
`_bt_controller_common_end=0x3fcb194c`. The proposed capture bank overlaps linked
application/controller data. Dropping capture writes into the player would
corrupt live state. A separate diagnostic build must reserve/protect that bank
and re-evaluate its actual linked memory usage.

Calculation:16380/80000000 gives204.75us per maximum snapshot. Our100-byte
unencrypted2M PDU airtime is444us, so one such snapshot cannot contain that entire
PDU at this rate. Partial-packet/arrival/energy diagnostics remain plausible;
full-packet demodulation or lower-rate capture needs separate evidence.

LIKELY uses: investigate channel-dependent energy, tuning/frequency offsets,
interference or arrival phase with a controlled source. UNKNOWN: BLE-mode capture
compatibility, exact timestamp reference, trigger latency, concurrent controller
ownership and continuous operation. Nothing here supplies ISO header handling,
channel hopping, BIG synchronization or a smaller scheduler reservation.

Recommended scope: isolated diagnostic firmware or a second C3, source-off first,
then a controlled nRF source. Recover local register/ABI semantics and memory
ownership before any experiment. This is not part of the installed audio path.
No SDR code copied, built or flashed; the current speaker is unchanged.

Source SHA256:
- Receiver:6919429d4525df8179ca7dc41c7dec6ebb201c6fe5d88258287dcfecaa7d683a.
- Guard:8db6e7d3d03c1b728be73fd5aa14672c81661644a367921e952a5ccd9836ecf5.
