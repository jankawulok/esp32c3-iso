# Guarded scheduler IP route-image staging

2026-11-14. No native pointer publication, runtime table writes, device access,
flashing or callback invocation. All images are caller-owned ordinary RAM.

## Complete table extent

CONFIRMED original `ip_funcs.o` SHA256:
`35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f`.
GNU section headers give `.rodata.r_ip_funcs_ro` size0x9e4. The OBJECT symbol
`r_ip_funcs_ro` at section offset0 independently has size0x9e4. This is633
32-bit words, including opaque/trailing entries through byte0x9e3. The separate
`.rodata.r_cca_funcs_ro` is0x9c and is not part of this image.

The existing advisory scheduler-route snapshot reads only enough of the IP table
for its selected46routes through0x923. That range is NOT a complete cloning size.
Using it for publication would discard the remaining source entries. The new
image extent is pinned to the full original symbol/section, not inferred from
last known scheduler symbol or last nonzero relocation.

Artifact maps/disassembly are under `/private/tmp/c3-global-scheduler-audit`,
outside Git. Initializer relocations establish positions and names, not installed
runtime values or callback ABI. SDK/library pin and live source identity still
require independent proof before any native installer can use a staged image.

## Exact whitelist and preserved routes

Original R_RISCV_32 relocations establish34replaceable scheduler slots:

- Arbiter6a0,6a4,6a8,6ac,6b0,6b4,6b8,6bc.
- Planner6d8,6dc,6e0,6e4,6e8,6ec,6f0,6f4,6f8,6fc.
- Alarm700,704,708,70c,710.
- Slice714,718,71c,720,724,728,72c,730.
- Scheduler hooks860(arbiter insertion),864(planner offset request).
- Patched planner conflict entry908.

The image builder does not permit changing any other entry. In particular,
native programmer routes6c0..6d4, BLE/BT push7a8/7ac, programmer reset/end
helpers8fc/900/904, programmer state920, LLD scan restart42c, other LLD/LLC/
PHY/control entries, holes and trailing data all retain exact source values.
This matches the intended preservation of native programmer/baseband/LLD code;
being named r_sch_* does not automatically authorize replacing a programmer slot.

Every requested patch supplies the byte offset, independently observed expected
original and desired replacement raw32-bit target. The original must match the
supplied stable source and be nonzero/even; replacement must be nonzero/even and
change that value. This rejects identity forwarding as replacement coverage,
partial initialization zeros, duplicate slots, unaligned/unknown offsets and
changes outside the whitelist. It does not establish an executable address,
correct C3 code, compatible ABI, cache/IRAM residency or execution permission.

## Builder, manifest and verifier

`c3_sched_route_image_build` requires an exact633-word stable input and disjoint
aligned image/manifest/patch storage. All fallible validation occurs before the
first output store. It copies every source word, applies only validated patches,
and emits a manifest containing replaced/missing masks, bytes and preserved-word
count. Zero-patch and partial images are allowed; their manifest explicitly
reports incomplete34-route coverage. Missing hooks/initializers also prevent
full coverage. Source/outputs remain unchanged on refusal.

`c3_sched_route_image_verify` independently recomputes changed offsets across
all633words and checks manifest consistency. A changed programmer, LLD or opaque
word fails even if manifest claims full replacement. Odd/zero replacement targets
fail. Manifest counts/coverage cannot silently ignore a missing required route.
The verifier is not cryptographic authentication and assumes caller-owned stable
buffers; changing both a whitelisted target and its matching manifest does not
prove that target is safe or compatible.

**All-required-replaced is table coverage only.** It does not close global
scheduler readiness. A native installer must separately establish all raw entry
ABIs, direct-ROM/bypass coverage, original function-pointer contexts, producer
lifetime, timer/IRQ/alarm/sleep/coexistence ownership, persistent clone storage
and safe publication/retirement of the old table. It must also account for reset
paths that rewrite pointer routes. No field in this manifest supplies those
proofs. The modules table, native globals and actual `r_ip_funcs_p` are never
read or written by these functions.

## Validation and integration

Strict-warning ASan/UBSan focused test PASS. It checks full633-word preservation,
all34patches, partial/zero coverage, every preserved programmer/LLD example and
opaque tail, wrong extent, malformed/duplicate/unknown patches, wrong originals,
identity/null/odd targets, aliasing and unchanged outputs on late validation
failure. It also corrupts forbidden image entries and manifest counts to verify
rejection. Fixtures are synthetic, not a native capture.

Standalone pinned C3 GCC15.2 `-Os -march=rv32imc -mabi=ilp32 -Wall -Wextra
-Werror` compile PASS. No application integration, publication, hardware timing
or live table ABI test is claimed by those focused checks.

Component source: `c3_sched_route_image.c`. Host sources:
`tests/test_sched_route_image.c`, `c3_sched_route_image.c`. No dependencies.
The image itself is2532bytes; keep it in the owner's preallocated persistent
storage if a separately qualified installer later publishes it. Do not allocate
it on an ISR/task stack and retain the pointer after return.
