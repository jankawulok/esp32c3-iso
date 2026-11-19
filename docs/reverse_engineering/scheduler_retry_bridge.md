# Deferred retry integration

2026-11-14. CONFIRMED component behavior; native activation remains UNKNOWN.
No flash, native list/node write, software interrupt or callback is performed.

The pinned rev3 ROM and archive evidence is recorded in
[whole-list reconstruction](arbiter_whole_list_shadow.md) and
[timer/cancellation reconstruction](arbiter_timer_cancel.md). The archive SHA256
is `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`;
ROM SHA256 is `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
The adapter composes the existing instruction-derived retry pass; it does not
introduce a native function prototype or establish installed hook identity.

`c3_sched_retry_apply` stages a full bridge copy in caller-owned scratch. Metadata
must uniquely cover the inserted pending suffix and original deferred FIFO.
Every affected event requires sole arbiter ownership. Active, callback-held and
programmer-held records are preserved. Unknown evidence profile, open cancel
pass, ambiguous order, aliasing, bad generation, unsupported coarse range or
incomplete metadata refuses without changing the target bridge/result.

The pass preserves the pending prefix and processes deferred events in FIFO
order. It returns updated options, priority and coarse time for **every** deferred
record, including events that fail reinsertion. Aging cannot be rolled back just
because a record remains deferred. Remaining deferred work produces software-IRQ
intent only. The native interrupt request and native field/list publication are
not implemented here.

`c3_sched_engine_retry` supplies exact metadata from retained engine records and
commits returned timing/options. Its original admission and decoded submitted
prefix remain unchanged. Dispatch creates a local callback-selection view using
the committed current geometry. This preserves producer/callback identity while
avoiding dispatch against stale admission timing. Retry is explicitly refused
during callback dispatch or either timer command. Scratch is preallocated in the
engine; neither API allocates.

Tests cover successful reinsertion, preservation of a pending prefix and an
active/programmer-owned event, failed-retry aging across successive passes,
metadata ordering, duplicate/missing/stale inputs and atomic refusal. Engine
coverage adds retry-to-start dispatch and byte-for-byte preservation of the
original submission. Synthetic ownership and queue fixtures are not live native
receipts. Full build/check results are recorded in `../validation.md`.

Remaining: native node+4/20/22 writeback with stable lifetime; pending/deferred
list publication; actual software-interrupt dispatch and reentrancy; caller
serialization and IRAM/stack/timing qualification. This adapter cannot clear a
native integration blocker merely by returning OK.

## Stack follow-up — 2026-11-14

The bridge now calls a caller-scratch retry builder, with blocker array, pass and
result storage inside its preallocated workspace. Engine retry result staging is
also fixed. The public outer transaction retains refusal atomicity; builder scratch
can change on failure. The old large-stack fail-atomic helper remains offline-only
and is absent from the retained live graph. See `scheduler_rt_placement.md`.

## Native insertion composition follow-up — 2026-11-15

The new disabled insertion service publishes all retry updates and requests the
native SW interrupt after any remaining deferred work. Known start/alarm/frame
callback scopes may now retry, with sole-arbiter checks preserving held physical
leases. Cancellation dispatch and unknown busy scopes remain refused; the older
blanket callback-dispatch prohibition above describes the previous revision.
See [integration and evidence](scheduler_insert_entry.md). No route is installed.
