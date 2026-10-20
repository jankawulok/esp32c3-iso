# Native hardware identification checks: C3 versus H4

2026-10-20; static, read-only. No flash, MMIO access or controller changes.

## Findings

| Finding | Classification |
|---|---|
| C3 initialization reads `0x60031004` and compares the entire word with `0x09001b00` | CONFIRMED, instructions and literal arithmetic |
| This is a hardware compatibility/version signature check | LIKELY, high confidence: fixed MMIO read, equality test and assertion on mismatch |
| Encoding as major/minor/build or product ID | UNKNOWN; do not decode the bytes as a version without independent evidence |
| C3 board actually returned that value in this investigation | UNKNOWN: no fresh runtime read performed |
| Equivalent H4 initialization ID register/value | UNKNOWN: not recovered in this bounded pass |
| H4 `0x20241029` is a hardware version | DISPROVEN for this callsite: checked against input configuration RAM |
| H4 `0x600c1004` is the C3 version register relocated | UNKNOWN; observed dump access does not establish equivalent semantics |

## C3: exact callsite and use

Archive `libbtdm_app.a`, member `lld.o`, section `.text.r_lld_core_init`:

```text
+0x396  lui  s1,0x60031       # s1 retained as MMIO base
...
+0x42a  lw   a5,0(s1)
+0x42c  lui  a1,0x9002
+0x430  addi a1,a1,-1280      # 0x09002000 - 0x500 = 0x09001b00
+0x434  ori  a5,a5,256
+0x438  sw   a5,0(s1)         # native initialization control write
+0x43a  lw   a5,4(s1)         # 0x60031004
+0x43c  beq  a5,a1,+0x456    # equality exits normally
+0x440  lw   a5,...          # r_plf_funcs_p
+0x444  lw   a0,4(s1)         # actual hardware word supplied to assertion
+0x44a  lw   a5,12(a5)       # platform assertion slot
+0x44c  li   a3,324
+0x450  ... a2 = "lld.c"
+0x454  jalr a5
```

No mask is applied to the checked word. It is not HCI version information or a
software compile-version string. The adjacent `0x60031000` is a control register
written by initialization; it must not be called the identification register.

Call-chain evidence: for a nonzero initialization argument,
`rwble.o:r_rwble_init+0x6a` loads IP table slot `+0x254`
(`r_lld_init`, confirmed relocation); `lld.o:r_lld_init+0x176` loads `+0x238`.
`ip_funcs.o` relocation at `0x238` names `r_lld_core_init`. Thus this check is
reachable through native initialization, rather than merely an unused helper.
This establishes static reachability, not a new runtime execution trace.

## H4 comparison and search boundary

Inspected both H4 controller archives with GNU RISC-V objdump 2.45 (`-dr`) and
nm. `libble_app.a:13.o:r_ble_controller_init` checks:

- `+0x0`: load input `a0+0`;
- `+0x4/+0xe`: construct `0x20241029`;
- `+0x14`: compare input value;
- `+0x12/+0x18..0x20`: compare input `a0+108` with `0x5a5aa5a5`.

These are configuration compatibility/magic checks. They do not read an MMIO
identity word. The compile-version accessors are also software identities.

H4 `libble_app.a:72.o:.iram1.6:r_ble_phy_hw_state_dump` explicitly traverses
`0x600c1000..0x600c13fc` at `+0x7c..0x94` and continues through the following
range at `+0x98..0xb0`. Consequently it can dump `0x600c1004`, but it does not
compare that address to a fixed version constant. The function also writes a
diagnostic selector at `0x600c11e8`: it was **not executed** and should not be
treated as a safe read-only probe just because its name says dump.

An offline direct-call inventory rooted at `r_ble_controller_init` covered 452
named functions and selected 55 MMIO-containing candidates for narrowing. It is
not a complete call graph: function pointers, callback tables, caller-provided
addresses and external ROM calls remain outside that traversal. Linear register
propagation was used only to find candidates; it produced false positives at
branch joins and is not ABI or register-identity evidence. The specific C3 and
H4 statements above were checked against their actual instruction sequences.
No H4 hardware-ID equality check was established. This is a bounded negative
result, not proof that H4 has no ID register.

## Artifact identity and reproducibility

IDF checkout: `fff9895c82d744c7237be8847347bdd1b07c6643` (working tree dirty).

| Input | SHA256 |
|---|---|
| C3 `libbtdm_app.a` | `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7` |
| extracted C3 `lld.o` | `02d41820ab522bf1c9472c30e7b9720e5d8f2d617b34c88265ddee7aea87d943` |
| extracted C3 `ip_funcs.o` | `35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f` |
| H4 `libble_app.a` | `1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6` |
| H4 `libbtdm_common.a` | `d0ea44fc63940082ccadba3321b54096495ddd16eb9a3cccd7640fec0eaecd2e` |

Reproduce with `ar p <archive> <member>`, `objdump -dr <member>` and
`readelf -rW ip_funcs.o`. Keep extracted blobs/disassemblies outside Git.
Temporary working exports are in `/tmp/c3-ip-identity` and are not durable inputs.
REA MCP tools are unavailable in this session; the previous native-provider
limitation remains. Direct disassembly was used, with no new REA Evidence IDs
or decompiler-derived prototypes.

## Implications and next experiment

The C3 compatibility signature is now recoverable without guessing an address.
It does not establish that C3 and H4 share identical RTL or latent ISO features.
Do not relocate C3 `+4` to H4 and assume equivalence.

Next: follow H4's indirect initialization tables and any ROM boundary to seek a
corresponding hardware check. Independently establish the C3 signature encoding
from legitimate public register definitions or another matching implementation.
A future C3 probe may record the single native-established address after normal
controller initialization; do not invoke initialization helpers or dump loops.
