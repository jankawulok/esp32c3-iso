# Bluetooth IP identity

Read-only investigation, 2026-10-20. No firmware or hardware changes.

## Conclusion

**LIKELY, high confidence:** C3 controller/baseband belongs to the CEVA
RivieraWaves Bluetooth IP lineage, with Espressif integration and modifications.
Exact licensed RTL product, release and hardware configuration are **UNKNOWN**.
This is not evidence of dormant native ISO support.

## Evidence and limits

- **CONFIRMED, public vendor statement:** CEVA's 2016 announcement explicitly
  identifies RivieraWaves Bluetooth dual-mode technology in the original ESP32.
  It does not identify the C3's exact core:
  https://www.prnewswire.com/news-releases/espressif-licenses-and-deploys-ceva-bluetooth-in-esp32-iot-chip-300351127.html
- **CONFIRMED, local C3 source:** IDF
  `components/soc/esp32c3/include/soc/interrupts.h` declares RWBT/RWBLE interrupt
  and NMI sources. The C3 interrupt register header has RWBLE mapping registers.
  Names support lineage; they do not identify silicon revision.
- **CONFIRMED, local artifact inventory:** C3 `libbtdm_app.a` contains `rwble.c`,
  `r_rwble_init`, `r_rwble_isr_hw_fixed`, RWIP, LLD and scheduler functions.
  Existing callsite/disassembly evidence in `controller_abi.md` and
  `scheduler_layout.md` establishes a controller clock and hardware event table
  architecture, beyond symbol-name hints alone.
- Archive SHA256:
  `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
  Inspected through bounded `strings` search; no explicit RivieraWaves/CEVA
  copyright or exact IP version was found in that search. Absence is not proof
  of absence elsewhere.
- No fresh REA decompilation was performed for this identification. Existing
  disassembly findings and direct artifact/source inspection were sufficient
  for a qualified lineage conclusion; there are no new REA Evidence IDs.

## Practical use

Compare legitimate public implementations from this family by register field
semantics, event-table state transitions and scheduler behavior. Do not copy
addresses, structures or global stop operations across SoCs. Firmware ancestry
does not prove identical RTL, ISO hardware or feature-enablement bits.

Follow-up recovered the C3 native compatibility check at `0x60031004`, expected
word `0x09001b00`; field encoding and equivalent H4 identity remain unknown.
See [native hardware checks](hardware_version_check.md) for exact instructions,
artifact hashes and the bounded H4 search. Do not equate an HCI Bluetooth
version with the RTL release.
