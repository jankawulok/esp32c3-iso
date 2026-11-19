# ISR-only clock binding and hidden OSI dependencies

2026-11-14. `C3_CIS_RE_SCHED_RT_CLOCK` defaults OFF and requires C3 plus core RT
placement. Existing task-only timer/alarm/callback bindings retain their guards.
No firmware flash, native clock/IRQ execution, route installation or device test.

## Original evidence

CONFIRMED rev3 ROM SHA256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Getter SDK thunk400014b4 -> ROM body4002ee5c. Important original instructions:

| Address | Observed operation |
|---|---|
|4002ee5c..ee7a|request clock capture through6003101c bit31; poll until it clears|
|4002ee7e..ee88|load r_osi_funcs_p and invoke raw slot+0x14 (20bytes)|
|4002ee8a..ee96|read sampled6003101c/60031020 operands and invoke OSI+0x18 (24bytes)|
|4002ee98..eeb2|a1=624-raw fine, a0=coarse masked28bits; restore/return|

This is not a pure register load: the native getter requests a hardware capture,
polls, and calls two critical-section hooks. No timeout is added or ROM behavior
replaced. Polling latency, awake/lifetime requirements and sleep compatibility
remain UNKNOWN until hardware qualification.

Pinned IDF `components/bt/controller/esp32c3/bt.c` SHA256:
`f0e7619eae5473cf4e3e39d2644c98ca46d3878cffcede1971f01e27ba8c2292`.
Its source declaration and initializer establish:

- OSI magicFADEBEAD, version0001000B.
- Raw+20 `_global_intr_disable`, raw+24 `_global_intr_restore`.
- Both wrappers are IRAM functions. They select ISR/task critical macros using
  `xPortInIsrContext`, rather than requiring a normal task unconditionally.

SDK RISC-V port source shows the C3 single-core `xPortInIsrContext` reads
`port_uxInterruptNesting[0]`; actual ELF places that code in IRAM and its counter
in DRAM. No guessed native table structure or source-level getter prototype was
introduced. The getter still uses its confirmed raw a0/a1 return convention.

## Implemented binding

`c3_sched_rt_clock_native_prepare` is task-only and checks controller enabled,
separate fixed DRAM HS/HUS owner records and their component epochs, stable live
modules/OSI pointer identities, getter slot+2c4 against the SDK thunk, exact
magic/version and critical slots against an independently supplied same-image
expectation. Targets must be nonzero/even and in IRAM or executable ROM; DROM and
flash are not accepted as executable critical-hook code. Context must remain
immutable and alive while bound. Preparation itself does not call the getter.

`native_bind` exposes an ISR-only reader with that preallocated context. Each
read requires ISR context and MSTATUS.MIE=0, rechecks identities/slots/epochs,
checks disjoint DRAM outputs against known context/owner/table/global-pointer
storage, calls the original SDK thunk, then revalidates and publishes coarse/fine
only on success. Task execution refuses; there is no task fallback or handover.
Failures leave outputs unchanged and propagate through the engine's existing
clock-failure handling when integrated.

An enabled controller is not proof that its radio is awake; an ISR nesting count
is not proof that the caller is the intended Bluetooth route. Native installer
entry/context and lifetime/sleep ownership remain prerequisites. A software epoch
cannot authenticate those facts. No new ISR entry invokes this binding yet.

## Same-image expectation manifest

`tools/check_scheduler_clock_bindings.py` reads the actual ELF symbol table and
compiled `osi_funcs_ro` bytes. It verifies header values, exact+20/+24 pointer
matches to named SDK wrappers, wrapper IRAM sections and getter thunk identity,
then emits expected routes plus input ELF SHA256. Missing/ambiguous symbols,
incomplete bytes, different targets/version or flash wrappers refuse. It does
not adopt arbitrary live targets as the expected values.

```sh
python3 tools/check_scheduler_clock_bindings.py \
  --elf /path/to/the-exact-deployed.elf \
  --objdump /path/to/riscv32-esp-elf-objdump
```

These private expectation addresses vary with the link image. Do not reuse a
manifest from a different build. The manifest is inspection data, not runtime
proof of table contents, allocation lifetime, controller wake state or ownership.
It is not a new public application/ISO API or an automatic bootstrap mechanism.

## Static closure checks

A separate retained RT-core diagnostic enables the clock flag and force-retains
prepare/bind so the reader survives GC. No application code calls it. Final
combined linked audit of the reader plus both named SDK critical wrappers PASS:
25reachable ELF functions/1828summed bytes in IRAM, three pinned ROM targets and
no unresolved indirect sites in the audited ELF portion. The ROM targets are the
clock getter, itoa and strlen; the latter belong to existing SDK error paths.
No task-only timer/callback adapter is called by the reader.

ROM getter internals are not automatically traversed by the generic audit. Its
two OSI call sites were followed explicitly using original ROM, SDK source and
the same-image compiled table. Existing SDK assert/error behavior is preserved.
This is static code evidence, not hardware IRQ timing, arbitrary-ROM closure,
data/stack proof, runtime table provenance or permission to activate a route.

## What remains among the eight supplied sites

| Existing sites | Current status |
|---|---|
|engine clock + HS/HUS service clocks (3)|concrete ISR-only clock candidate implemented; actual composite context wiring and hardware qualification still pending|
|HS/HUS setters (2)|separate shared-context ISR candidates implemented, default OFF and not installed|
|HS/HUS readbacks (2)|paired ISR candidates implemented; register-read semantics, context and sleep ownership unqualified|
|callback invocation (1)|task-only raw-call seam; actual LLD context/backing verifier and ISR stack still pending|

The core's eight indirect sites are NOT automatically resolved merely because
one compatible clock binding exists. Composite driver/service contexts must be
wired and independently verified; do not mix the new reader's context with the
old task-native setter context by casting pointers.

## Verification

Host strict-warning ASan/UBSan PASS for unaligned prefix parsing, all truncated
lengths, magic/version/zero/odd target refusal, aliases and native-OFF behavior.
Four manifest parser tests cover exact compiled fields, mismatches, missing/
ambiguous/flash symbols and excluding the ASCII column from objdump hex bytes.
Normal/diagnostic default-OFF builds and isolated enabled retained link/placement
checks are recorded in `../validation.md`. No hardware reader or critical hook
was executed by this work. Artifacts stay `/private/tmp/c3-clock-*` outside Git.

Timer candidates and their independent qualification limits: [scheduler_rt_timers.md](scheduler_rt_timers.md).

## Excluded task entry gate — 2026-11-15

Added default-OFF `C3_CIS_RE_SCHED_EXCLUDED_TASK_ENTRY` and validation-only
`c3_sched_rt_clock_excluded_ready`. It requires MIE=0 and the existing native
clock-route/owner/epoch checks, plus ISR context or a non-null current FreeRTOS
task pointer. This is neither task identity authentication nor proof of awake
controller state. Entry-specific qualified verifiers still supply those facts.
The existing native clock getter binding remains strictly ISR-only.

CONFIRMED pinned source: `tasks.c`417..495 defines `TCB_t` as
`struct tskTaskControlBlock`, then the volatile pointer array `pxCurrentTCBs`.
Public `task.h`93 defines `TaskHandle_t` as a pointer to that same opaque struct.
The adapter declares only `extern TaskHandle_t volatile pxCurrentTCBs[]`, reads
one pointer on single-core C3, and never declares/dereferences a TCB layout.
In the retained ELF, `xTaskGetCurrentTaskHandle` is in flash and consists of a
load from the four-byte DRAM `pxCurrentTCBs` object followed by return. Using that
source-backed pointer access avoids calling the flash getter in an excluded
cache-independent entry path. Addresses vary across builds; no address constant
is transplanted or used by the new code.

Pinned RTOS source SHA256:

- tasks.c: `193c3d8379acc847097632da8e6d4dd2ee0bf8e069d78979d68dd26b653d48df`
- task.h: `34fa5db62cfcb5b0007d3a3b79eabd4217554f8f8201f7f43dac68592fe0fb04`
- RISC-V port.c: `e7da2294a2b418fb0445513e39d361aaed0713c23f7de44f10a2aebaf4deb0f2`

C3 controller `bt.c`905..920 selects task/ISR critical macros in its OSI hooks.
Single-core port.c602..632 saves the previous interrupt mask at the first nested
entry and restores it on the final exit. This supports preserving an already
cleared MIE around nested native critical sections; it is source evidence, not a
measured runtime result. The outer slice thunk saves/restores its own incoming
MIE separately. No TCB field, ROM getter or MMIO read is needed by this new gate.

Arbiter and auxiliary native publication bindings now have a separate default-
false `allow_task_excluded` policy. They reject that policy unless the feature is
compiled and check it across verifier calls. Default ISR behavior is preserved.
No existing player enables either new policy. Indirect verifiers, task identity,
blocking/latency, reset/wake and whole-call data/cache closure remain unqualified.
Hardware tests must check task/ISR entries with incoming MIE both0 and1, nested
native critical sections, output readback and failure-retention behavior.

## Separate excluded reader — 2026-11-15

Added opt-in `c3_sched_rt_clock_excluded_now` for task-capable timer services. It
shares the unchanged native getter/output validation sequence with the existing
ISR reader, selecting the excluded gate explicitly. Existing bind/native_now
still select the strict ISR gate; there is no implicit fallback. Both pre/post
context checks and owner/route checks apply, and output alias with the current-
task pointer array is refused. Native polling/OSI behavior and its unqualified
latency are retained. New RT timer policy must be set on fresh state before bind;
no rebinding/uncertainty reset is introduced. See
[removal/timer composition](scheduler_remove_entry.md).
