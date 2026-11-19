# Native kick polling and two-to-one skip receipts

2026-11-15. No flash, device access, live native poll, flag clear, skip call or
scheduler route installation in this batch.

## Original evidence and identities

Pinned IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Fresh archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Fresh sch_prog.o SHA256 `f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c`.
Original extraction/disassembly and linked helper bodies are under
`/private/tmp/c3-kick-evidence`. No new REA/Ghidra export is claimed.

CONFIRMED static instruction/relocation data:

- ble_evt_kick_delay_get loads one unsigned byte into a0; it consumes no input.
- ble_evt_kick_delay_update stores the low byte of a0 to the SAME anchor.
- Common BLE packer late path+1bc..1fa stores1 to that byte and writes raw
  state6 into the selected hardware descriptor control bits. Init clears it.
- Arbiter start+11a..13a checks nonzero, clears through updater(0), then invokes
  installed IP+6d0 skip with raw a0=255, before continuing the event loop.
- Skip+58..6a, on reaching producer with exactly one entry remaining, writes
  producer=(consumer+1)&15. Callback is invoked at+b0..c0 BEFORE validity/count
  retirement at+d2..de. Multiple selected entries can invoke multiple callbacks.

The actual linked getter/updater bodies each remain10 bytes in IRAM and access
one identical DRAM byte (image-specific address recorded in disassembly).
The implementation calls the SDK getter symbol through raw a0, without guessing
an original C prototype or hardcoding that byte address.

## Implemented zero-flag branch

Default-OFF `C3_CIS_RE_SCHED_RT_KICK` requires C3 RT clock/placement. The explicit
`c3_sched_kick_native_poll` candidate requires ISR/MIE-clear context, disjoint
DRAM engine/dispatcher/clock, both exact timer-owner epochs and the current
pending completion ticket/serial. The getter must resolve into IRAM.

It samples the original native getter twice with a memory fence and rechecks
context. Stable zero can complete the existing component post-start barrier.
Stable ANY nonzero byte returns SKIP_PENDING, leaving flag, barrier, queue and
leases unchanged. Changing/out-of-byte values or unexpected context change
latch component uncertainty with the barrier retained. It adds no logging,
allocation, radio-register operation, timer setter, flag updater or native skip.
No native route or caller uses it automatically; task invocation refuses.

`c3_sched_dispatch_start_pending_matches` supplies non-mutating component-state
validation shared with start_complete. That check alone is not native kick
observation. The pure byte-pair classifier likewise does not authenticate data
origin or authorize completion without the guarded native observation scope.

## Fixed native skip producer normalization

Previously the observer/lease matcher accepted single state6 retirement only if
producer was unchanged. Native skip can instead normalize producer after its
scan when a two-entry queue becomes one. The old matcher therefore refused an
evidenced native shape; no new live failure is claimed.

Observer and programmer matcher now ALSO accept the exact two-to-one case:

- one selected valid slot becomes invalid, count2 becomes1;
- consumer follows the existing selected-head/non-head rule;
- producer becomes after.consumer+1 modulo16;
- every other copied byte remains unchanged;
- full snapshot geometry, selected hardware state6, exact lease/key/token/
  callback/coarse/backing and independent scope rules still apply.

Both per-retirement unchanged-producer and scan-end normalized-producer receipts
are supported. Arbitrary producer changes, callback-driven queue mutations,
multiple retirements in a final-only image and invalid consumer-hole shapes
remain UNKNOWN. This is a receipt correction, not a native skip implementation.

## Validation

PASS: strict-warning ASan/UBSan byte-pair/OFF, dispatcher, programmer observer
and engine suites; full receiver host gate; normal/diagnostic default C3 builds;
enabled retained RT link. Byte classifier covers all65536 pairs. New skip cases
cover1680 sparse non-head configurations plus224 adjacent-survivor head cases,
all ring positions and wraparound. Engine cases retain the surviving physical
lease, apply the exact tail receipt and later pop that survivor normally.

Enabled native-poll direct placement audit PASS:41 ELF functions/4244 summed
bytes, no ROM or unresolved indirect targets in that selected graph. Own poll
and ready frames48B each; raw getter adapter16B. No combined ISR stack, native
entry, wake/lifetime, field ownership or timing qualification follows from this.
The enabled poll has NOT executed on the C3. Last tested silicon elsewhere is
C3rev0.4; no new revision query or crash/assert/reset test here.

Artifacts `/private/tmp/c3-kick-*`, outside Git. No player path or live scheduler
changed. Source/host evidence is CONFIRMED; native runtime behavior remains UNKNOWN.

## Remaining nonzero branch

It cannot yet be enabled safely by just calling the installed skip route. Its
callbacks can reschedule the same LLD node before the old queue slot retires.
The engine currently supports same-cookie successors only during cancellation
callback scope, not programmer-completion callback scope. That is a concrete
missing software contract. Frame-scope successor admission and per-retirement
capture must be implemented before completing the nonzero native path; see
[scheduler_frame_successor.md](scheduler_frame_successor.md).
