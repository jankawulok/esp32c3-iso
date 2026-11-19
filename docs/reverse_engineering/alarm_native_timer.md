# Default-off native HS/alarm timer binding

2026-11-14. No setter, readback, binding or hardware callback was executed. No
native route was changed and no firmware flashed. Private implementation only.

## Native contract and identity

The original pinned C3 rev3 ROM (hash/provenance in `arbiter_timer_routing.md`)
contains `r_rwip_timer_hs_set` at4002f214. Its public SDK linker alias is thunk
400014c4 in `esp32c3.rom.bt_funcs.ld`; the original thunk jumps to4002f214.
Native modules-table relocation+2d4 names this setter. Do not confuse it with
HUS at modules+2dc, public thunk400014cc and ROM body4002f2a2.

CONFIRMED setter instructions:

| Site | Operation |
|---|---|
|4002f21c|store coarse argument a0 into rwip_env+0|
|4002f22e|ffffffff selects disable path|
|4002f232..256|otherwise check upper coarse bits zero; assertion path if invalid|
|4002f260|write coarse operand to600310e8|
|4002f264..26c|mask400 write to60031018 and optionally6003138c|
|4002f270..27a|read/OR mask400 in6003100c|
|4002f286..29c|disable clears mask400 in6003100c, optional mirror write|

The optional mirror tests sdk_cfg_priv_opts+45(hex). Its public meaning and the
mirror-register hardware name remain UNKNOWN. The native call preserves those
operations rather than reimplementing them with direct writes. Only a0 carries
the HS setter input at the observed callsites; machine return is unused. No C
prototype for the undocumented setter is invented.

These findings use direct original GNU disassembly and module relocations.
Existing REA provider/soft-float limitations remain; no new decompilation claim.

## Binding implementation

`c3_sched_alarm_native_bind` defaults OFF under
`C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER`. Enabled compilation requires32-bit C3 and
ECO3 minimum revision. Binding requires normal task, component HS-owner epoch,
a separately supplied read callback and preallocated immutable context.

The generic route snapshot does not include modules+2d4. The binding therefore
uses its validated modules-table identity/range, explicitly reloads the live
modules pointer through volatile storage, checks the pointer matches the captured
identity, reads raw slot+2d4, and verifies it equals the SDK linker symbol loaded
with `la`. It reloads pointer identity afterward. Unknown patched setter targets
refuse; there is no fallback through an interior instruction or direct MMIO.
Actual callback/IRQ/route quiescence still must be independently established.

Before exposing the service, binding preflights the supplied current readback.
Either enabled mask400/sleep mirror/compare must agree, or disabled mask/sentinel
must agree with stale compare ignored. A disabled/stub or failed reader cannot
produce a bound setter. The command service still independently validates every
post-set readback and fresh time. Matching software epoch cannot prove actual
route handover or controller-awake state.

The native set operation rechecks owner/task/route and coarse range, then places
coarse in raw a0 and calls `r_rwip_timer_hs_set` with explicit caller-saved
register/memory clobbers. Return true means invocation returned, not successful
programming or retirement. The time operation reuses the existing evidence-backed
`c3_bt_probe_time_read`. Read rechecks route/owner before forwarding to the supplied
read-only observer. No IRQ masking, route installation, reset/retry, allocation,
ISR logging or automatic application binding is added.

## Independent read-only experiment

`c3_sched_alarm_native_readback` is separately gated by the existing default-OFF
`C3_CIS_RE_SCHED_TIMER_MMIO_READBACK`. It can compile without enabling the native
HS setter. Task/controller-enabled status, actual caller-owned DRAM output and
verified HS route identity are required. Caller additionally proves awake state,
source lifetime and exclusive serialization; those are not inferred from flags.

It reads6003100c, rwip_env+0 and600310e8 twice with full RISC-V I/O fences, then
uses the alarm service's pure pair helper. Unequal observations leave output
unchanged. No controller/device writes, IRQ clear or timer calls occur in this
reader. The callback's opaque context is ignored.

Read/echo semantics of600310e8 and race coverage are still UNQUALIFIED on silicon.
Two equal observations do not rule out ABA, pending IRQs or other state changes,
and cannot authorize actual sleep/timer takeover. Control-mask/sleep coupling is
separate from the HUS path; neither readback substitutes for the other. No player
or default controller path invokes these experiments.

## Validation and integration

Focused host strict Clang ASan/UBSan test PASS verifies disabled binding/readback
refuse without changing output. Actual C3 diagnostic compile flags independently
compile native-HS ON/MMIO OFF, both ON, and readback-only configurations. GNU
object disassembly confirms an a0 load followed by relocation-based HS setter
call; readback sampling contains loads at the pinned operands and I/O fences.
These are compile/synthetic results only. No native function executed.

Root integration needs source `c3_sched_alarm_native.c`, default-OFF
`C3_CIS_RE_SCHED_NATIVE_ALARM_TIMER` with C3+route-snapshot guards, and host suite
`tests/test_sched_alarm_native.c` + `c3_sched_alarm_native.c`. Keep the existing
MMIO probe option independently gated and OFF by default. Actual HS service
runtime use still requires qualified readback, awake/serialization/route proof,
IRQ/cache/IRAM timing and separate HS handover. Do not claim these from a build.

Artifacts stay under `/private/tmp/c3-alarm-native-*`, outside Git.
