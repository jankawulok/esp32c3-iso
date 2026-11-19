# Frozen route-publication transaction — 2026-11-16

## Entry binding bootstrap

The native installer now owns the adapter binding sequence and final runtime
arming. Its preflight checks permanent context ranges, shared engine, clock,
timer and publication identities, and exact discovery of all 38 staged
targets. The full replacement profile requires canonical bytes at the pinned
original insert hook. The observed zero bytes at 0x40001ce0 cause refusal
before the pointer store.

After the paired timer transfer, the lifecycle provider prepares services
that depend on the new timer epochs. The bootstrap binds removal first,
followed by insertion, slice, planner, alarm, initialization and the common
programmer guard. It verifies the returned targets against the staged catalog,
then prepares and arms runtime dispatch. Partial binding consumes the attempt
and leaves prior bindings intact under the handoff fail-stop path. Runtime
activation remains untested on hardware.

Focused catalog and handoff tests passed with ASan/UBSan. The native-enabled
C3 image built and linked. The player startup probe still uses stock scheduling.

## Service preparation after timer transfer

The installer accepts a binding-preparation context separate from its lifecycle
context. `c3_sched_bootstrap_services_prepare` can serve as that callback.
It validates shared storage and task-exclusion policy, imports independently
captured empty arbiter and auxiliary state, initializes both publication
caches, and prepares the clock from the newly committed owner epochs. It then
binds HS and HUS timer drivers, the guarded programmer capture, and the two
native publication drivers. Before returning it rechecks the cached images
against the controller through the supplied verifier and checks both epochs.
A partial preparation consumes the attempt and leaves the state for diagnosis.

The lifecycle provider still supplies the protected native images, clock route
identities, and the source and exclusion verifiers. The saved startup
diagnostics do not supply those receipts across the handoff itself.

## Paired HS and HUS transfer

The installer now starts with both software owners in the native state.
Before publication it requires a timer evidence provider to capture HS and HUS
readbacks and independent lifecycle receipts. The existing timer matchers
derive the disabled flags from hardware enable bits and sleep mirrors.
The installer stages both transfer tickets in private copies of the owners.

Once route readback succeeds, a fresh pair of receipts completes both staged
transfers. Only then are both owner copies committed under the existing
exclusion, followed by the binding callback. Failure of either transfer
changes neither live owner. Post-publication failures retain the existing
uncertainty and fail-stop behavior. The provider must still establish
controller producer and callback exclusion throughout this interval.

### Native timer evidence adapter

`c3_sched_bootstrap_timer_capture` supplies the installer timer callback using
the existing HS and HUS readback paths. It checks independent lifecycle receipts
before and after reading the operands, with both software owners still native.
Both timers must be disabled in hardware and have disabled sleep mirrors.
The adapter checks the engine generation, timer epochs and verifier identity,
and preserves the caller output on refusal. It requires the timer MMIO
readback option in addition to the handoff build. The lifecycle verifier remains
responsible for proving continuous producer exclusion and callback retirement.

## Direct scheduler transfers in the player ELF

The linked startup diagnostic has direct transfers to the stock insert and
remove thunks from `observed_insert` and `c3_epoch_r_sch_arb_remove_body`.
It also has three direct common programmer pushes and direct END and SKIP
calls. Those paths can bypass replacement-table slots if the legacy player
code is allowed to run with the new owner. The three event-state reset sites
target a preserved helper and require separate ownership review.

`tools/audit_scheduler_direct_calls.py` inventories resolved transfers in a
linked image and the pinned C3 ROM. The diagnostic yielded 10 app transfers
and 39 ROM transfers, with ROM wrapper-to-body jumps reported separately.
No directly resolved insert-hook call was found in that image inventory.
The archive insertion body's two indirect hook calls remain established by
the archive analysis. This inventory does not resolve table-based indirect
calls or show which references execute at runtime.

For the first no-radio handoff, exclude the identified legacy BIS player
paths from the activated workload. Before enabling playback with the new
owner, verify each direct site is disabled, intentionally retained under
the new owner, or routed through the corresponding adapter.

## What is implemented

`c3_sched_route_handoff.c` composes full-table validation, independent lifecycle
qualification, compare/publication, readback, activation and final confirmation.
`c3_sched_route_handoff_native.c` adds a default-OFF C3 normal-task backend for
the already recovered `r_ip_funcs_p` cell. No new controller function prototype,
layout or MMIO address is inferred. Internal driver callbacks are component C
interfaces, not native ABIs. The public Espressif ISO application header is unchanged.

There is no player caller, default lifecycle provider, default service-preparation provider,
producer-freeze implementation, reset/wake hook or automatic installation. No
native memory operation, callback, trap, device access or flash was executed in
this batch. This is the publication/activation mechanism, not a completed live
scheduler takeover.

## Transaction and failure boundaries

| Step | Action | Failure |
|---|---|---|
|Prepare|Retain disjoint baseline/catalog/bundle references; validate complete633-word image and disjoint raw32 table ranges|Refuse without driver call or state change|
|Before read|Independent frozen-source/generation/bootstrap-feasibility proof|No publication; caller retains its preexisting freeze/bindings|
|Before store|Compare current pointer and every baseline word; revalidate candidate, proof and a second baseline read|No publication; retry requires fresh actual proof|
|Publication|Mark irreversible, then request one aligned pointer store|Any false receipt is sticky, even if driver claims no store|
|Readback|Check replacement pointer and every candidate word; revalidate exact catalogs|Sticky uncertainty; retain old/new tables|
|Activate|Complete proven timer transfers and bind/arm actual entry services while still frozen|Sticky uncertainty; no partial cleanup or rollback|
|After activation|Independent ownership/binding/resume proof, final pointer/full-table read and candidate verification|Sticky uncertainty|
|Confirmed|Mark installed; permit native wrapper to restore only incoming MIE|Both tables and all service storage stay pinned|

The model never acquires/releases exclusion, releases producer freeze, allocates,
logs, calls an entry target or rolls back a store. Inputs must remain immutable
and persistent. Qualification callbacks are proof providers, not self-authenticating
flags. Their pre-store operations must not change native routing. Activation is
explicitly the only post-store bootstrap mutation callback. Any source activity,
unmasked writer or callback that can enter unarmed replacement routes invalidates
the frozen boundary, even if ordinary interrupts are disabled.

During the irreversible in-progress interval the model marks UNCERTAIN with
`busy=true`; no second publication is allowed. A failed activation/receipt leaves
UNCERTAIN with `busy=false` and future run/prepare calls refuse without I/O.
Installed state similarly cannot be republished or reset in place. This is not
an uninstall or retirement API. Reentry while busy refuses without altering the
outer transaction.

## Bootstrap ordering correction

The existing timer protocol completes ownership only after actual route readback.
Existing clock/runtime/native binders require component-owned timers. Requiring
all bindings before initial route publication would create a bootstrap cycle.
The new explicit activation step is therefore **after full new-table readback**,
with producers/timers/IRQs still independently quiesced, and before final resume
qualification. The installer completes the paired HS/HUS transfer from verified receipts
and then calls the provider to bind and arm private native owners.

`c3_sched_init_entry_idle` exposes logical storage emptiness without claiming
timer ownership. Existing `c3_sched_init_entry_empty` retains both component-owner
requirements and existing INIT/operational guards remain unchanged. Native
preparation admits only logically idle state with both nonuncertain timers native-owned. After activation both owners must be component-owned;
post-transfer epochs are captured and checked afterward. Idle storage alone
never authorizes INIT, a native event or timer transfer. No manufactured transfer
receipt or automatic owner reset is supplied.

## Native task backend

`C3_CIS_RE_SCHED_ROUTE_HANDOFF` is default OFF and requires C3 plus all entry
catalog groups. Explicit preparation checks DRAM extent/disjointness of engine,
transaction, stable baseline, original/replacement catalogs, complete candidate,
original table, recovered global cells and unchanged modules table. It compares
replacement addresses to actual group discovery; this is address identity,
**not** proof that private groups are bound or hook860 has an admitted profile.
The independent lifecycle/activation providers must establish those facts.

Install saves and clears MIE on the single C3 core. Its I/O checks context,
generation, timer epochs, modules pointer, model idleness and immutable driver
identities. The native pointer setter compares the expected old pointer, sets
the attempt marker, fences, performs a single aligned32-bit store to the recovered
pointer cell, fences and checks readback. The transaction then reads the complete
new table before invoking activation. It does not patch individual live entries,
write instruction memory, alter the modules table or configure RF/PHY/baseband.
This is a store under independent exclusion, not an atomic compare-exchange
primitive against unmasked writers.

A pre-store refusal restores incoming MIE but does not undo any caller-owned
freeze, transfer or binding; the caller still owns that boundary. An unconfirmed
publication/activation latches engine/timer uncertainty and traps with MIE still
cleared. It never restores the old table or frees storage on that path. Success
also keeps old/new storage pinned; reset, wake and eventual retirement require
separate actual source/lifetime proof and integration.

This installer is **task-only, cache-on**, and its own code may reside in FLASH.
Qualification/activation callbacks must be independently validated nonblocking
code; bootstrap binders can have task-only cache-on dependencies. There is no
ISR/cache-off placement or timing claim for this installer. Runtime entrypoints
retain their separate resident-code/data qualifications.

## Offline validation and next work

Strict-warning ASan/UBSan fixtures cover successful one-store activation order,
pre-store retries/refusal, all four read points failing/returning changed words
or wrong pointers, failed proof stages, activation failure, false store receipts
both with and without an actual simulated write, reentry, immutable candidate
validation, range overlap/overflow and sticky post-attempt storage retention.
Native-OFF seams preserve state. Model fixtures do not execute native code or
prove real freeze/ownership/readback. The new idle-helper fixture confirms that
native-owned idle storage still cannot run INIT.

Firmware/link/assembly receipts are recorded in [validation](../validation.md).
Normal and native-enabled retained builds, focused sanitizer fixtures and the
full host gate pass. Generated publication has one pointer-cell word store and
two fences. No actual lifecycle/activation provider has yet run.
All artifacts are outside Git. The original pins/evidence for table extent,
slots and pointer observation remain in [route image](scheduler_route_image.md),
[route bundle](scheduler_route_bundle.md), and [entry catalog](scheduler_all_entries.md).
No chip revision was queried during this offline batch.

Remaining programming: implement the real frozen-source/lifecycle provider and
epoch-dependent service preparation and source providers; resolve hook
baseline and other restricted profiles; integrate native reset/wake and bypass
producer coverage. Then qualify full transitive data/stack/timing and run bounded
C3 handoff tests before BIS/ACL playback. No claim of initial takeover, all BLE
traffic profiles or CIS operation follows from this mechanism alone.

The transaction now uses a local copy of the validated configuration and
checks configuration and transaction state after each driver callback.
A detected change before publication refuses the transaction. A detected
change after publication leaves sticky uncertainty. Generation mutation
fixtures passed with ASan/UBSan in both cases, and the native-enabled C3
application built. The driver contract still requires immutable table
storage and independently enforced lifecycle exclusion.

### Teardown ownership check

**CONFIRMED** in the host transaction model. Before publication the stock
pointer is eligible for destruction once the transaction is idle. Successful
publication and failed activation both leave the replacement pointer in the
cell. A failed store receipt leaves ownership unconfirmed even when the mock
store left the original pointer in place. The regression fixture exercises
these cases. The fixture predicate documents the teardown precondition. It
does not install an allocator or controller lifecycle guard.

**UNKNOWN** on target. Restoring the pointer alone cannot undo activation
that partially transferred timer or callback ownership. A rollback provider
must prove dispatch is frozen, retire in-flight replacement work, return
timer and callback ownership, and verify the original table readback before
stock teardown is permitted. No new target run or flash for this pass.

### Retirement transaction

The internal retirement transaction handles a confirmed installation. The
driver must hold producer exclusion throughout. The transaction verifies
the installed image, asks the provider to retire in-flight work and return
timer and callback ownership, verifies the image again, then publishes the
original pointer. Full stock-image readback before and after the final
qualification is required to mark retirement complete. Reentry and repeated
retirement are refused. Failure after deactivation starts retains both
tables and latches uncertainty, including when the stock pointer was
restored but the final receipt failed.

This is a host-testable transaction. Native teardown remains gated on a
provider that can prove the exclusion and ownership transfers. Failed
activation remains outside the retirement contract because it can leave
partially transferred state. No new C3 run in this pass.

### Native activation checkpoints

Bootstrap now records the last mutating operation started and the last that
returned success. It covers the seven entry binders and runtime prepare and
arm. The native handoff separately records whether epoch-dependent binding
preparation started and completed. Together with the existing timer-transfer
receipt, this locates partial activation failure without inferring that a
failed binder left no changes. Equal checkpoints do not imply activation
succeeded because the catalog and runtime readbacks can still fail.

Both changed native sources compiled for RV32 with their feature gates enabled.
These checkpoints provide evidence for future reverse-order cleanup. They do
not change the native failure policy or provide a teardown callback.

### Runtime release

The runtime arm path claims the mailbox before publishing its private singleton.
Its final target receipt can fail after both steps. The new native disarm path
requires independently frozen producers, MIE clear, an empty engine and
dispatcher, timer quiescence for both owned epochs, and a clean mailbox with
the original dispatch ticket. It releases the mailbox before clearing the
runtime singleton and marks the runtime retired. If mailbox disarm refuses,
the runtime pause is reverted and the binding is retained.

INIT may copy the hook bytes into its private context before refusing the
binding. Remove, insert and alarm also initialize private services as part of
binding. Cleanup must distinguish private context writes from published
singletons. Runtime release alone leaves timer ownership, the other singletons
and the route table to the retirement provider. No new hardware run.

Slice and plan binding also initialize private services before publishing
their singleton. Programmer guard directly publishes its private singleton
after clock validation. These bindings require separate release steps in
reverse order while the same exclusion is held. The paired timer owner
helpers can stage a return on copies. Completion requires verified routes,
so the native provider must keep producers frozen across stock readback and
timer-owner commit.

Programmer guard release now clears its private singleton only for the
matching idle binding, with MIE clear and the component still holding both
timer epochs. An armed, busy or uncertain guard cannot be released. The
caller must hold producer exclusion across release and stock-route readback.
The released context remains pinned and cannot be rebound.
