# Arbiter insertion, conflict and retry composition — 2026-11-15

## Evidence

Pinned C3 ECO3 original ROM/archive identities are recorded in
[arbiter entry reconstruction](arbiter_native_adapter.md) and
[whole-list reconstruction](arbiter_whole_list_shadow.md). Original disassembly
was reused and cross-checked; no ROM/controller code was executed.

CONFIRMED original insertion paths:

- ROM4002fc42 entry consumes candidate a0, returns policy0/1. Candidate coarse
  writes occur before some eventual raw1 refusals. No raw1-to-internal-bool map.
- ROM4002fec0..fede transfers the contiguous victim run to the deferred list.
- ROM4002fee0..fef4 inserts after a kept predecessor;4002ff14..ff2a inserts at
  head and invokes IP+6b4 timer programming before reaching the success path.
- ROM4002fef6..ff08 calls IP+6a4 retry only when this insertion displaced victims.
- ROM4002fa00..fb50 ages/reinserts deferred nodes. Remaining deferred work tailcalls
  modules+2c0 at4002fa6c..72, resolved to `r_rwip_sw_int_req`.
- ROM4002f4b0..f4ea consumes no incoming argument register. It performs native SW
  interrupt/control/wake writes; return register is not a success status.
- ECO3 insertion thunk40001500 contains word7422e06f (`j4002fc42`). The same-image
  linked symbol is40001500, but the project also GNU-wraps insertion. New code
  does not call/adopt a wrapped insertion target as original-ROM evidence.

## Implemented service

`c3_sched_insert_service` joins captured policy translation, engine admission,
coarse-only candidate writeback, independent list/node publication, confirmed
new-head timer rearm, displaced-event retry and native software-IRQ request.
All scratch is fixed/preallocated, including policy inputs and decoded snapshot.
Family/cookie/hook evidence is supplied independently; no symbol-name classifier.

Native policy refusal1 still completes the final tentative coarse writeback,
when needed. Success0 is returned only after required side effects complete.
Internal pool exhaustion, duplicate identity, unknown profile, failed publication,
failed timer/IRQ request and unsupported retry are not mapped to policy refusal.
Unconfirmed effects retain fault/ownership rather than roll back or fall through
to a second scheduler. No callback is executed by the service's retry pass.

Order follows original instructions: candidate/victim publication, head-only
confirmed timer update, conditional retry/publication, then SW request if deferred
work remains. Pre-existing deferred nodes are not aged merely because a new
insertion succeeded without displacing victims. Retry writes every aged record,
even one which fails its deadline and remains deferred. Original admission
snapshots remain immutable; current geometry/options are published separately.

## Two corrected integration restrictions

1. Added `c3_sched_engine_admission_identity` before policy and refusal writeback.
   A queued/held duplicate can no longer have its native coarse field shifted
   by a refusal without corresponding model admission. Only the exact supported
   callback-only or frame-programmer predecessor may admit a fresh same-cookie
   successor. A second successor and family mismatch refuse.
2. Timer validation previously refused any start-callback-pending state. Native
   insert can reprogram the pending timer from that callback. Stable future-head
   timer validation now permits this while retaining callback ownership, exact
   revision/owner/readback checks and refusal of cancellation-pass/uncertain
   states. A host test exposed this software restriction; no hardware failure
   occurred. Dispatch itself remains non-reentrant.

Engine retry now permits only known start, alarm or frame-completion scopes when
its dispatch-busy flag is set. Unknown busy scope, cancellation dispatch and busy
timer commands still refuse. The retry helper requires every touched event to
be arbiter-only, preserves active/programmer/callback records and never retires
physical leases. Dedicated tests exercise all three permitted callback scopes.

## Disabled native entries

Default-OFF `C3_CIS_RE_SCHED_INSERT_NATIVE` supplies IP+6b0 insertion and IP+6a0
conflict ordinary call-compatible targets. It reuses the permanent bound removal
owner for clock/timer/publication/ownership services, avoiding a second timer
owner. Bind the removal owner first; discovery/binding never patches tables.

Initial native profile is intentionally original ECO3 ROM/no-hook only. The
independently captured original target must be40001500 and its pinned jump word
must match. Unknown/archive override profiles are not silently elided. The pure
policy service retains its separately evidenced default archive/no-op profile,
but that does not qualify the native wrapper for archive interposition.

The required resident `source` provider must prove allocation/lifetime, actual
producer family and original profile for each node. It must be bounded/read-only
and may not reenter the controller. No implementation is inferred from callback
names. Sources are captured twice and compared before/after provider calls;
provider outputs are zeroed first to reject incomplete metadata. A separate entry
busy flag protects snapshots before the inner service becomes busy.

Candidate writes compare all36 expected bytes, preserve everything except
coarse+4..7 and read back the complete prefix. Deferred options/priority/coarse
updates use the existing verified publication driver. SW request verifies live
modules+2c0 against the exact linked native helper before/after a raw no-input
call, retaining its native hardware side effects. A returned request is not proof
that its interrupt was processed. Interrupt exclusion is saved/restored and the
shared owner's separately opted-in task/ISR qualification remains mandatory.

Native conflict entry qualifies/captures both source nodes, supports equal input
identities, computes original raw classes0..5 through the captured-prefix codec,
and rechecks both snapshots before returning. It makes no controller writes.
It retains the existing recovered625..400000HUS duration/input domain; invalid
or unqualified input is not turned into a fabricated conflict class.

Untranslated/unconfirmed native entry traps after latching trustworthy ownership
faults instead of returning an invented status that could authorize native reuse.
No trap was executed. Stop and analyze any future trap before further tests.
No route installation, native execution or flashing occurred.

## Validation and remaining gates

Focused strict-warning ASan/UBSan engine, raw arbiter and timer suites PASS.
Fixtures cover raw0/1 and shifted refusals, coarse-only preservation, head versus
non-head rearm, retained/aged/reinserted victims, SW request failures, capacity
exhaustion, queued duplicates, hook refusal, all six numeric conflict classes,
input/output aliases, and native-OFF output preservation. Start/alarm/frame
nested insertion tests preserve old programmer leases; cancellation/unknown
reentry remains blocked. Publication/timer fixtures are synthetic, not radio
or hardware readback qualification. Full receiver host gate PASS.

Normal, diagnostic and retained enabled C3 builds PASS. Selected insertion/
conflict/publication/clock/write/rearm/SW direct placement passes: 153 ELF functions,
32146 function bytes, 22 unresolved indirect sites. This root set differs from older
checks and is not full callback/data/ROM/stack/timing closure. Retained ELF SHA256:
`13b3bcb3ae6c771397ac773825c21001ff2d21846b950a8ba5bfb06d77fad642`.

RV32 static frames: service112B, native insertion48B, native conflict48B,
candidate writeback32B, raw conflict codec160B. These are individual compiler
measurements, not aggregate IRQ/task stack bounds. No RT heap/logging added.

Still required before global replacement: actual qualified source providers,
remaining native retry/cancellation/preparation/init/alarm/planner entry routes,
complete atomic takeover/restore, native reset/sleep/wake integration, entire
call/data/stack/timing qualification and hardware tests. The programmer, LLD,
PHY/calibration/encryption services remain retained. No complete scheduler or
CIS support is claimed by these disabled entries.
