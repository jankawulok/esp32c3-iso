# Read-only ACL/BIS calendar

## Scope

`c3_coex_calendar` is component-owned geometry, not a native structure or ACL
admission API. It describes one concrete10ms BIG with six audio opportunities
and BIG control. It neither inserts nor cancels anything, patches callbacks,
changes RF state, nor relaxes ACL-idle admission. Official ISO coverage is unchanged.

`c3_split_radio_calendar_snapshot` captures a committed, fault-free split group
from a normal task with callbacks excluded. It copies the plan, full BN1 payload
count, exact pool generation, capture clock and confirmed cancellation mask.
All seven bound tokens must have the same generation and expected slot index.
Canceled bits must be retired and never started; first copies/control cannot be
marked canceled. The snapshot contains no native pointers. No automatic player
call site was added; hardware observation remains pending.

## Pure model

`c3_coex_calendar_build` validates identity, permitted cancellation bits,
unique activities, monotonic/nonoverlapping windows, durations and plan totals.
Setup/tail guards expand retained reservations and overlapping spans are merged.
Gaps before capture are excluded. Critically, the next BIG starts with its full
reservation again: its first setup interval can occupy this BIG's tail. A copy
canceled this time is never assumed canceled in a future BIG.

Query inputs carry expected generation and full payload count, controller
coarse/fine time, requested duration and publication lead. Duration must include
the requesting activity's own setup/end overhead. The model distinguishes stale,
past/outside, insufficient lead, collision and geometric fit. Intervals are
half-open; exact end-to-start adjacency is allowed. Wrap handling uses recovered
28-bit coarse/625-fine geometry with signed local offsets and32-bit arithmetic.
Failed builds preserve the output. Zero lead is useful for ideal geometry or an
already-programmed entry; it does not satisfy native insertion timing by itself.

A snapshot is not a reservation. Caller-supplied guards are assumptions, not
certified hardware bounds. Even FIT does not establish current foreign activity
ownership, queue capacity, stable clock tracking, RF readiness, safe simultaneous
start callbacks or a successful native insertion. A current recheck/transaction
would still be necessary before any future live admission implementation.

## Offline findings

The fixture uses the tested1198us subevent spacing,1150us audio reservations,
1350us control reservation and10ms period. Setup931us illustrates the observed
native start lead; it is NOT a proven worst-case limit or a recommended setting.

| Confirmed cancellations in this BIG | Additional setup | Future free total at anchor | Largest single gap |
|---|---:|---:|---:|
| None | 0 | 1750us | 1462us |
| Both third copies | 0 | 4050us | 1462us |
| None | 931us | 531us | 531us |
| Both third copies | 931us | 1161us | 531us |
| Both middle and third copies (hypothetical geometry) | 931us | 3557us | 1513us |

CONFIRMED by the pure tests: with both third copies removed, the interior gaps
are1246us at zero setup and315us with931us setup. The remaining531us tail ends
before the next BIG's first setup. Thus this conservative exclusive-setup policy
does not admit a1ms ACL window merely by dropping third copies. This is not a
hardware impossibility claim. Hiding setup alongside an existing radio event
might be possible, but mixed start/global-state ownership has to be qualified.
An earlier native insertion lead requirement is a separate query input.

## Verification and next step

Host tests exercise exact-fit boundaries, partial overlap, guards, cancellation
masks, next-BIG protection, capture expiry, full-counter/generation mismatch,
transactional failures, malformed geometry, publication lead and clock wrap in
both directions. Target and full host gate builds pass. No hardware test was
performed: C3 USB and nRF/Debian source access are unavailable.

Pinned IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Last hardware target C3rev0.4. Existing ROM evidence for native start/removal is
in [split reservations](split_reservations.md). Next: capture a live snapshot and
ACL scheduled time/duration with independently recovered ABI evidence, then
compare model outputs with actual dispatch/EOF receipts. Keep ACL-idle guards
until identity, shared start/RX ownership and collision handling are qualified.
