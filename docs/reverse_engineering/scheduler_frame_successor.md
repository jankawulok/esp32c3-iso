# Required programmer-completion callback successor scope

2026-11-15. CONFIRMED original instruction/control-flow plus implemented software scope.
No native callback was run or route replaced.

## Native ordering

1. sch_prog.o:r_sch_prog_skip_isr+b6..c0 invokes selected callback with raw
   a0=coarse, a1=token/ID, a2=4 while that slot is still valid/count-held.
2. ROM frame callback status table at3ff19d58 contains entries4001b608,
   4001b612,4001b61a,4001b622,4001b628. Status4 selects4001b628, which loads
   IP+864. ip_funcs.o relocation+360 identifies r_lld_con_frm_skip_isr_hack.
3. That wrapper calls the base skip handler. ROM4001b536..542 removes the
   environment from the arbiter with mode1. The non-terminating branch updates
   its scheduling data and tail-calls IP+936 at4001b56a..5b2 with its link ID.
4. The installed r_lld_con_sched_hack loads lld_con_env[ID] into s0. At+2e8..2ee
   it passes that SAME pointer in a0 into IP+1712 (arbiter insert).
5. Only after the frame callback returns does the native programmer invalidate
   the old selected queue slot and decrement count at skip+d2..de.

Terminating branches instead dispatch cleanup. The observations above do not
assign guessed prototypes or make those paths interchangeable. Pinned artifact
hashes are in scheduler_kick_service.md; selected evidence stays outside Git.

## Original component gap (resolved by scoped admission)

c3_sched_engine_admit recognizes same-cookie predecessor identity only from the
calendar's pending cancellation callback. Registry add_successor requires the
predecessor to hold CALLBACK ownership only; bridge successor admission also
requires that exact cancellation pass. A programmer-completion callback can
therefore legitimately request a new logical event while its predecessor still
holds a programmer lease, but there is no explicit component scope for that.
Simply deleting duplicate-cookie checks or releasing the old programmer lease
before native invalidation would be incorrect.

## Implementation contract

- Enter a bounded frame-callback scope using the exact known queue slot/lease,
  callback target, token, coarse time and event generation. Capture exclusive
  native scope independently; prevent nested/reentrant unrelated dispatch.
- Keep the old programmer owner/backing held. Preserve any independent arbiter
  owner until its actual remove(mode1) transition is applied.
- Permit a separate immutable successor identity for that producer only while
  its exact frame scope is active and the required arbiter transition is known.
  Preserve ordinary duplicate-cookie and second-successor refusal.
- Do not publish the successor against an already-referenced physical backing.
  The existing backing-uniqueness guard still applies until old retirement.
- Close callback scope on exact return; retire the old programmer identity ONLY
  using its independent native clear/count/header receipt. Handle terminating
  cleanup separately; uncertain callbacks retain their old identity/leases.
- Collect each retirement boundary during a multi-entry native skip scan. An
  aggregate final queue image cannot prove individual callback/publication
  lifetimes or exclude callback-driven ABA.

This is implementation work, not evidence of a C3 hardware limitation. Native
callback execution, publisher/list handover, reset/sleep/coexistence and hardware
qualification remain additional gates.

## Implemented and validated

The engine now exposes frame_begin/frame_end with an exact serial/generation,
status, slot, held lease and timer epochs. Registry programmer-successor admission
requires PROGRAMMER ownership alone, following actual arbiter removal. The engine
limits successful admission to one successor per scope, even if it is removed.
Scope closure requires the original full software queue image and callback return;
it never frees the held programmer lease. All engine pop/skip paths refuse while
scope is live. Failed callback/queue/epoch evidence faults and retains ownership.

Host cases cover nested dispatch, stale tickets, early retirement, wrong family,
second admission, pool exhaustion/retry, changed queue/epoch, failed return, and
independently observed retirement after a successful return. Focused ASan/UBSan,
full host gate and all three C3 builds pass. Direct frame begin/end IRAM closure:
33 ELF functions, pinned ROM memset, no unresolved indirect sites. Linked ELF
SHA256: d36d5b9aadbb9beee7508dd054aa3eedfc8c6f9eb9dcb35a791da4b824653149.
No hardware execution, native callback invocation or route installation occurred.

Remaining: bind this scope around the actual native completion invocation,
capture each individual retirement during skip, and validate cleanup branches.
The caller must establish exclusive native observation; a boolean argument alone
is not evidence that interrupts/native ownership are controlled.

## Driver integration update

The outer component driver and default-OFF three-register native candidate are
now implemented; [driver evidence](scheduler_frame_driver.md) records their
validation and remaining native capture/retirement/installation requirements.
Completion claims persist until retirement, preventing repeated scope entry for
the same lease even when other slots complete in between.
