# ACL start timing and ownership audit

## Pinned evidence

ESP-IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`,
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Fresh objdump of the installed archive corroborates these offsets. Last tested
silicon C3rev0.4; no new hardware access in this step. Native declarations remain
isolated in the component. No ROM/native structure is defined by the new types.

## Producer and helper data flow — CONFIRMED static

`r_lld_con_evt_start_cbk` keeps entry `a0` in `s0` and reads the native activity ID
at environment+142. Selected observations:

| Offset | Instructions/data flow | Consequence |
|---|---|---|
| +20..6a | ID times90; mapper(platform+188) with0x400; record+80 counter update | Record work is indexed by native activity. |
| +78..82 | IP+940 with a0=ID,a1=record-control low5bits | Relocation is `r_lld_con_set_tx_power`; helper internals still need shared-state audit. |
| +88..90 | IP+880 with a0=ID | Relocation is `r_lld_conn_dynamic_pti_process`; not assumed harmless by name. |
| +9a..bc | Module+480 with a0=control low5bits,a1=ID,a2/a3=stack byte outputs | Relocation is `r_bt_rma_get_ant_by_act`; outputs later affect record bits7/6. |
| +442..486 | Builds32-byte program input at sp+16, calls IP+1736 | Callback from IP+856; time from env+4/+8; duration from+16; context=ID; priority from+22; activity byte24=ID. |
| +488..494 | Checks raw env+143; stores1 unless it was2 | Raw state transition, not a public state enum. |

Relocations identify IP+856 as `r_lld_con_frm_cbk` and IP+1736 as
`r_sch_prog_push`. Program bytes27 and29..31 are not explicitly stored in the
cited sequence; do not infer their initialization or use them as new fields.

The reconstructed BIS start retains native mapper, power/coexistence helpers
and programmer. Its explicit power helper targets test ID0/template0. That is
not evidence the helper can be redirected to an ACL or arbitrary record. No
helper was replaced or patched by this audit.

## ECO indexed MMIO correction — CONFIRMED static

The earlier narrow observation found no direct0x60031-base load in ACL start.
That must not be read as absence of MMIO writes. ECO callback+358..36e constructs
`(0x1800c4cb + link_id) << 2`, equal on RV32 to `0x6003132c + 4*link_id`, then
reads/modifies/writes that word. The ID is reloaded from env+142 at+32c.
The path is conditional on raw env+70/+68/event-counter/header-field comparisons.
The cited path clears low4bits, ORs14, then changes bit29 at+390..3a2.
A second path at+4dc..51c uses the same indexed address and clears those fields.

This is per-ID addressing, not a proven global test-mode write. Exact meanings,
trigger frequency and safe mixed-radio behavior remain UNKNOWN. The allocator
also uses this register array, as independently documented in
[c3_activity_ownership.md](c3_activity_ownership.md). No new MMIO reads/writes
were added to firmware. This finding weakens an inference of an unavoidable
single global ACL-start mode change; it does not qualify overlap.

## Two identities must remain separate

CONFIRMED from native arbiter/programmer flow: `sch_arb_env+8` is updated when a
start callback is dispatched. The programmer separately stores per-entry
callback/context and consumes them at packet RX/EOF. Existing live split-BIS
results already show a later start pointer before the prior radio EOF.

Therefore these are possible attribution cases, modeled by the host tests:

- Active pointer matches ACL; queue head belongs to BIS. Do not treat the BIS
  packet as ACL or authorize global writes merely from the active pointer.
- Active pointer matches a later BIS child; queue head still belongs to ACL.
  Do not consume/free its descriptor using a BIS token.
- ACL is a pending/secondary list HEAD. This says nothing about the current
  radio queue; no unbounded foreign-node list traversal is performed.

The existing `parent_dispatch_matches`, split retirement and queue guards still
reject unknown owners. They are not relaxed here. Native remove(mode1)'s
zero return while another pointer is active is insufficient release evidence.
A future mixed path needs a fresh, validated ACL binding and exact queue/token
receipts while preserving the foreign active pointer.

## Implemented read-only capture and classifier

`c3_coex_acl_timing_capture` is a task-only companion to the existing identity
capture. The mapper is resolved beforehand. Identity, raw schedule, callbacks,
priority/state and controller time are copied with callbacks excluded; output
commits only after shape validation. Raw offsets above are the existing producer
inputs, not inferred ISO fields. Frame callback is read from the actual IP+856
slot, not hardcoded by symbol name. No callback is installed or invoked.

The original `c3_coex_identity_capture` format/signature/strict flags7 behavior
is retained. New recording data is separate, so allocator-scope bindings do not
silently change. The pure classifier requires the current one-ACL/raw-state9
identity shape and independently reports active/pending/secondary pointer
matches and exact valid radio-head callback+context matches. It never
dereferences a recorded address. Unknown callbacks are not assigned ACL.

This is an observation, not an ISR binding, pending-list membership proof,
scheduler transaction or retirement receipt. There is no automatic runtime
caller. A task snapshot may become stale immediately; never use it to bypass a
live guard. Timing data can feed the offline calendar once captured, but a FIT
still does not authorize radio work.

## Verification and remaining gate

Pure host cases cover both mixed attribution orders, foreign callbacks/context,
invalid head markers, no outstanding entries, wrong IDs/record tags/state,
alignment, malformed clocks/counters and transactional refusal. Target build,
full receiver host gate and pinned link checks pass. Capture itself is not
hardware-tested; no C3/nRF/Debian access is available and nothing was flashed.

Next: capture native ACL start/program/EOF timing, qualify an ISR-safe immutable
ACL binding through disconnect/reuse, and audit native helper effects during
mixed callbacks. Only then test a bounded ACL/BIS interval with exact packet and
queue retirement. Current ACL-idle guards stay mandatory.

## Existing ACL occupancy is another separate input

The earlier live insertion capture in `scheduler_layout.md` reports native ACL
occupancy+16 of5372..5374HUS (approximately2686..2687us), at about21events/s.
This is the observed controller reservation, not measured packet airtime or a
universal ACL minimum. It is larger than the largest gaps in the current tested
BIS calendar. A1ms ACL request was illustrative, not a measured native setting.
Do not silently shorten this field to make the model fit. Next timing capture
must establish the actual reservation/queue duration for the selected connection
parameters. Qualification may need tighter evidenced reservations or safe
interleaving of early preparation, rather than only identity whitelisting.
