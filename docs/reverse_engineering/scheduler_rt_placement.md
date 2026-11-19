# Scheduler core IRAM placement and stack reduction

2026-11-14. No flashing, route installation, native interrupt/callback execution
or hardware test. New `C3_CIS_RE_SCHED_RT_PLACEMENT` defaults OFF and affects code
placement only. It does not enable native services, own a timer or qualify an ISR.

## Implemented placement and linked audit

Core scheduler function definitions now use private `C3_SCHED_RT`, expanding to
IRAM_ATTR only for the opt-in ESP build. This covers bridge/event/engine/dispatch,
shadow admission/retry, queue observation/leases, planner/slice, HS alarms and
HS/HUS service/ownership/readback code plus staging adapters. Existing ISO radio
scheduler primitives already had IRAM placement. No RF/PHY/controller register or
public ISO API behavior was changed by this placement macro.

A separate diagnostic build force-retains dispatch run/timer apply and engine
admission/retry/pop/skip roots with linker --undefined options. Normal/diagnostic
player defaults are untouched. Retention is important: a build that discarded
unused engine functions cannot demonstrate their linked placement or memory fit.
The retained-core build links successfully with the existing audio application.
It is NOT a replacement-scheduler playback image and was not flashed.

CONFIRMED final linked audit:136reachable ELF functions,30,060summed function bytes,
all direct ELF code targets in IRAM. This byte sum is the reached subset, not the
incremental IRAM cost or the entire app section size. Three targets resolve in
the pinned original ROM: memset thunk40000354, unsigned64 division400008ac and
unsigned64 remainder400008bc. The original ROM ELF SHA256 is
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.

Eight indirect call sites remain: supplied clock readers, callback invocation,
and HS/HUS setter/readback services. The audit reports `fully_closed=false`.
It does not treat an unresolved pointer as IRAM-safe or permit native activation.
Data residency, actual driver targets, ROM-internal data use, interrupt context,
latency and transitive stack behavior remain UNKNOWN/unqualified.

The tool `tools/check_scheduler_rt_closure.py` reads an actual linked ELF and the
independently pinned ROM ELF, walks direct transfers and reports flash/unknown
code dependencies. Missing/discarded roots and absent function bodies fail.
ABS aliases alone are not accepted as ROM proof: the pinned ROM must contain an
executable-text symbol and instruction at the destination. Original SDK thunks
are NOTYPE labels in `.fixed.text`, rather than normal sized FUNC records; this
was verified in original disassembly and covered by an audit regression test.
The tool prints input SHA256s and preserves unresolved indirect sites separately.
Nine parser/negative-path unit tests are part of the full host gate.

Example, after separately configuring an RT-placement diagnostic build:

```sh
python3 tools/check_scheduler_rt_closure.py \
  --elf /private/tmp/c3-scheduler-rt-link-check/c3_bis_player.elf \
  --rom-elf "$HOME/.espressif/tools/esp-rom-elfs/20241011/esp32c3_rev3_rom.elf" \
  --objdump /path/to/riscv32-esp-elf-objdump
```

The diagnostic used --undefined roots listed in the tool's DEFAULT_ROOTS. No
build artifacts, audit JSON, vendor files or disassembly belong in Git.

## Real stack blocker and implemented reductions

The actual configured ISR stack is1536bytes. Initial C3 GCC stack-usage reports
showed1184bytes for retry pass and928bytes for calendar commit, before callers,
ROM helpers and LLD callbacks. Those frames could not be assumed safe in that
stack. No hardware crash or silicon limit was inferred from this static finding.

Implemented changes preserve existing validation and failure behavior:

1. Calendar commit recomputes the same insertion scan and prevalidates every
   capacity/index condition before the first state store. It compacts kept nodes,
   appends displaced nodes in order, then inserts the candidate. It no longer
   copies the entire calendar to an automatic local. It still ignores editable
   proposal result fields, checks revision/generation, and preserves state on
   refusal. No fallible operation follows its first publication store.
2. Calendar proposal scans requests in existing component node records through a
   shared bounded accessor, eliminating a temporary eight-request array. The
   public contiguous-request API remains unchanged. No native structure cast or
   undocumented layout was introduced.
3. Live retry uses `c3_iso_shadow_retry_build` in caller-owned staging storage,
   including its blocker array and pass result. Its staged outputs may change on
   failure; the outer bridge transaction still preserves public target/output on
   refusal. The old fail-atomic `retry_pass` wrapper remains for offline callers,
   with a large automatic workspace, and is absent from the retained live graph.
4. Engine and bridge retry result staging moved to fixed engine/workspace fields,
   avoiding another pair of automatic result copies. Nothing allocates at runtime.

CONFIRMED actual C3 GCC15.2 diagnostic own-frame reports:

| Operation | Before | Current |
|---|---:|---:|
|calendar commit|928B|128B|
|calendar proposal|448B|176B|
|live retry pass/build|1184B|144B|
|retry bridge apply|288B|128B|
|engine retry|304B|144B|

These are own frames, NOT a proven1536byte combined ISR bound. The legacy offline
wrapper is1072bytes and must not be substituted into the live path. Runtime
callback reentry, ROM helpers and external service stacks are still unqualified.
Do not compensate with an unexplained guard/time/stack increase; configured ISR
stack size was not changed.

Target object sizes: full fixed engine9776bytes; retry workspace3504bytes, already
included in that engine total. The engine is not instantiated by the current
player. This trades bounded persistent scratch for stack safety; no heap or logs
were added to callback paths. Further storage sharing can be evaluated later.

## Verification and next work

Focused ASan/UBSan PASS, including10,000calendar transaction invariants,
40,000dispatch comparisons, retry aging/atomicity and full engine cases. Full
receiver host gate, normal player build, diagnostic build and retained RT-core
link build PASS. Direct linked placement audit PASS; full code closure remains
false because of the eight indirect sites. Artifacts stay `/private/tmp/c3-rt-*`.

Next: bind/validate actual clock/callback/timer service targets and data, preserve
native LLD context, prove combined stack/interrupt timing and serialization, then
connect bounded execution to the entry shim. Native route/list/active publication,
kick execution, sleep/coexistence handover and reset/reinstallation also remain.
No current experimental option enables those unfinished operations.
