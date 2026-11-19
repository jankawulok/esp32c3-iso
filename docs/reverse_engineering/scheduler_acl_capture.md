# Native ACL capture candidate and separate allocation epoch

2026-11-14. No flash, device/serial access, live capture, native callback invocation
or scheduler route installation. The feature defaults OFF.

## What changed

`c3_sched_acl_capture_native_prepare` is a task-only constructor for a fixed DRAM
capture context. It uses the existing task identity observer to establish the
single-ACL binding and records a separate allocation/cleanup epoch. It verifies
same-image expected ACL start/cancel/frame targets, both engine timer-owner
bindings and exact installed constructor/cleanup wrappers. Native source tables,
SDK mapper/options getter identities, manager count and mapped radio/hardware
addresses must agree. It binds once; it does not transfer controller ownership.

`c3_sched_acl_capture_native_read` is an explicit ISR-only, MIE-clear candidate.
It copies the156-byte ACL environment,90-byte radio record,259-byte software
queue and256-byte hardware queue into fixed storage, repeats those reads with
an I/O fence, and refuses inconsistent copies. Manager/link/list metadata is
sampled in the same externally serialized scope. It then samples controller
time through the existing guarded ISR clock and checks the current engine ACL
callback identity, current geometry and raw source operands.

Output commits only on success. A failed read may change private scratch but
preserves the caller's output. Inconsistent data or a temporarily busy broad
observer can be retried while the same independently qualified scope remains
valid. Binding, route, timer-owner or allocation-lifetime changes latch terminal
uncertainty. There is no context reset/force-rebind API.

The capture does not call an LLD callback, program/retire a descriptor, acknowledge
an IRQ, allocate/log, or install a route. Its native calls are the original SDK
options getter, EM mapper and controller clock reader. The clock uses its native
capture mechanism; no new RF/PHY/scheduler register writes are introduced.

## Why two epoch domains

The previous broad epoch invalidates observations during event/frame and arbiter
operations. It also changes on lifecycle operations. It cannot serve as an
allocation-only binding ticket: every ordinary frame would invalidate a long-
lived capture context.

A separate4-byte `c3_acl_epoch_t` now tracks construction/cleanup only. The existing
opt-in lifecycle wrappers bracket BOTH domains. Frame/arbiter activity changes
only the broad domain. Preparation binds the allocation ticket; each read needs
that ticket unchanged and a fresh quiescent broad ticket unchanged throughout
its capture. Nested lifecycle calls and observer faults retain the prior epoch
module's no-wrap/sticky-fault behavior.

These counters remain observations, not allocation locks or authorization. The
installed-route checks improve coverage for the pinned linker-visible paths;
they do not exclude literal-ROM bypasses, unexpected runtime overrides or reset/
deinit paths that free/reinitialize state outside the observed lifecycle hooks.
A controller reset must invalidate the external owner/context before reuse.

## Evidence behind native reads

Pinned IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`;
ROM SHA256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Last tested hardware elsewhere is C3rev0.4; no new chip query here.

CONFIRMED original instruction/relocation evidence:

- The156-byte allocation, node fields, link byte142 and90-byte radio stride are
  recorded in scheduler_acl_source.md. No native C layout is declared.
- `plf_funcs.o`+38 identifies `r_sdk_config_get_opts`, SDK thunk40001578, body
  40031464. The body returns the SDK options pointer in a0 and consumes no input.
  Manager scanning consumes options byte13 as its count.
- `plf_funcs.o`+bc identifies `r_emi_get_mem_addr_by_offset`, SDK thunk40000ccc,
  body40006976. It consumes a byte offset in a0 and returns the mapped address
  in a0. The candidate uses only offsets0 and400+90*ID, with ID<count<=10.
- Native manager scanning uses p_llm_env+8, stride68 and state byte64. The
  candidate reads those previously recovered fields; it does not use an
  allocator/free getter or infer a live lease from a free-looking state.
- Constructor/cleanup slots+320/+3b0/+890 are checked against the compiled epoch
  wrappers. ACL callback slots+348/+33c/+358 must match independently expected
  same-image addresses. Mapper/options slots must match the SDK symbols.

All numeric addresses/offsets above are hexadecimal unless the prose explicitly
uses decimal byte counts. The source's scalar byte offsets use decimal constants.
Original ROM mapper error branches can call PLF assertion/reporting hooks. Those
paths are preserved, not qualified as harmless. Valid input offsets alone do not
prove controller wake state or mapping-register consistency.

## Copied-image decoder and data contract

`c3_sched_acl_capture_decode` is a pure shared decoder, exercised on host and used
by the native candidate. It derives timing, callbacks, link/event ID, AA/CRC,
radio identity and queue head fields from copied bytes. It ignores stale
metadata versions of those fields and clears uncollected occupancy-formula data.
Manager/address/list metadata still comes from the independently captured scope.
Invalid profile/clock/epoch/aliases preserve output. Bytes are assembled without
unaligned native word loads or structure casts.

Capture state on actual RV32 is1832 bytes; a returned image is904 bytes, all
caller-preallocated. No heap allocation occurs in preparation/capture. Context,
engine, prepared clock and output must be disjoint from protected native ranges;
outputs and request are checked for DRAM alignment/aliases before capture.
A local immutable request copy prevents scratch writes from changing the selected
request. No prepared native pointer is assumed alive solely because it is in DRAM.

## Build and placement evidence

`C3_CIS_RE_SCHED_ACL_CAPTURE=ON` requires C3, RT_CLOCK, RT_PLACEMENT,
ACL_EPOCH_OBSERVE and the existing ACL_IDENTITY_PROBE/task capture dependency.
All remain explicit opt-ins. An initial retained-link attempt found the missing
task-capture dependency; the CMake guard now rejects that incomplete combination.
No firmware behavior was involved in that build failure.

PASS: default normal/diagnostic C3 builds and separately enabled retained link.
The reader plus SDK critical-wrapper direct placement audit reaches74 ELF
functions/9754 summed function bytes, with six pinned ROM targets and no
unresolved indirect sites in that selected ELF graph. ROM internals are not
traversed by the generic audit; original getter/mapper branches were inspected
separately. This does not establish whole native callback closure.

Actual compiler own frames: reader80B, output guard176B, pure decoder192B and
task-only preparation288B. These are individual frames, not a combined ISR stack
bound. No ISR stack increase was made. ROM polling/mapping latency, assertion
paths, cache/data residency and worst-case capture cost need hardware work.

PASS: focused strict-warning ASan/UBSan lifecycle, decoder/native-OFF, engine and
ACL-source tests; full host gate.6250 copied-image ID/fine cases exercise decoder
fields, stale metadata, malformed source/clock/epoch and failure preservation.
Lifecycle tests confirm that ordinary frame observations preserve the allocation
ticket while nested construction/cleanup invalidate it. OFF calls preserve
context/output and invoke no native code. Enabled native reads have NOT run.

Artifacts under `/private/tmp/c3-acl-native-capture-*` and
`/private/tmp/c3-native-capture-*`, outside Git. No crash/assert/reset test performed.

## Remaining integration gates

UNKNOWN: actual native entry/wake ownership and bypass-free lifecycle coverage;
complete controller reset/deinit handling; backing leases and independent queue
publication/retirement; native callback invocation/IRAM/WCET; combined ISR stack;
sleep/coexistence handover. Double sampling does not freeze hardware or prove
future stability. An enabled controller and matching epochs do not prove awake
state or a valid native entry context.

No application or entry shim calls this reader. Next compose it with a bounded
ISR callback driver and native dispatcher entry, preserving exact queue receipts
and post-start kick/skip handling. Activation still requires those independent
runtime gates; the existing player uses its prior path.
