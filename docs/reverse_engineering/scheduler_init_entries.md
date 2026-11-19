# Scheduler initialization and default insert-hook entries — 2026-11-15

Implemented component-only reconstruction and default-OFF native targets for
IP+6ac arbiter init, +6e0 planner init, +704 alarm init, +728 slice init and +860
canonical default insert hook. No route installed, native call/trap executed,
controller state changed or firmware flashed during this work.

## Original evidence

Pinned original ECO3 ROM and controller archive identities are recorded in
`global_scheduler_resume.md`. This work reused the original read-only GNU
instruction exports and checked Ghidra output against them, not inferred types.

| Original body | Confirmed operation |
|---|---|
|4002fbfa..fc40 arb init|subtract1 from a0, truncate byte, initialize only if result<=1; list-init arb roots+0 and+12; clear active pointer+8|
|4003052c..0556 plan init|same low-byte reason test; clear standalone time-MSB byte and planner roots8; **does not clear conflict pointer**|
|4002f74a..f76c alarm init|same reason test; initialize alarm roots8|
|400311ce..124a slice init|same reason test; clear96-byte environment; set foreground and result deadline toffffffff; get tag23 with requested length byte2 into cleared halfword+92; nonzero status selects22500; copy max halfword into result+4|
|archive .text.r_sch_arb_insert_hook|exact4 bytes `01 45 82 80`: return0, no native input/status/node access|

The reason rule is the machine operation `((a0-1)&255)<=1`. It deliberately
accepts raw257/258 like1/2; other low-byte reasons do nothing. All four supported
native init entries have no return-value contract. No reset reason names are
inferred from numeric constants.

## Pure model adapter

`c3_sched_init_entry_apply` implements the four operations, with atomic refusal
for invalid/uncertain/held state. Effective initializing reasons require all
modeled scheduler work empty: no pending/deferred/active/callback/programmer
records, frame claims, live alarms/plans or active slice masks/foreground;
no busy/uncertain timer command; both timer owners remain component-owned.
Ordinary no-op reasons preserve valid model state even during a callback.

The model keeps its generation, timer epochs and identity high-water counters.
Only the affected subsystem revision advances. Native root initialization is not
permission to recycle retained physical backing or reuse old component IDs.
Slice reset intentionally clears opaque environment bytes, because original code
clears all96 bytes; configured physical row count is a separate component input
and remains unchanged. Returned parameter length is ignored exactly as original
code; any nonzero status selects22500, and successful zero is not replaced with a
guessed default. Missing/unverified parameter evidence refuses before mutation.

## Native publication and lifecycle boundary

`C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE` is default OFF and requires the existing
shared removal/native publication owner. TASK-only discovery/binding exposes
ordinary call-compatible targets; it does not change native tables. Each entry
saves/restores incoming MIE and uses the shared owner gate, with ISR/default or
separately opted-in excluded-task qualification.

Initializing reasons additionally require an independent lifecycle provider to
capture both timers' quiescence: matching epochs, frozen producers, disabled
hardware and sleep mirrors, quiescent IRQs/callbacks, empty programmer/calendar.
It is checked repeatedly around preparation and actual writes. This evidence is
not authenticated by a model boolean; the future native owner must provide real
source/readback evidence. Live/uncertain resets trap instead of erasing ownership.

Ordinary auxiliary publication preserves opaque bytes and therefore cannot
perform slice reset. The initializer captures and compares whole native arbiter,
alarm/planner/slice/result/MSB/conflict images against cached publication images,
constructs only the original init writes, publishes under lifecycle exclusion,
and independently reads back all captured regions. Publication caches change
only after the full receipt. Partial/unconfirmed execution latches owner faults
and traps; no rollback, fallback scheduler or forced lease release exists.

Planner init preserves the actual cached conflict scalar, including a stale
nonzero opaque value. It is neither dereferenced nor considered a live source or
callback permission. Native actual/cached/desired conflict scalars must agree
before reset, avoiding an uncommitted query transition. No timer setter is called
by these init adapters, matching the original bodies.

The admitted boundary is an already bound, empty controller under actual
lifecycle exclusion. This is not early cold-boot initialization, a controller-
wide reset implementation, automatic generation advance or reset/wake takeover.
Those integrations remain required before installing global routes.

## Slice parameter getter: resident and prepared modes

ROM40031212..1220 loads `rwip_param` word0 and calls raw a0=23, a1=&length-byte
initialized2, a2=&zeroed-halfword. Archive `rwip.o` init+16..22 obtains that pointer
from modules+23c; `modules_funcs.o` relocation23c resolves `r_nvds_get`.
Comparable original callers use stack destinations. `f_nvds_get` saves caller
length/destination, rejects data longer than requested, reads into that caller
buffer and updates the returned length. This supports fixed scratch storage;
no guessed rwip_param structure/function prototype is introduced.

The retained C3 ELF places `r_nvds_get` in FLASH. Executing it from a supposedly
resident ISR path would be invalid. The new adapter therefore has two explicit
profiles, with no silent fallback:

- Direct mode requires independently qualified IRAM/ROM getter identity matching
  live `rwip_param` word0, uses the recovered raw register call and checks it again.
- Prepared mode (`parameter_prepared=true`) requires an independently captured
  tag23 result from the same zeroed16-bit/requested-length2 contract. The status,
  value, length and verified source proof must be prepared before binding and
  immutable while bound. The lifecycle provider must prove the configuration/
  source generation remains unchanged. A FLASH getter identity is accepted as
  metadata, but never executed or code-read by this profile's native init path.

Prepared mode is a qualified imported-value profile, not evidence that any
arbitrary cached value is current. Direct polling/NVDS dependencies and prepared
source immutability remain part of whole-call/data/timing qualification.

## Hook860

Hook capability is separately gated by `insert_hook_enabled` (default false).
The four initialization adapters can bind without enabling that hook. Target
discovery alone does not establish this capability. The pinned ROM ELF has zero
bytes at the linked ABS hook address40001ce0, while the archive member has the
canonical body; this is an evidence gap, not a claim about live silicon contents.
An independent same-image/live baseline proof is required before enabling it.

When enabled, the new default-hook target independently checks that the retained original
same-image executable target still has the canonical four-byte zero-return body.
It ignores original inputs as that exact body does and returns0. Unknown or
changed code traps. Actual installed/historical hook and full route qualification
remain responsibilities of the shared owner; equal bytes alone do not establish
routing or source lifetime. No original hook is invoked.

### Caller evidence on the pinned C3 build

The controller archive insertion body has two calls through IP+0x860, at
member offsets 0x8a and 0x194. They pass a0=1 and a0=0 respectively,
a1 pointing to a stack result byte, and a2 holding the candidate node.
The first call can short-circuit insertion when its return is nonzero.
The linked player instead resolves r_sch_arb_insert to ROM stub 0x40001500,
which jumps to 0x4002fc42. The recovered ROM insertion body has no matching
IP+0x860 load sequence. This identifies the archive ABI and distinguishes the
linked ROM profile. Other callers and patched dispatch remain open. Startup
capture now logs the installed insertion and hook entries together so the
live route can be compared with the linked symbol.

Live C3 v0.4 capture confirmed IP+0x6b0 is the player wrapper
`__wrap_r_sch_arb_insert` at 0x40385878. Its observed insertion backend
uses `__real_r_sch_arb_insert`, linked to the ROM stub. IP+0x860 remains
0x40001ce0 with four zero bytes. NimBLE synchronized after capture.
This establishes the active insertion profile at startup. It does not prove
that other paths cannot reach the hook or bypass the IP table. Keep full
handoff disabled until those paths and lifecycle exclusion are qualified.

### IP+0x860 profile and table ownership

- **CONFIRMED** — The pinned archive initializes the slot through the
  `.rodata.r_ip_funcs_ro` relocation at +0x860 to
  `r_sch_arb_insert_hook`. The C3 ROM map resolves it to 0x40001ce0.
  The archive controller init copies this template into the live IP table.
  A populated slot can therefore point at the four zero bytes captured on C3
  v0.4. The archive's standalone return-zero stub has bytes `01 45 82 80`.
- **CONFIRMED** — The ROM insertion body at 0x4002fc42 uses IP offsets
  0x6a0, 0x6a4, and 0x6b4 for indirect calls. The two exact IP+0x860 loads
  recovered in the archive insertion routine are at +0x80 and +0x18a.
  The classifier identifies the exact pinned ROM zero body separately, and
  the catalog continues to require canonical executable bytes. Native handoff
  also checks that both captured pointers match the bootstrap originals.
- **CONFIRMED** — Archive `btdm_funcs_table_destroy` passes the current
  `r_ip_funcs_p` to OSI +0x7c, which the RV32 OSI table in
  `components/bt/controller/esp32c3/bt.c` binds to `free`, then clears the
  pointer. Rollback must restore the stock heap table under lifecycle
  exclusion before stock destruction can run.
- **UNKNOWN** — Global reachability of the hook through computed dispatch
  or patched callers. Full handoff stays disabled pending that evidence
  and lifecycle qualification.

Offline pass used ESP-IDF v6.1 at `fff9895c82d` and prior C3 v0.4
readback. No new target run.

Evidence SHA-256 values for this offline pass

- C3 rev3 ROM ELF `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`
- C3 controller archive `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`

## Validation

Focused strict-warning Clang ASan/UBSan tests PASS: all four operations across
raw reasons0..511; ID/epoch preservation; plan MSB reset; slice opaque clearing;
zero/nonzero getter status, arbitrary returned length and fallback; missing proof;
revision exhaustion; busy/active/uncertain refusal; no-op during busy state;
invalid alias/width; canonical hook mutation and native-OFF output preservation.
Both new sources compile with pinned RV32 GCC and native feature enabled using
actual retained-build compiler flags. No target execution or full radio claim.

Root integration includes both sources, the default-OFF
`C3_CIS_RE_SCHED_INIT_ENTRY_NATIVE` switch with removal/publication prerequisites,
and the focused test in the host gate. Global installer,
producer/lifecycle providers, native timing, aggregate stack and hardware tests
remain outside this entry-adapter implementation.

### Follow-up hook caller audit

**CONFIRMED** on the same pinned artifacts. The archive relocation listing
has one named reference to `r_sch_arb_insert_hook`, the +0x860 table template
initializer. The two matching negative-displacement loads in the archive
are the insertion call sites already documented above. The ROM matches at
0x4003b7c0 and 0x4003b842 access PHY MMIO at 0x6001c860. The other ROM
matches use named SPIMEM and Wi-Fi data addresses. No direct disassembled
transfer to 0x40001ce0 was found.

**UNKNOWN** whether other computed accesses or live patches can dispatch
through the slot. The immediate and relocation search bounds the static
evidence only. Keep the pinned ROM zero profile gated.
