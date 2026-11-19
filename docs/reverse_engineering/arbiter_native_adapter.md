# Arbiter native-entry translation and explicit hook boundary

2026-11-14. Original pinned C3 rev3 ROM and `sch_arb.o` instruction evidence.
No device execution, firmware flash, native global/list write or hook invocation.

Original `sch_arb.o` SHA256:
`c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c`.
ROM/archive hashes and GNU evidence paths are recorded in
`global_scheduler_resume.md`. REA workflow applies; previous provider/soft-float
limitations remain. No new Ghidra decompilation result is claimed.

## Confirmed native returns and mutation ordering

ROM `r_sch_arb_insert` begins4002fc42. Duration/fine assertion paths precede
normal policy. Coarse-time shifts write candidate+4 at4002fd4e/4002fd5e and
4002fe94 BEFORE later deadline/conflict refusal can reach4002fd14. That refusal
sets a0=1. Successful list insertion/retry paths reach4002fef4/a0=0. The return
therefore is raw0success/raw1refusal for the observed default ROM policy, not an
internal C bool and not a guarantee of absent node mutation on refusal.

The archive `r_sch_arb_insert` has a status byte at stack+7 initialized0. Normal
failure stores1 at+114 or+2aa. Candidate+4 stores include+1a4/+1b0 and+2d6;
rejection can leave those tentative coarse values. Final return is a byte load
at+92. Native remove's independently recovered raw0/2 behavior is documented
in `arbiter_timer_cancel.md`; it cannot share insertion's0/1 or generic bool
mapping. In particular raw0remove can be a null/nonzero-mode no-op with retained
programmer/callback ownership.

Candidate flags, callbacks, intrusive link and fine timestamp are NOT rewritten
by the default policy's coarse shifts. Native successful list operations also
change intrusive membership and deferred victim state; staging a timestamp is
not a replacement for those operations or later lifetime evidence.

## Archive hook860 is not optional by naming

CONFIRMED archive insert+72..8c loads IP+860, invokes it with:

- a0=1 (pre stage)
- a1=address of status byte, initially0
- a2=candidate node

A nonzero return at+8c short-circuits native policy and returns the possibly
modified status byte. A zero return continues native processing. After native
critical-section exit at+178..17e, post stage+180..194 invokes the same hook with
a0=0, a1=status-byte address, a2=node. Its return register is ignored, but status
byte/node effects are not automatically ignored. Arbitrary override effects or
raw status values cannot be reconstructed from a symbol name.

Default `r_sch_arb_insert_hook` body is exactly `li a0,0; ret` (four bytes). The
original ROM insert has no archive-style hook860 call. These are distinct
supported profiles; installed entry and hook identities must be established by
the future native owner, not guessed from SDK version alone.

## Implemented supported translator

`c3_sched_arb_native_insert` consumes a stable common-prefix snapshot, component
active/pending snapshots, time and explicit profile/hook evidence. The evidence
is supplied by a trusted caller and cannot authenticate itself. Verified original
ROM/no-hook and verified archive/default-no-op profiles are supported. Unknown,
unverified or differently installed archive hooks return a distinct
`C3_ARB_TRANSLATE_HOOK_UNSUPPORTED` with output unchanged, rather than silently
skipping the hook or inventing its return/status/mutations. The default no-op
elision is explicitly recorded in successful translation output.

The translator uses the existing instruction-derived shadow scan and returns
its default-policy raw0/1 status plus a staged36-byte prefix. It changes only
staged coarse bytes+4..7, preserving all other submitted bytes, including flags,
opaque fields, callbacks, fine timestamp and next pointer. This includes raw1
refusals after a tentative coarse shift. Invalid/unsupported snapshots produce
no invented native return and leave output unchanged.

Raw0 has explicit blockers for required native list/active/timer publication and
for displaced-victim retry adaptation when applicable. Any coarse shift also
requires coarse writeback, even on refusal. The translator does not claim those
operations occurred. The existing shadow supports only its documented bounded
canonical pending/half-wrap domain. It does not identify native pointer equality
from request snapshots; the caller must separately prove candidate identity,
list membership, context lifetime and serialization.

`c3_sched_arb_native_remove` applies the existing guarded removal logic only to a
caller-owned STAGING bridge, returning raw32-bit0/2 and a separate side-effect
record. Internal model refusal remains failure to translate, never a guessed
native error. It makes no native node/list/global/queue changes. Raw0 still does
not authorize backing reuse. Native active/list publication and reentrant
unsupported cases remain separate runtime integration work.

No native entry function prototype, callback cast or controller route is added.
Overridden hook execution, full victim retry/list state, native timestamp/list
writeback, installed-route proof, actual ABI invocation and IRQ/IRAM timing remain
explicit incomplete gates before any native hook may return these policy codes.

## Validation and integration

Strict-warning ASan/UBSan focused test PASS: raw0/1/2 distinctions, early refusal,
initial shift then deadline refusal, conflict shift then refusal, successful
victim displacement/retry blocker, flags/opaque/fine preservation, default hook
profile and unknown override refusal, truncated/invalid/aliased inputs, removal
no-op/null/absent paths and wrong-generation atomic refusal. Fixtures are
synthetic, not native captures. Standalone pinned C3 GCC15.2 RV32 compile PASS.

Component source: `c3_sched_arb_native.c`. Host test sources:
`tests/test_sched_arb_native.c`, `c3_sched_arb_native.c`, `c3_sched_bridge.c`,
`c3_sched_native_event.c`, `c3_sched_events.c`, `c3_iso_scheduler.c`,
`c3_iso_arbiter_shadow.c`. No new native dependency or dynamic storage.
