# Alarm SET/CLEAR/PROG entry adapters — 2026-11-15

No native entry/callback/setter was executed, no route installed and no firmware
flashed. These sources are default-OFF reconstruction code, not hardware-qualified
alarm takeover. Initialization704 is handled by the separate lifecycle adapter;
HS timer ISR710 is handled by the existing runtime dispatcher.

## Evidence and ABI

Pinned artifact hashes and prior reconstruction are in
[alarm scheduler evidence](alarm_scheduler.md). This pass cross-checked original
ECO3 ROM instructions and existing read-only Ghidra output against those notes;
it did not infer arguments from symbol names or decompiler prototypes.

| IP slot | Original body | Confirmed register/result behavior |
|---|---|---|
|700|4002f8dc..f94a|a0=node identity; a0=0 removed/head-null success,2 absent|
|708|4002f6d8..f748|no incoming input; programs current head or disabled sentinel; no native return contract|
|70c|4002f81a..f8da|a0=node; raw next+0/coarse+4/callback+8; no native return contract|

SET clamps coarse with the500-HUS comparison, inserts before equal deadlines,
and calls IP+708 only for a new head. PROGRAM uses the distinct400-HUS comparison,
can change only the pending head's coarse value in place, and sets HS through
modules+2d4. It does not sort the list after clamping. CLEAR pops/extracts without
calling a cancellation callback; removing head invokes PROG only if a head remains.
Thus last-head CLEAR does **not** invent an HS disable; explicit empty PROG does.

Null CLEAR was resolved rather than guessed. Original co_list_pop_front
40003b82..3b92 reads head, branches straight to returnNULL when empty, and neither
asserts nor dereferencesNULL. Alarm CLEAR's node==head branch therefore returns0
when both areNULL. With nonempty list, co_list_extract40003bd2..3be6 stops when
its traversal reachesNULL; a NULL target cannot match a non-NULL visited node,
so extraction returnsfalse and alarm CLEAR returns2. The adapter implements both
cases without dereferencing the caller's clear identity. Null SET remains invalid
because native SET reads node+4; zero callback admission is refused before its
later native due-callback assertion, not represented as a successful usable alarm.

## Service implementation

`c3_sched_alarm_entry` uses fixed staging and the existing engine alarm core,
verified publication driver and HS command service. For SET it decodes a stable
12-byte prefix, samples fresh time, stages clamping/insertion, commits the model,
publishes native lists/coarse fields, and conditionally completes PROGRAM. CLEAR
stages status/rearm intent, publishes and conditionally programs another head.
PROGRAM runs the native HS service with its confirmed readback then republishes
any newly clamped head. Publication/context failures latch engine and both timer
owners; committed state and callback references are never rolled back or reused.
Only a completed CLEAR exports raw0/2. Service receipts for SET/PROGRAM are ours,
not invented native return values.

The old alarm core's blanket `callback_live` PROGRAM refusal was disproven by the
normal native flow: the HS ISR pops a due node before invoking it; that callback
can SET its same-cookie successor, which calls PROG for the new head. Removed
only that PROGRAM restriction. The helper touches pending head state while
preserving the live callback's identity/coarse/cookie/callback address. An old
callback and same-cookie queued successor retain independent model IDs. Existing
core/service sanitizer suites still pass; dedicated entry tests exercise this
actual model sequence. No native callback behavior was observed at runtime.

## Disabled native entries

`C3_CIS_RE_SCHED_ALARM_ENTRY_NATIVE` requires the shared bound removal owner and a
separately qualified HS service. The owner supplies publication, timer-owner
identity, full route/producer/reset/awake/context proof and default ISR-only or
separately opted-in excluded task policy. The HS service must be independently
qualified for that same physical HS timer, owner/epoch, code and task/ISR context;
resident addresses alone do not establish that relationship.

The native context has permanent, preallocated storage and an independent
entry-busy guard protecting snapshots before service execution. SET captures the
actual node prefix twice and rechecks it after its read-only resident source
verifier. CLEAR compares identity only, including unaligned/nonmatching raw32-bit
identities, without interpreting arbitrary memory as a node. Ordinary call targets
use recovered registers; no native function-pointer cast or native C struct is
introduced. Entry saves/restores MIE and allocates/logs nothing. Invalid or
unconfirmed execution traps after latching trustworthy component ownership
faults rather than return a fabricated status which might permit unsafe reuse.
No trap was executed. Any future trap requires stopping and analyzing the cause.

Discovery and TASK binding return only clear/program/set target addresses.
They publish a private singleton, do not patch native tables, do not complete
lifecycle/reset ownership and do not authenticate themselves as global takeover.

## Validation

Strict `clang -std=c11 -Wall -Wextra -Werror` ASan/UBSan focused entry suite PASS:

- SET head/interior/newest-first tie, set/program threshold distinction;
- CLEAR head/interior/absent/last, no spurious disable, explicit empty PROGRAM;
- NULL CLEAR0 on empty and2 on nonempty list;
- live callback plus same-cookie successor, program and clear retaining callback;
- guard/publication/setter/readback failure, partial commit retention;
- reentry, revision/epoch drift, raw width, truncated source, aliases, exhaustion;
- default-OFF native state/output preservation.

Existing `sched_alarm` and `sched_alarm_service` sanitizer suites PASS unchanged.
New service and enabled native body also compile with the pinned C3 GCC/retained
build flags. Individual RV32 static frames: service64B, native entry runner32B,
context guard16B, publication bridge16B. These are per-function compiler results,
not aggregate IRQ/task stack or timing bounds. Full firmware linkage/combined
route validation belongs to the parent integration batch.

Files to compile: `c3_sched_alarm_entry.c`, `c3_sched_alarm_entry_native.c` plus the
existing engine/alarm/HS/publication/shared native owner dependencies. Focused
entry test uses the existing sched_engine dependency set, replaces its test main
with `tests/test_sched_alarm_entry.c`, and adds the two new sources.

Remaining qualification: actual per-producer source providers, matched HS service
proof, full route installation/rollback/reset/wake, indirect code/data/stack/timing
closure and hardware testing. No BIS/CIS feature or RF reservation was changed.
