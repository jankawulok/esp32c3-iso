# Default-off native callback invocation seam

2026-11-14. The seam is implemented and compile-checked, but no callback was
executed and no native route was changed. Private component APIs only.

## Evidence-backed register contract

The original pinned rev3 ROM (SHA256 in `arbiter_timer_routing.md`) shows:

| Site | Callback target and argument |
|---|---|
|40030104..110 arbiter start|pop node into a0; target=node+24; store active pointer; indirect call keeps node in a0|
|40030198..19e cancellation|target=node+32; move popped node into a0; indirect call|
|4002f7c8..7ce alarm|target=node+8; move popped node into a0; indirect call|
|400305ee..5f4 planner notification|target=node+24; `lhu a0,20(node)`; indirect call|

Machine callback return registers are unused at these sites. This establishes
raw argument placement, not an original C prototype or a rule that callback
return proves no radio/programmer work. Planner notification must not reuse the
node-pointer convention. These are original disassembly observations; no new
REA/Ghidra decompilation result is claimed. Known provider/soft-float limits are
recorded in the existing reverse-engineering notes.

## Implementation

`c3_sched_callback_native` supplies four explicit request domains: START, CANCEL,
ALARM and PLAN_TAG. Every request carries its independent generation/id and raw
target/argument. Pure shape validation rejects missing identity, odd PC, invalid
domain, null/misaligned node arguments, greater-than-RV32 arguments on host,
null alarm callback and greater-than16-bit planner tags. Shape validity alone is
not executable-address, function-entry, allocation-lifetime or ABI proof.

`C3_CIS_RE_SCHED_NATIVE_CALLBACK` defaults OFF. In that build every invoke call
returns REFUSED without touching the command record or calling the verifier.
With it enabled, compile-time guards require32-bit C3 and minimum ECO3. The path
requires task context, component-owner epoch, non-busy/non-uncertain exclusive
command storage, executable/even target and DRAM prefix bounds for node domains.
The caller must supply `verify_context(context, request)`, a component-defined
read-only interface which independently checks exact selected identity/target/
argument, native source lifetime, controller initialization/awake state, actual
entry environment, route handover and serialization/task-call compatibility.
No verifier implementation is supplied by this module, and its boolean cannot
authenticate itself. In particular an executable address need not be a valid
function entry, and a DRAM prefix need not be a complete live native object.

The raw call uses a0 for the request argument and an indirect jalr through a
callee-saved register with explicit caller-saved register/memory clobbers. No
native target is cast to a guessed C function type. Request/gate are copied
before the verifier; owner epoch is rechecked before invocation. Busy state
rejects recursive dispatch while the verifier or callback is running. Null
start/cancel/planner targets produce SKIPPED after context verification; a null
alarm target refuses instead of reproducing the native alarm assertion.

After return, the seam increments its bounded return count. Changed owner epoch
or command invariants latch command uncertainty and report UNCONFIRMED. A trap
or non-return leaves the in-call record held. No callback lifetime, programmer
publication, queue retirement or backing reuse is inferred from RETURNED or
SKIPPED. The unified owner must independently capture those receipts and decide
completion. No retry/reset of an uncertain command is authorized.

The seam itself makes no native list, timer or environment writes; invoked native
code may. There is no IRQ masking, allocation or logging. It is not an installed
native dispatcher, and no player path invokes it. It is task-only: no native LLD
callback is assumed task-callable merely because its register ABI matches. Live
ISR execution, IRAM/cache closure, call depth/WCET, allocator side effects within
native code, entry context and hardware behavior remain unqualified. The
external verifier must refuse callbacks whose task execution has not been
independently justified. This limitation must not be hidden by setting a flag.

## Validation and integration

Host focused Clang strict-warning ASan/UBSan test passes for node/tag/domain/PC/
identity shape cases and disabled invocation preserving state without executing
the context verifier. The ON branch was separately compiled with the actual C3
diagnostic target flags, macro `C3_CIS_RE_SCHED_NATIVE_CALLBACK=1`, and minimum
revision3. GNU object inspection shows saved callee registers, argument loaded
into a0 followed by `jalr s1`, then post-state checks. Current local invocation
frame is80bytes in that compile; this excludes called frames and is not a stack
or WCET guarantee. No native function was executed in testing.

Parent integration needs:

- source `c3_sched_callback_native.c`;
- CMake option `C3_CIS_RE_SCHED_NATIVE_CALLBACK` default OFF, C3-only;
- host suite `tests/test_sched_callback_native.c` + `c3_sched_callback_native.c`;
- an independently verified context gate, actual route ownership, and separate
  pre/post queue capture in the owner's invocation driver before runtime use.

Compile artifacts/disassembly remain `/private/tmp/c3-callback-native-*` outside
Git. Do not flash/activate on the strength of compile or host test success.

## Copied-prefix operand verification — 2026-11-14

Added `c3_sched_callback_request_matches_snapshot`: a pure read-only matcher for
caller-copied stable evidence. START/CANCEL compare callback words+24/+32 and the
original node address; ALARM compares+8 and node; PLAN_TAG compares+24 and the
little-endian uint16 tag+20. It accepts unaligned snapshot buffers without casting
a native structure, refuses truncated prefixes, and never dereferences node_raw.
Offsets follow the original ROM call sites listed above.

This is one input to a future context verifier, not an implementation of live
ownership/lifetime/wake checks. The key is shape-checked but cannot be authenticated
from these raw native bytes. Matching a stale snapshot does not authorize a call.
No callback execution, route change or player integration was added.

Focused strict-warning ASan/UBSan tests cover all four domains, every truncated
length, operand mismatches, invalid node identity and null snapshot. Default-OFF
invocation tests remain unchanged. This helper has not been promoted to an ISR
service or used to bypass the required external context verifier.

## Component callback ownership verifier — 2026-11-14

`c3_sched_callback_owner_matches` now connects the operand matcher to the unified
engine's current callback lifetime. It requires a valid nonfaulted engine during
an active driver invocation, both independently supplied timer-owner epochs and
component ownership. START/CANCEL resolve the exact retained admission key,
current effective timing and bridge callback selection; ALARM resolves the
separate live popped-alarm identity and cookie. Only then are target/argument
operands compared with caller-copied native bytes. Planner callbacks deliberately
refuse because their lifecycle is separate from engine event/alarm invocation.

The helper reads component records and copied bytes only. It does not mutate
state, dereference native pointers, allocate, log or invoke a callback. It is a
task/offline helper, not an ISR-qualified context verifier. It authenticates
component identity/ownership consistency, not the producer's original allocation
or its complete LLD backing. A caller must still independently capture a stable
live snapshot, verify producer-specific backing and entry environment, establish
controller awake/lifetime and native route ownership, and collect programmer
publication/retirement receipts. No boolean or matching software epoch proves
those hardware/native facts.

The existing engine fixture checks START across all modeled activity families,
CANCEL and ALARM inside actual modeled driver dispatch. Negative cases cover
wrong HS/HUS epochs, wrong identity/target, changed snapshot and calls outside
dispatch. Focused strict-warning ASan/UBSan engine tests pass. The first target
compile found misleading indentation in a two-statement line; it was split
without behavioral change before rebuilding. No native callback was executed.

### Native geometry and ACL source agreement — 2026-11-14

The engine owner check now requires copied common-prefix start time, duration and
priority to equal current committed geometry. This refuses stale node fields after
an unapplied retry writeback. Additional ACL-specific source/programmer checks and
original cleanup ordering are documented in [scheduler_acl_source.md](scheduler_acl_source.md).
They remain consistency evidence, not a replacement for protected native lifetime,
backing, awake state or entry-context verification.
