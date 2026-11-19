# Successive preparations and native skip retirement

2026-11-14. Read-only original-artifact analysis plus component implementation.
No flash, native route installation, live callback, MMIO or skip-ISR execution.

## Original artifacts and confidence

CONFIRMED static instruction/relocation evidence from pinned IDF controller
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`:

| Original member | SHA256 |
|---|---|
|sch_arb.o|c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c|
|sch_prog.o|f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c|
|ip_funcs.o|35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f|

Fresh GNU extraction/disassembly is outside Git under
`/private/tmp/c3-start-skip-audit`. Native-provider limitations previously recorded
remain; no new Ghidra/REA decompilation or runtime observation is claimed.

## Start loop and active pointer

`sch_arb.o:r_sch_arb_event_start_isr_hack`:

- +0x110 loads popped node+24; +0x112 writes that node to env+8; +0x116..118
  conditionally invokes the callback with the popped node still in a0.
- +0x11a calls `ble_evt_kick_delay_get`. When nonzero, +0x124..12a calls
  `ble_evt_kick_delay_update` with a0=0, then +0x132..13a calls IP+6d0 with a0=255.
- +0x13c..140 reloads the pending head and loops back to preparation checks.
  It does not wait for the former active programmer descriptor to retire.
- The routine samples time at +0x1e..30 and retains it in this native pass.
  Component event steps deliberately resample per call; they are not a claim of
  instruction-identical ISR replay or live interrupt timing.

`ip_funcs.o` relocation identifies +6d0 as `r_sch_prog_skip_isr`. It is NOT the
ordinary end handler. The separate patched end wrapper invokes +8fc hardware
reset try, +904 end handler, and +900 state reset. Do not substitute that wrapper
for the skip path merely because both can eventually retire queue entries.

## Skip routine: a non-head retirement is possible

`sch_prog.o:r_sch_prog_skip_isr`:

| Relative instruction range | Observed operation |
|---|---|
|+0x1c..3e|load count at env+258; zero count reaches software assertion line506|
|+0x40..58|start scan at consumer+256; bound scan by producer+257 and count|
|+0x84..94|select software slot using index*16 and check slot+12 validity|
|+0x96..ac|read selected hardware halfword via platform+bc; test `(word>>3)&7 == 6`|
|+0xb0..c0|if callback present, a0=slot+0 coarse, a1=slot+8 token, a2=4; invoke slot+4|
|+0xc2..ce|advance consumer to `(selected+1)&15` only if callback left it equal to selected|
|+0xd2..de|clear selected slot+12 validity and decrement count|
|+0xe2..e6|advance scan index and continue|

The scan can pass an earlier valid slot whose hardware state is not6 and retire a
later state6 slot. Thus requiring every retirement to pop the consumer is an
incorrect generalization for the skip path. State6 is a raw tested field value;
its broader RF meaning is UNKNOWN here. The incoming literal255 is not used as
an unconditional "retire everything" command by the analyzed body.

The native routine also has producer adjustment and empty-queue software-request
branches. The two-to-one producer adjustment is now recognized (2026-11-15, see
scheduler_kick_service.md); these are not generic queue pops. Callbacks may alter queue
headers; a final snapshot alone cannot recover each callback's internal lifetime
or rule out ABA. Those paths remain integration work.

## Implemented component transitions

`c3_sched_bridge_prepare_next` atomically stages a DUE pending head and the
active-pointer supersession. It releases only the former arbiter lease. A former
programmer-owned record moves into retained storage; an event with no remaining
owners retires. Callback-in-progress, uncertainty, WAIT/LATE and invalid scratch
refuse without changing target/output. The legacy idle-only prepare API remains.

The engine uses this transition for successive preparations. It does not write
native env+8 or native next pointers. The next timer may now be validated while
an active record remains, provided its start callback returned and no open cancellation pass or
uncertain state blocks dispatch. This is not timer ownership transfer or proof
of radio completion. Old timer checks unnecessarily treated any active record
as a reason to stop next-event timer programming.

`c3_sched_program_observe_skip` recognizes exactly one state6 retirement with
unchanged producer (or the recovered two-to-one scan-end normalization), preserved
slot bytes except selected validity, a count reduction of one, and the documented
consumer update. It checks full pre/post
queue geometry. Callback-driven header changes, multi-retirement final images,
unknown phases and malformed transitions remain UNKNOWN. Observations where the
native consumer temporarily points at an invalid hole are outside this subset.

`c3_sched_programmer_skip_observed` and `c3_sched_engine_skip_observed` apply that
receipt to the exact key/callback/token/coarse/backing lease. The engine requires
independently controlled exclusive scope and a pre-image matching **all** held
leases. Neither a kick flag nor hardware state alone authorizes retirement. The
hardware halfword's actual selected-slot identity and capture time remain caller
proof obligations; this code never reads it or calls the native skip routine.

## Validation

Focused strict-warning ASan/UBSan tests PASS: three successive preparations with
three distinct outstanding programmer leases; the no-publication case; WAIT
preserving current active state; exact skip of the middle lease; wrong-state and
missing-scope refusal; later head pop across the resulting hole; independent
final cleanup. Timer tests prove an in-progress callback refuses a setter call,
while its confirmed return permits arming the next pending event without dropping
current arbiter/programmer ownership.

Observer tests cover 13,312 skip-phase cases across all16consumer positions,
depths2..14, every selected offset and all8raw state values, plus forbidden byte
changes and distinction from ordinary pop. These are synthetic fixtures, not
live skip receipts. Full gate/target build results are in `../validation.md`.

Remaining before native activation: actual skip callback-boundary interception
and per-retirement evidence, native active/list publication, IRQ/cache/IRAM
closure, live deferred-cancel/start-loop routing, timer/sleep/coexistence handover,
reset/disable/reinstallation and hardware qualification. No native scheduler route
has been replaced by this work.
