# Programmer queue observation adapter

2026-11-14. Offline/caller-stabilized raw observations only. No live reads,
writes, callback execution, ISR logging or physical backing inference.

## Artifact evidence

Pinned archive original `sch_prog.o` SHA256:
`f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c`.
Read-only extracted object `/private/tmp/c3-program-observe-original.o` and
original ROM/disassembly stay outside Git. ROM/archive provenance is recorded
in `global_scheduler_resume.md`. Existing REA provider/soft-float limitations
remain; these findings use direct GNU disassembly, not a new decompilation.

CONFIRMED raw software queue prefix:

-16slots at16bytes each, then consumer byte+256, producer byte+257, count byte+258.
-In ROM `r_sch_prog_push`40030eec..f0c, descriptor+4 is stored into selected
 software slot+0, descriptor+16 into slot+8, descriptor+0 into slot+4, then
 valid byte+12 becomes1. At4003103e..58 producer advances modulo16 and count
 increments after BLE/hardware programming.
-Descriptor+4 also supplies hardware queue scheduled-time low16bits at40030f1a;
 descriptor upper-half time field is masked to12bits at40030f1e..3c. Thus software
 slot+0 is a scheduled coarse/time argument, NOT a source/backing pointer.
 It is exposed as `coarse_raw` without inventing conversions or accepting its
 raw contents as proof of a valid protocol time.
-Archive `r_sch_prog_end_isr_handler`+8e..a2 loads software callback at slot+4,
 passes slot+0 in a0 and slot+8 in a1, and derives a2 from hardware status. After
 callback return, +a4..cc clears slot+12, decrements count and advances consumer,
 skipping invalid entries until the producer or next valid slot. Metadata+0/+4/
 +8 is not cleared by this pop path. This also confirms that slot+0 is not a
 backing identity and callback return alone precedes native queue retirement.
-Software slot bytes+13..15 are preserved raw and are not assigned meanings.
 The known259byte prefix is not a claim about the entire native environment size.

The BLE programmer's physical hardware/source references are in separately
programmed exchange-memory descriptors: e.g. ROM40030c80..cae derives a90byte
activity-record reference from descriptor+24 and writes that encoded reference
into hardware descriptor+8 through platform table+bc. None of that reference is
present in the software callback/time/token queue prefix. Source/backing lease,
identity and no-alias proof remain independently required inputs to the owner.

The original push computes producer-consumer modulo16 and asserts when the
pre-push occupancy reaches14 (40030e28..3c,40030e98..eea). Parsing16slots and
synthetic depth15/16 images does not establish native usable capacity16 or safe
queue admission. The observer classifies raw changes, not legal scheduling.

## Implemented snapshot/transition contract

`c3_sched_program_snapshot_decode` byte-copies a complete known prefix into a
caller-preallocated snapshot. Caller must first establish source lifetime,
serialization and snapshot stability. `snapshot_slot` returns raw coarse,
callback, token, validity and opaque bytes by bytewise little-endian decoding.
No native struct cast, pointer dereference, native read or allocation is added.

Publication comparison requires valid header/count/validity geometry, unchanged
consumer, producer+1 modulo16, count+1, selected producer valid0->1 and no byte
changes outside selected+0..12 and producer/count. It emits the post-push raw
entry and exact selected-slot receipt. Callback0 remains a raw ONE publication;
existing lease acceptance can independently refuse it. A mutation outside this
scope, including an opaque padding byte or another slot, is UNKNOWN.

Pop comparison requires count-1, unchanged producer, old consumer valid1->0,
unchanged metadata/all other slot bytes, and exact native skip-over-invalid
consumer movement. It emits the pre-pop callback/time/token and the selected
old-slot validity transition. Native sparse queues can be classified ONE while
`contiguous=false`; the existing +1-only `c3_queue_retirement_matches` and lease
ledger must refuse unsupported skip geometry rather than silently treating it
as a contiguous pop. Count must equal the number of validity1 slots within the
consumer..producer ring span. Other validity values and malformed geometry are
UNKNOWN, not guessed flags.

NONE means identical complete known-prefix images with consistent geometry.
It does NOT prove absence of intermediate push/pop ABA, RF work, allocation or
changes outside this prefix. A driver may treat it as no publication only with
separately proven controlled observation scope/interception and serialization.
ONE is likewise one observed delta, not proof that no unobserved ABA occurred.
Hardware/reference state is not present in this format. These limitations are
part of the receipt contract, not optional warnings to ignore during takeover.

Invalid/aliased arguments return false preserving output. UNKNOWN computes a
result with all receipt fields zero; it cannot authorize retirement. Both inputs
remain immutable. No transition releases owner, registry, callback or backing.
Task/offline use only; ISR capture/compare cost and native concurrency have not
been qualified or installed.

## Validation

Focused strict-warning Clang ASan/UBSan test passes for256 consumer/depth fixtures,
publication/pop wrap, exact callback/token/time fields, callback0 raw observation,
foreign/opaque mutation refusal, sparse skipping and incompatible strict-lease
receipt, malformed count/validity/header, all259truncated lengths, unaligned
source copy, output alias refusal and stale metadata preservation.

Root integration source list:
`tests/test_sched_program_observe.c` + `c3_sched_program_observe.c`.
Root owns CMake/host-gate integration. No hardware function was executed.

## Native skip is separate from a head pop — 2026-11-14

The new `observe_skip` identifies a single state6 retirement at an explicitly
selected slot, which may be non-head. Exact hardware-source identity remains
external proof. The programmer ledger and engine now apply this separately;
ordinary pop does not silently accept non-head retirement. Unsupported transient
geometry and callback/multiple changes stay UNKNOWN. See
[start/skip evidence](start_isr_skip.md) for original member hashes, instruction
ranges, raw a0/a1/a2 behavior and tested subset.
