# ISR HS/HUS timer service candidates

Date: 2026-11-14. No device execution, route installation or flashing.

## Evidence and scope

Pinned IDF commit: `fff9895c82d744c7237be8847347bdd1b07c6643`.
C3 controller archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
ECO3 ROM ELF SHA256:
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.

CONFIRMED from original ROM instructions and controller call sites:

| Role | SDK thunk / ROM body | Inputs | Mirror and compare operands |
|---|---|---|---|
| HS | `400014c4` / `4002f214` | coarse in a0 | rwip_env+0, control6003100c mask400, compare600310e8 |
| HUS | `400014cc` / `4002f2a2` | coarse/fine in a0/a1 | rwip_env+4, control mask800, compare600310ec/f0; raw fine=624-fine |

Addresses are hexadecimal. `4002f2aa` is an interior store, not an entry.
Modules slots+2d4/+2dc must match SDK thunk identities. The implementation calls
SDK symbols, preserving native IRQ/config-shadow side effects; it does not jump
to recovered body addresses or substitute raw compare writes. Return values are
ignored. A returned invocation is not successful timer confirmation.

Native invalid-parameter branches can reach assertion hooks. Guards require
28-bit coarse values and HUS fine<625, or the disabled coarse sentinel UINT32_MAX
with HUS fine0. These guards cover the recovered valid-input branches; they do
not prove the controller is awake or that a timer belongs to this caller.

## Component implementation

`c3_sched_rt_timers.c` adds a separate default-OFF `C3_CIS_RE_SCHED_RT_TIMERS`
option requiring RT_CLOCK and RT_PLACEMENT on C3. Its 148-byte fixed context owns
an immutable prepared clock copy, paired readback scratch, busy and uncertainty
flags. Both service tables share that context. These are component-owned C
structures, not reconstructed native layouts.

Task-only binding requires fresh zeroed storage, enabled controller, disjoint
DRAM outputs, same-image prepared clock and exact installed setter slots. It
preflights current operands twice under saved/restored MIE, with I/O fences,
without calling getter/setter or acknowledging IRQs. It publishes outputs only
after consistency and route checks. A bound or uncertain context cannot rebind.

ISR services require ISR context, MIE clear, matching owner epochs, table/OSI
identities and critical hooks. They reject aliases into context/owners/tables,
known mirror fields and global pointer slots. HS/HUS readers double-sample into
fixed scratch and preserve caller output on failure. Changed context or
inconsistent observations latch uncertainty. No allocation or logging is added.

The engine clock and two service clocks, two setters and two readbacks now have
concrete ISR candidates. They are not automatically wired into a native owner.
The existing task-only adapters remain task-only. The native callback/context
verifier is still separate and incomplete.

## Verification and limits

CONFIRMED: focused strict-warning ASan/UBSan tests pass, including target bounds,
disabled sentinel and default-OFF output preservation. Full receiver host gate,
normal and diagnostic C3 builds, and enabled retained RT link build pass.

Linked direct-placement audit of five service roots plus both SDK critical
wrappers passes: 46 ELF functions, 3464 summed function bytes, no unresolved
indirect sites in that selected ELF graph, five pinned ROM targets. ROM getter
OSI calls and setter branches were checked separately in original disassembly;
the generic audit does not traverse ROM internals. Existing SDK error paths
remain. Same-image clock manifest extraction also passes.

Actual C3 compilation reports 16-byte own frames for the five service roots,
96 bytes for the output guard, and 240 bytes for task-only binding. These are
individual compiler frames, not combined ISR stack bounds. The configured ISR
stack remains unchanged; nested native/callback/ROM paths need qualification.

UNKNOWN: hardware readback echo semantics, actual timer/IRQ latency, controller
awake and backing lifetime, combined stack, cache/data safety under real native
ownership, sleep/coexistence and reset behavior. Matching operand snapshots do
not resolve those gates. No route or player uses this service, and hardware
behavior was not tested. Build logs, audit JSON, object files and vendor artifacts
remain under `/private/tmp`, outside Git.

Next: qualify native callback dispatch and context/backing lifetimes, then bind
one composite owner before considering installation or hardware experiments.
