# Programmer capture and per-entry retirement receipt

2026-11-15. CONFIRMED software/build/instruction evidence; native runtime remains
UNKNOWN. No flash, device access, route install, native callback/skip execution,
queue write, reset test or new chip revision read. Last previously tested silicon
is C3 revision0.4; this batch does not qualify it on hardware.

## Evidence reused

Pinned IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Fresh archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
The existing ACL capture and original sch_prog.o disassembly establish the
259-byte software prefix, 16 hardware slots at stride16, selected control
halfword at slot+0, and PLF+188 mapper. Offset0 goes through the exact linked
`r_emi_get_mem_addr_by_offset` symbol. No H4 address/layout is transplanted.
See [skip evidence](scheduler_kick_service.md) and
[frame ordering](scheduler_frame_successor.md). No new decompilation is claimed.

## Read-only capture candidate

`C3_CIS_RE_SCHED_PROGRAM_CAPTURE` defaults OFF and requires C3 RT clock/placement
and ECO3+. Task-only preparation validates the exact mapper/table before mapping
hardware, copies the independently handed-over clock binding and fixes context.
There is no arbitrary caller-supplied hardware-address or mapper adoption.

ISR/MIE-clear reading requires fixed DRAM state/output, owner/route bindings and
an independently qualified read-only context verifier. That verifier must prove
native producer exclusion, controller initialized/awake state and source/mapping
lifetime for the entire observation. Interrupt masking and equal images alone
cannot prove these properties or exclude ABA.

The reader takes two complete software259/hardware256 images, separated by an
I/O memory fence. Stable queue geometry and byte equality are required. It checks
binding/verifier around capture and rechecks the mapper result. A stable image
is not a physical backing lease or permission to invoke code. Binding/source
failure during a qualified read latches uncertainty; inconsistent images refuse.
False preserves external output; fixed scratch can change. OFF reads no native
memory, calls no verifier/mapper and preserves outputs/state.

The pure stable-image checker tests the same queue geometry and full copied-byte
agreement. The selected-control helper extracts the halfword only for a live
selected software slot. Neither guesses RF meanings or infers backing identity.
The frame capture service supplies the software image/exclusion result to the
existing component callback driver. Wiring the native verifier and actual entry
boundary is still required; no player/runtime caller or hook is installed.

## Command-bound retirement

`c3_sched_frame_run` now keeps command state pending after callback return. It
retains the exact held key/backing/token/coarse/target and completion ticket.
The command cannot dispatch another callback while pending. Its completed and
retired counters, as well as pending flag, are checked against unexpected changes.

`c3_sched_frame_retire` accepts a separately captured image immediately AFTER the
native per-entry invalidation/count/header update. The supplied selected hardware
halfword must have independently proven identity/time; skip requires state6.
End status0/1 requires the selected head pop. It validates original completion
serial/status/epochs against the engine, generation/claim and full held lease,
then uses the existing exact one-pop/one-skip observer and transactional ledger
receipt. Only success releases that selected lease/claim and makes the fixed
command reusable. This helper never writes native memory or calls skip.

A wrong or multi-entry final image, unconfirmed scope, changed owner epoch,
ticket, backing, target or hardware state faults while retaining ownership and
pending command. Null/no-pending/aliased calls refuse without a state change.
Successful return from the native callback cannot substitute for retirement.
An unrelated callback completing first invalidates the required immediate-boundary
ticket. A broad final snapshot after a multi-entry scan is insufficient.

## Validation and resource measurements

PASS: focused strict-warning Clang ASan/UBSan capture and engine tests, complete
receiver host gate, normal/diagnostic builds and enabled retained-symbol build.
Capture test mutates every one of259 software and256 hardware bytes separately;
checks all16 selected halfwords, invalid geometry, empty queue, aliases and OFF
state/output preservation. Engine cases cover all16 ring positions, statuses0/1/4,
wraparound, command reuse for a successor only AFTER retirement, wrong/stale
receipts and multi-entry aggregate rejection with both leases preserved.

Direct placement audit (retire/native read/native frame roots):85 ELF functions,
12160 summed function bytes, pinned ROM mapper and memset; no direct placement
failures. Two indirect context-verifier sites remain unresolved. NOT a complete
ISR/cache/data-residency, transitive native/ROM stack, timing or hardware proof.
This matches Espressif's requirement that IRAM safety includes indirect callees
and all accessed data, not just the top-level function:
[IRAM-safe handlers](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/system/intr_alloc.html#iram-safe-interrupt-handlers).

Enabled linked ELF SHA256:
`b25691fa81f1ef4063adf61f3c131ada3284de70556aae62aa2ce27614ba899c`.
Actual RV32 fixed sizes: capture context1096B, copied image515B, frame command604B.
Own compiler frames: capture reader96B, capture adapters16B, mapper16B,
retirement128B. These are separate function frames, not combined stack bounds.
Logs/build/size/audit artifacts remain `/private/tmp/c3-program-capture-*` outside Git.

## Remaining work and next experiment

Implement/install the exact per-entry native interception or owned skip/end body,
connect source/awake/exclusion verification, and route each boundary through this
capture/receipt path. Native list publication, global scheduler handover,
reset/sleep/coexistence and hardware qualification remain. No missing hardware
feature or intrinsic radio timing limit is established by this batch.
