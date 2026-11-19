# Bounded whole-list insertion shadow

2026-10-26. `c3_iso_arbiter_shadow_insert()` extends the pure conflict and pairwise
priority models into one bounded insertion proposal. It is not installed in the
controller and does not replace the global arbiter.

## Evidence and scope

Control flow is recovered from the pinned rev3 ROM `r_sch_arb_insert` at
0x4002fc42..0x4002ff2c, cross-checked against original archive disassembly and the
retained read-only Ghidra ROM export. Input/export hashes and pairwise branch
addresses remain in [priority/conflict evidence](arbiter_priority_conflicts.md).
No new native ABI, flag name or structure declaration is inferred.

The model uses component-owned request records, an optional separate active node
and up to8pending nodes. The pending input must be sorted, nonoverlapping and
contained in a half-wrap horizon. Unsupported/invalid inputs and input/output
aliasing fail without changing output. Inputs are never modified.

This canonical bounded subset excludes arbitrary native list corruption,
ambiguous half-wrap ordering and undocumented callback side effects. It is a
shadow proposal, not a general native arbiter clone or radio authorization.

## Implemented scan

1. Calculate the recovered earliest insertion reference using captured time and
   programming delay. A late fixed-mode candidate is refused. A movable candidate
   advances coarse time while preserving its original fine time, as native code
   does; this can place it later than the reference itself.
2. Raw option modes2/3 require signed modulo28-bit `(node+12 - candidate_coarse)`
   to be at least `floor(duration_hus/625)`. This is a raw coarse bound, not a
   presentation/SDU deadline. The comparison intentionally does not round up.
3. Scan the optional active node, then the pending list, using the recovered
   six-way conflict and pairwise priority actions.
4. Keep a tentative contiguous pending-victim mask and a kept-predecessor index.
   Stop/continue rules preserve the distinction between containment and partial
   overlap. Active nodes are never represented in the victim mask.
5. A shift after an existing event preserves fine time, rounds coarse time just
   far enough to start after that event, and clears the entire tentative victim
   run. ROM performs this reset at0x4002fe96..9c.
6. Recheck the raw coarse bound after shifts/continued comparisons. A later
   refusal produces no committed displacements, even if earlier conflicts had
   selected victims. Tentatively adjusted candidate time remains observable in
   the result, modeling native coarse writes before eventual refusal.
7. Return the proposed insertion boundary and victim mask only on ALLOW.

Each insertion scan is bounded by8pending entries plus one active comparison;
input validation performs at most7additional adjacent comparisons. No heap,
MMIO, native call, callback or controller-state mutation occurs. Execution time
has not been qualified for an ISR; this helper is task/shadow use only.

## Important distinctions

-Function return `true` means a decision was calculated; inspect `decision`.
-ALLOW means a software proposal, not native publication or RF reception.
-The predecessor is an index in the original pending input, not a native pointer.
-Victim masks describe proposals; no actual canceled queue is created or drained.
-The fixed-mode higher-priority active-overlap exception is reproduced, not enabled
  in the live backend. It does not imply simultaneous RF capability.
-The model's conservative pending-list/horizon restrictions are not asserted to
  be universal native structure invariants.

## Tests and qualification

Explicit cases cover:

-Fixed late rejection and movable fine-preserving initial adjustment.
-Two pending victims and a later higher-priority refusal that rolls both back.
-A later shift that clears earlier victim decisions and changes the predecessor.
-A shift that violates the raw latest-coarse bound.
-Native floor-duration behavior at626HUS versus1250HUS.
-Higher/equal-priority active cases without active displacement.
-Coarse wrap for raw bounds and pending-list displacement.
-Unsorted/overlapping or half-wrap-winding pending input and output/input aliasing.

10000deterministic transaction scenarios verify accepted no-active proposals have
no overlap with kept pending nodes, victims have lower priority, the mask is a
contiguous run, the predecessor is kept, and comparisons are bounded. These are
invariant tests, not execution/emulation of original ROM and not proof of
arbitrary native-state equivalence. ASan/UBSan and complete host gate pass.

## Still missing before replacement

-Commit proposed list changes into an independent, generation-checked owner ledger.
-Model deferred retry aging/callback delivery and races with native retirement.
-Map all real insert/remove/timer/sleep/coexistence entry points into one owner.
-Compare shadow decisions against native live traces in the supported profile.
-Qualify timing and two-BIS fairness on hardware; final BIS2 refusal cause is open.

No firmware was flashed and no live scheduling guard or native priority changed.

## Generation-checked model transactions — 2026-10-29

Added a fixed component-owned calendar/proposal/cancellation lifecycle alongside
insertion shadow. These are our own data types, NOT recovered native layouts.
No live caller, native pointer mutation, timer write or callback invocation.

- Proposals capture calendar generation/revision and insertion inputs.
- Commit rejects stale versions and recomputes insertion; caller-edited result
  fields cannot authorize displacement or geometry.
- Candidate insertion and victim transfer commit together, or leave all state
  unchanged on pending/cancellation capacity failure.
- Victim identities remain reserved in a fixed FIFO until an exact generation/ID
  acknowledgment. Out-of-order, duplicate and wrong-generation receipts reject.
- Every mutation advances revision; exhaustion refuses instead of wrapping.
- Single serialized task owner; captured now is not fresh airtime authorization.
  Re-propose if time advances. Only pending/unprogrammed events are modeled.

Focused ASan/UBSan tests PASS, including existing 10,000 insertion invariants,
stale commit, recomputed result, full queues, retained victim identity, receipt
ordering and revision exhaustion. This is implementation-model evidence only;
no new C3/H4 ABI or cancellation callback contract is claimed. Native program/EOF
retirement remains a separate receipt and cannot be substituted with FIFO ack.

Next: cancel/retry progression under model generations and shadow replay against
captured native transactions, before any live dispatch/handover experiment.

Event IDs must increase monotonically within a generation, including after ack.
This prevents an old duplicate receipt matching a later cancellation with a
reused ID (ABA). ID exhaustion requires a genuinely quiescent new generation;
initializing over outstanding state is outside the contract. No native event ID
format is inferred by this component policy. No-reuse regression passes.

## Pending cancel / retry / generation progression — 2026-10-29

The offline calendar now supports explicit cancellation of a pending,
unprogrammed event. It atomically transfers identity/request to the bounded
cancellation FIFO, invalidates outstanding proposals by advancing revision, and
refuses if FIFO capacity is exhausted. No programmed or active event is modeled
by this operation; it is not a hardware stop or native remove implementation.

A canceled request may be copied by the owner and retried with a fresh increasing
ID and a fresh proposal. Acknowledging the old event releases its modeled
storage only. A quiescent generation transition requires both pending and
cancellation lists empty, and a strictly increasing generation; it cannot clear
outstanding events. Fresh-storage init remains initialization, not a runtime
handover/reset operation. Native timer/callback quiescence is still unproven.

Focused ASan/UBSan tests PASS for cancel → acknowledgment → new-ID retry,
proposal invalidation on cancellation, stale generation/proposal rejection and
quiescent generation changes. A deterministic 20,000-operation mixed sequence
covers insert/displace, explicit cancel, FIFO acknowledgment and retries. It
checks event conservation (admitted minus acknowledged equals retained pending
plus cancellation count), uniqueness, ordered nonoverlap and unchanged state
on refused transactions. Existing 10,000 insertion invariants still pass.

All results are component-model evidence. The next native comparison needs
captured inputs/results at verified insertion/remove/cancel seams; do not label
these generated sequences as captured native behavior or RF qualification.

## Native-observation comparison interface — 2026-10-29

`c3_iso_shadow_compare` is a task-side pure comparator for externally decoded
before/after observations. Classifications: INCOMPLETE, UNSUPPORTED, MATCH,
MISMATCH. Difference bits: 1 admission, 2 adjusted start HUS, 4 displaced pending
mask. Admission must come from verified publication/outcome evidence; a native
return value alone is not interpreted as success. Refused insertions still compare
the tentative adjusted start because native code may modify it before refusal.
Only complete supported snapshots are comparable. MATCH does not qualify
cancellation ordering, timer state, ownership, RF behavior or global takeover.

Use `python3 tools/replay_arbiter.py capture.jsonl` for offline replay. Each line
has `provenance` (`synthetic` or `native-capture`), `complete` boolean and, for a
complete observation:

```json
{"provenance":"synthetic","complete":true,"victim_transfer_observed":true,"candidate":{"start_hus":5000,"duration_hus":625,"priority":1},"pending":[],"active":null,"mode":0,"prog_delay":0,"latest_coarse":0,"now_coarse":0,"now_fine":0,"observed":{"allowed":true,"start_hus":5000,"displaced_mask":0}}
```

Pending entries and optional active use the same three request fields. Victim
bits refer to the original ordered pending list. This is a tool input schema,
not a native ABI. Incomplete records need only provenance/complete. At most4096
records per invocation; input fields are validated before numeric C fixture
generation. Exit0 means all comparable matches, 1 any mismatch, 2 incomplete or
unsupported observations without mismatches. Malformed input also exits nonzero.
Provenance is an analyst-supplied label, not authenticated artifact evidence.

Synthetic comparator tests cover independent known outcomes, refusal/shift,
each difference category, malformed geometry, incomplete capture and overflowed
count. Focused ASan/UBSan and C3 build PASS. CLI MATCH/MISMATCH/INCOMPLETE and exit
status smoke tests PASS. No native-capture rows have been compared in this step.

### Capture gap

Existing policy-plan replay/boundary traces do not contain a complete ordered
native pending-list snapshot plus before/after insertion outcome. They cannot be
promoted to native/shadow agreement. Before a live recorder is installed, recover
and validate bounded list traversal, candidate/active identity, serialization
context and independent outcome evidence at the native seam. Record compact
snapshots into preallocated storage; compare/drain in a task. Reject partial,
changing, over-capacity or ambiguous snapshots instead of filling missing fields
from the shadow prediction. Native arbitration remains the sole live owner.


## ROM insertion seam recheck and comparison correction — 2026-10-29

Fresh GNU objdump on original rev3 ROM ELF (SHA256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`)
confirms the following instruction evidence. Disassembly retained outside Git as
`/tmp/c3-rom-insert-20261029.asm` and `/tmp/c3-rom-retry-20261029.asm`.
This is shell disassembly evidence, not newly returned REA Evidence/Ghidra output.

| Address | Static observation | Confidence |
|---|---|---|
|4002fcb4..fcbe|OSI table+20 critical entry before time/list processing|CONFIRMED instructions|
|4002fd9e..fda6|active env+8, otherwise pending head env+0|CONFIRMED instructions|
|4002fe66 /4002ff0e|next at node+0; active scan transitions to pending head|CONFIRMED instructions|
|4002fec0..fede|sublist extraction then append to env+12 deferred list|CONFIRMED with prior module relocation mapping|
|4002fefa..ff08|call IP+0x6a4 cancel/retry helper before returning|CONFIRMED instructions|
|4002fa74..faa4|eligible mode and six-bit field decrement; byte priority addition|CONFIRMED instructions|
|4002fab0..face|extract deferred node and reinsert into pending list|CONFIRMED with prior module relocation mapping|

**Correction:** final pending/deferred membership after insert returns cannot
by itself establish the initial victim-transfer mask. The retry helper may have
reinserted victims already. Comparator now requires explicit
`victim_transfer_observed=true` as well as complete input, otherwise INCOMPLETE.
The JSONL complete-record schema requires this boolean. Set it only when an
independent splice/pre-retry record establishes transferred identities, including
an independently established empty transfer. Do not set it merely because a
post-return list was captured. Stage-flag host/CLI regressions PASS.

Pure `c3_iso_shadow_retry_fields` reproduces ONLY the raw field step:
mode=(options>>14), remaining=(options>>4)&63; eligibility requires both nonzero;
decrement remaining preserving other bits; add low4 option bits to unsigned
priority and store modulo256. Exhaustive65,536 option values across five priority
boundaries (327,680 cases) pass ASan/UBSan. Full native retry/list/deadline/callback
semantics are not implemented by that helper. No controller declarations added.

Native recorder still pending: entry/exit alone is insufficient, and archive
0x860 hook is absent from actual ROM insertion. Need a verified pre-retry seam
plus bounded identity traversal and serialization; do not patch on symbol names.
REA doctor reports aligned Codex registration, but MCP tools are absent from
this active session. No configuration was changed and no REA native analysis
was performed. Direct original-byte analysis continues independently.
