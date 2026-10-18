# Experimental split BIS reservations

## Scope and evidence (2026-10-18)

Pinned IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller
`51d9dfd`, ESP32-C3 revision0.4. Existing RF/PHY programming is retained.
`C3_CIS_RE_SPLIT_RESERVATIONS` defaults OFF. ACL-idle admission remains mandatory.

The first BIG uses the qualified parent reservation. Later BIGs insert seven
static native arbiter objects: three opportunities per BIS plus BIG control.
The first start callback programs the existing seven-entry radio queue; later
starts mark reservations only. All copies remain enabled. There is no duplicate
cancellation, ACL coexistence, or new public API in this change.

## Native evidence

CONFIRMED by pinned ROM disassembly: `r_sch_arb_event_start_isr` at0x4002ffc2
pops the pending node, stores the active pointer at `sch_arb_env+8`, then invokes
the callback at node+24 (store/call at0x4003010a/0x40030110).
`r_sch_arb_remove` at0x4002ff2e with mode1 clears a matching active pointer;
when it differs, it returns success without clearing that pointer. Therefore a
zero return alone cannot prove release. Node backing/offsets follow the already
qualified132-byte scheduler fixture: time+4/+8, duration+16, flags+20,
priority+22, start+24, cancel+32. No native C structure layout is asserted.

CONFIRMED in the no-radio preflight: seven insertions/start callbacks and
own-active-to-zero removals, clean1. Native start ran approximately931us before
the planned on-air time. Thus later reservation dispatch can precede the prior
packet EOF. The RX backend verifies each queue token against its registered
child; removing a completed child must preserve a later registered active child.
Unknown owners, cancellation, partial insertion and unconfirmed release retain
ownership. Existing native RX and queue retirement proofs remain required.

## Timing limits

The pure planner validates coherent identity, unique activities, ordered times,
no overlap, wrap, and a10ms envelope before publishing output. Actual RX specs
already include the existing50us early shift; the backend adds no second shift.
Each audio reservation is2300 half-microsecond units (1150us); control is2700
(1350us). For1198us subevent spacing this totals8.25ms reserved, with six48us
interior gaps. These are experimental guards, not demonstrated worst-case
bounds. Narrow gaps alone do not establish useful ACL capacity. Native callback
lead time and recurring insertion margin remain separate constraints.

## Tests and failure analysis

Pure planner host tests cover identity conflicts, overlap, event extent,
transactional rejection and28-bit coarse wrap. Target build and IRAM inspection
passed. Planning uses32-bit arithmetic and no64-bit runtime helpers.

The first RX attempt stopped after the bootstrap BIG with ownership retained;
no crash/assert/watchdog was observed. A C helper was called while an explicit
`a0` variable held the future removal argument. The helper could replace it with
zero. Fixed by loading the ABI argument immediately before assembly; linked
disassembly confirms the reload. No forced cleanup was attempted.

Corrected4-second run:401 groups,2807 starts and2807 releases, rejected0,
final accepted/started/retired masks7f/7f/7f, clean1. Delivered402/401 valid SDUs,
1/2 missing at final accounting, recovered6/2, decoder errors0. This is bounded
functional evidence, not a loss-rate comparison. The no-radio preflight image
SHA256 was `f7e2c931e207ec0523f2df95dc5b89abb52ce2c260aa339bafc739b67b12f9bf`.
Raw captures and firmware stay outside Git.

## Next gate

Qualify longer reception/retirement before enabling cancellation. Cancellation
must prove that a future child is still pending, remove it with the evidenced
pending-list path, and retire its radio queue entry coherently. Do not skip an
entry merely because its SDU was delivered. ACL scheduling remains a later gate.

30-second follow-up:2999 groups,20993 starts/releases, rejected0/fault0,
final masks7f/7f/7f, clean1. Final valid3000/3000, missing2/2,
recovered28/28, decoder errors0. Image SHA256
`c4aa88e6ef0fd684126191930ded5394ce37386f3b81a448069aa87f83ebb6a8`.
Host gate and four pinned link checks passed. Missing counts are reported
without attributing them to RF or session boundaries.

## Pending removal checkpoint (2026-10-18)

CONFIRMED from ROM `r_sch_arb_remove`0x4002ff2e: mode0, when the object is not
active, searches the pending list at `sch_arb_env+0`, then the cancellation list
at+12; absent from both returns2. Head removal calls module+64 (relocation:
`r_co_list_pop_front`) and rearms through IP+1716. Interior removal uses module
+28 (`r_co_list_extract`). The extract helper at0x40003b94 follows node+0.
This extends the existing mode1 evidence; it does not remove radio queue entries.

Extended the no-radio preflight with a second seven-node round. Under controller
critical exclusion it verifies an empty/idle native list, inserts all seven,
removes slots0/2/4/6 with mode0 and checks exact membership after each removal:
7f->7e->7a->6a->2a. Traversal only dereferences the seven known static nodes;
foreign nodes/cycles fail. Each return0 is paired with list/active-pointer proof.
After80ms, the removed four produced no callbacks and surviving slots1/3/5
started/retired normally (ready2a). Allocation scope released cleanly. No radio
jobs exist in this cancellation round. Image SHA256
`c2c6e62807c8e757c8e7f1a7c3a60b0af5ebc13a41cffd0f1f574cd674e4cb9b`.
Full bounded playback/preflight session clean1,806 SDUs; no observed panic,
assert or watchdog. Pinned IDF/controller and chip identities unchanged.

Added component-owned `c3_radio_group_cancel_unpublished`: an exact generation
may become terminal only while PREPARED, with no native_pending/RX claim and a
confirmed reservation-removal receipt. PUBLISHING, QUEUED, stale, duplicate,
blocked and unconfirmed attempts are rejected. Host tests exercise mixed real
queue retirement and omitted copies. This helper is not connected to playback.

Remaining implementation: defer radio publication until each child start, so
successful reception can omit a later unprogrammed copy. Current playback still
programs all seven entries upfront. Removing just an arbiter node would not stop
its programmed radio activity; no live cancellation or ACL overlap is claimed.

## Deferred radio publication checkpoint (2026-10-18)

Added opt-in `C3_CIS_RE_SPLIT_DEFERRED_PUBLISH` (requires split reservations).
The first BIG remains unchanged. For later BIGs, the first child prepares all
seven component jobs but publishes only its own native radio entry. Each later
child start publishes its own entry through the qualified native programmer,
with independent producer/outstanding receipts. All copies and control are
retained. An earlier PDU may still be active at the next child start; its
metadata/deadline stays active until exact queue retirement advances it. No
RF/PHY or native descriptor layout changes.

CONFIRMED4-second receive test:401 groups,2807 starts/releases, rejected0,
fault0, clean1,804 SDUs,402 valid/BIS, lost0/0, recovered24/11, decoder errors0.
Image SHA256 `5e7ef34f39b6698a3d4f245ae5f61df579d43de71220726e1a7fc37a6f83f7a1`.
Host gate passed, including tests rejecting cancellation after publication and
mixed seven-job omission/retirement accounting. Those omission tests are pure
component tests, not live radio cancellation.

This replaces the upfront-publication restriction for the opt-in path only.
Live copies are not canceled yet. Next: wire exact accepted unencrypted SDU
identity to pending later-copy removal before its start callback; never cancel
BIG control or a copy that began publication. ACL-idle guards remain.

30-second deferred follow-up:3000 split groups,21000 starts/releases,
rejected0/fault0, final masks7f/7f/7f, clean1,6004 SDUs,3001 valid/BIS,
1 missing/BIS, recovered18/18, decoder errors0. Image SHA256
`f303e96222f8a5c7521ad63f32cfef3935e1cae6e361d861e02b119f3ef57ec7`.
Host gate and all four pinned link checks passed. New publication functions
linked into IRAM. Source PCM peak0; audible quality not certified by this run.

Cancellation admission must use exact current BIS/payload identity and accepted
header/length/CRC; encrypted streams additionally require successful MIC, never
just a copied ciphertext descriptor. Keep encrypted cancellation disabled until
that proof is available. All live copies remain enabled in this checkpoint.
