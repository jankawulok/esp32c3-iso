# Native planner query codec and caller-owned staging

2026-11-14. Implemented `c3_sched_plan_native` as a component-only codec/staging
seam. It executes no native function, dereferences no captured native address,
changes no controller route/list/global, and cannot write the original captured
query ranges. All structures and operation enums here are ours, not recovered
native C ABI declarations. Original artifact identity and instruction source are
in `planner_scheduler.md`.

## Recovered query accesses

| Operation | Proven accesses / outputs |
|---|---|
|interval, ROM400304ac..52a|a0 query: minimum+0, maximum+4, tag halfword+16, quantum byte+18; writes selected interval+20|
|request, ROM40030610..666|calls interval selection, then offset search with secondary1; retries secondary0 on nonzero result if word+8<word+12|
|offset search, ROM40030296..4aa|a0=0; a2 query; selected interval+20; width+12 for nonzero a1, else+8; tag halfword+16; parity byte+19; success writes offsets+24/+28|
|offset check, same function|a0=1; a3 compact check buffer; period+0, width+4, offset+8, tag halfword+12; no query writes|
|position range, ROM4003067e..7ac|a0 tag input, a1 raw scan mode, a2 period, a3 width, a4 pointer to low halfword, a5 pointer to high halfword; conditional endpoint writes|

The offset-check minimum is14bytes, not the32-byte search query. The native set
caller uses a16-byte stack allocation but only initializes/reads a halfword at
+12; the codec does not fabricate semantic fields at+14/+15. Interval prefix is
24bytes including its output word, search/request32bytes. Position input is OUR
4-byte concatenation of independently captured little-endian low/high halfwords;
no claim is made that native endpoints are contiguous or a native C structure.

The adapter takes six raw uintptr register snapshots and two captured32-bit
source origins. Every register must fit RV32 BEFORE narrowing. Selected pointer
register must match the supplied source origin; unselected search/check pointer
must be0 in this supported seam. Search mode must be exactly0 or1; raw0x101 is
not silently narrowed to check mode. Full nonzero32-bit secondary values such
as256 preserve native alternate-width behavior rather than being truncated to
one byte. Position period/width/tag inputs must fit the documented16-bit core
subset before casting; scan mode remains32bits. Original source ranges must
have required alignment and cannot wrap the32-bit address space. Position's two
halfword sources must not overlap. These guards do not prove DRAM access or node
lifetime; no captured address is dereferenced.

## Default-hook witness

Archive offset request invokes IP+864 at entry and ordinary exit; the detailed
machine argument contract is recorded in `planner_scheduler.md`. It can override
status and behavior. Therefore REQUEST/SEARCH/CHECK refuse unless supplied
snapshot evidence identifies the installed target with the captured body origin
and exact canonical four bytes `01 45 82 80` (`li a0,0; ret`). Nonzero even target
identity must fit RV32. This matches the pinned default hook body and only
implements that default path. A thunk, different body, missing snapshot or
unknown override refuses BEFORE model mutation; no hook is called or silently
ignored. Interval-only and position entries do not invoke this offset hook and
do not require the witness.

This is caller-supplied stable evidence, not an authentication mechanism or an
actual installed-route lease. Runtime code must independently prove the code
snapshot belongs to the currently installed hook, preserve exclusive access and
reject hook/route changes. Original-ROM entry compatibility remains a separate
routing decision; this adapter does not assume a default archive hook is present
merely from symbol names.

## Staging and byte masks

`c3_sched_plan_native_stage` first validates all shapes, origins, evidence and
alias constraints. It then uses the component planner algorithms. On true,
model coarse-time-bit/wrap updates can be committed even for a nonzero native
status, matching the core contract. Output captures source/result model
revision/generation, original bytes, proposed bytes and a constrained byte mask.
False preserves model/output; scratch workspaces can change.

- Interval writes only bytes20..23.
- Request always stages selected interval20..23; it stages24..31 only when the
  final offset result succeeds. Failure preserves old offset output bytes.
- Offset search stages24..31 only on success.
- Offset check stages no query writes.
- Position stages the four concatenated endpoint bytes only when the core says
  the native endpoint-write path occurred, including the applicable status3 path.

Unrelated fields and unknown bytes are preserved. Conflict result identity is
retained separately as component id/cookie, not a native pointer global or HCI
mapping. REQUEST preserves the max-to-min-width fallback result metadata.

`apply_copy` works only on caller-owned RAM copies. It checks current model
revision/generation, exact expected bytes, format/length, supported raw statuses,
allowed mask and unchanged bytes outside the mask. Captured original source
ranges are refused BEFORE any buffer dereference; tests can safely pass their
unmapped synthetic addresses to confirm this ordering. Every refusal precedes
first write. Changed expected bytes, stale model revisions or mask corruption
cannot partially apply. This is not native query writeback, publication or radio
admission permission. If staging already updated model phase and applying a copy
fails, retain state and investigate; do not fall back to native calls or clear
ownership automatically.

## Validation and remaining work

Strict-warning Clang ASan/UBSan tests PASS for32-/24-/14-byte query distinctions,
raw-mode/high-register refusal, full secondary flag256, default-hook body refusal,
interval-only no-hook entry, successful request fallback, failed request output
mask, conflict id/tag-independent query check, position endpoint translation,
forbidden original source pointers, copied-byte/mask mismatch and output/model
retention. New source compiles with pinned C3 GCC15.2 -Os/rv32imc/ilp32 strict
warnings; local frames304bytes for stage and64for apply-copy. These exclude callees,
helpers and preemption and are NOT ISR/task-stack/WCET qualification.

Remaining: actual native register/query capture, live source lifetime/DRAM and
serialization proof, installed-hook evidence capture, native original-query
writeback, callback/global conflict lifetime, owner/IRQ/route integration and
hardware qualification. Core unsupported budgets/overflow/mode domains remain
unsupported; codec refusal is not a native raw conflict status. No device read,
controller mutation, firmware flash or native scheduler execution occurred.
