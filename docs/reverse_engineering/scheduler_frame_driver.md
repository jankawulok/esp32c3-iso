# Completion callback driver and native adapter

2026-11-15. Software implementation/build evidence is CONFIRMED. Native
execution, installation, timing, stack depth and hardware behavior are UNKNOWN.
Nothing flashed, no device opened, no controller route changed.

## Evidence and ABI boundary

Pinned IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller archive
SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Archive member/hash and ROM identities are recorded in
[scheduler_kick_service.md](scheduler_kick_service.md).

Original sch_prog.o end-handler offsets +96..a2 load queued token into a1,
queued coarse time into a0 and the state-derived status into a2, then call the
queued target. Hardware states 3/4/5 produce completion statuses 0/1/0.
Skip +b6..c0 passes the same queued operands with status4. Retirement happens
only after that call returns. Packet statuses2/3 are excluded from this driver.
No native C function prototype, return type or new descriptor layout is inferred.

REA open_binary was attempted against the extracted member. It refused: its
configured JDK path does not exist, and its RISC-V lane requires a fixed-address
ET_EXEC rather than this relocatable member. Continued with the original GNU
instruction/relocation disassembly, not a claimed Ghidra decompilation.

## Component driver

`c3_sched_frame_run` takes preallocated command/snapshot storage, engine, selected
slot/status and component-owned capture/invocation services. It captures the full
known software queue, opens the exact held-lease scope, invokes one callback,
captures again and closes only on an unchanged queue, exact ticket/epochs and
confirmed return. Source lifetime, native exclusion and capture authenticity
remain independent requirements. Services must obey their read-only capture and
context contracts; a caller-supplied boolean cannot establish exclusivity.

A null target is refused, consistent with the current programmer ledger's
non-null lease contract. It is not silently treated as a native null-slot path.
The driver permits admission/removal reentry but rejects nested dispatch and
retirement. Changed queue/epoch, failed capture/return or command corruption
faults and retains the scope/lease. Command uncertainty is sticky.

A new 16-bit engine completion-claim mask prevents invoking the same physical
lease twice, including after a different slot completes. Set at scope begin;
callback return never clears it. Only exact programmer pop/skip retirement clears
the selected bit. It is not an elapsed-time guard and cannot authorize reuse.

## Default-off native candidate

`C3_CIS_RE_SCHED_RT_FRAME` requires ESP32-C3, ECO3+, RT placement and RT clock.
`c3_sched_frame_native_invoke` fits the component invocation service signature.
It requires an existing exact scope, ISR/MIE-clear clock context, both owner
bindings, disjoint DRAM records, IRAM/ROM target and verifier, and a separately
supplied read-only native verifier. That verifier must prove source/backing,
function entry, route exclusion, controller initialized/awake state and native
lifetime; no implementation is installed automatically.

The adapter copies the request/binding, rechecks after verification, then uses
raw a0/a1/a2 and indirect jalr through a callee-saved register. No return register
is interpreted. Return confirms only machine return. The outer driver still
captures/validates scope closure and a later retirement receipt still releases
the physical lease. It neither clears the kick flag nor calls native skip nor
writes native software/hardware queue state. OFF returns REFUSED without reading
the context or executing the verifier. No player path calls this candidate.

## Validation

PASS: focused strict-warning Clang ASan/UBSan engine tests and complete receiver
host gate. Driver cases cover statuses0/1/4, all16 ring positions, wraparound,
separate pop/skip retirement, same-cookie successor admission while the old lease
is held, repeated/overlapping callbacks, failures before/after invocation,
queue/epoch/request changes, null targets and disabled native invocation.
Interleaved two-slot scope completion cannot re-enable the earlier held lease.

PASS: normal, diagnostic and enabled retained-symbol C3 builds. Linked enabled
ELF SHA256 `7eb9c61832080c41d4e3c0ae9df302ea256be1ba128fb24f30c03767cafdbf14`.
GNU linked disassembly confirms loads into a0/a1/a2 then `jalr s1`.
Direct placement audit reaches52 ELF functions (8154 summed function bytes) and
pinned ROM memset, with no direct placement failures. FIVE indirect call sites
remain unresolved: two captures, invocation service, verifier and native target.
This graph is NOT fully closed or ISR-qualified. Data residency and native/ROM
transitive behavior also remain unqualified.

Actual RV32 sizes: engine10112B, preallocated command572B, native context24B.
Own compiler-reported frames: driver208B, request matcher96B, native adapter96B,
native ready32B. These are separate frames, not combined stack/WCET bounds.
Artifacts and logs are under `/private/tmp/c3-frame-*`, outside Git.

## Next experiment/work

Implement native exclusive capture plus exact per-retirement skip interception;
bind the independently verified source/route gate before activation. Aggregate
final queue images cannot substitute for each retirement boundary. Native list
publication, global handover and reset/sleep/coexistence remain further gates.
No radio/hardware limitation was established by this work.

## Retirement integration update — 2026-11-15

The command now remains pending through callback return and keeps its exact
lease/ticket until a separate per-entry receipt. Current command size is604B.
A read-only native capture candidate and command-bound retirement helper are
implemented; actual interception/verifier wiring remains pending. See
[capture and retirement](scheduler_program_capture.md) for current tests,
resource/placement measurements and limitations.
