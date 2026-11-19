# Planner registry, wrap update and callback selection

2026-11-14. Original pinned C3 ROM and archive disassembly; no runtime routing.
Fresh `sch_plan.o` SHA256:
`c4e1df1d0e28734b3409608a367599ae50ed674d86fcb4c65f46c88bc0f084f4`.
Archive/ROM provenance is recorded in `global_scheduler_resume.md`. Vendor object
remains `/private/tmp/c3-plan-original.o`, outside Git. REA workflow applies;
previous provider/soft-float limitations remain, so no new decompilation claim.

## Confirmed static contracts

- ROM400301a8..1cc traverses `sch_plan_env`: node+4 is the modulo divisor/period,
  node+8 the phase offset. One coarse-clock wrap applies
  `(offset + period - (0x10000000 % period)) % period`, with RV32 add/sub wrap
  BEFORE final remainder. Native arithmetic is not arbitrary64-bit modular math.
- ROM40030558..5f6 performs conflict processing and appends via modules+44.
  It reads node+12 (asserts nonzero), copies+4/+8/+12 and+20 to an offset-request
  record, then calls IP+6ec. Result3 and non-null `g_conflict_elt` enable optional
  callback selection. Node+16 and byte+23 are not assigned meanings here.
- Candidate callback is node+24, priority byte+22, raw callback argument halfword
  +20. When both callbacks exist, greater priority selects that record; ties
  select candidate. Only-existing callback wins. With neither, no callback.
  At400305ee..5f4, callback target is loaded at+24 and a0 is loaded with `lhu +20`.
  This is NOT the node-pointer convention of arbiter/alarm callbacks. No guessed
  C callback declaration follows from an unused machine return register.
- ROM400305f8..60e removal tailcalls modules+1c extraction with list+node inputs.
  Its return is the underlying extraction boolean, not arbiter remove's0/2 code.

The archive separates behavior: `.text.r_sch_plan_set_hack`+0..14 only appends
through modules+44. Conflict logic is in `.iram1.1:r_sch_plan_conflict_check`,
including callback target+24, raw argument+20, priority+22 and tie selection at
+72..88. `arch_main.o` contains an initializer relocation for set_hack; installed
runtime routes still require observation. Do not transplant ROM's combined
set/check behavior into the patched append entry merely because names resemble
one another. Conflict checks/notifications are not admission/retirement proof.

## Implemented supported subset

`c3_sched_plan` adds bytewise28-byte prefix decode preserving raw/opaque fields,
fixed8-record append/removal with independent generation/id/revision, and atomic
all-record wrap updates. Append preserves order and all fields; duplicate cookies
and capacity/id/revision exhaustion refuse. Removal boolean is separate from
validity of the operation. It does not free a physical/programmer backing lease.

Zero period is unsupported by this C subset and refuses before wrap mutation.
This is not a claim that RISC-V remu traps on zero: it does not. Arbitrary raw
fields/period extremes used in arithmetic fixtures are not native protocol
parameter support. Native structure tails and live memory are never accessed.

A separate pure conflict-callback selector consumes an independently established
offset-request status and optional stable other-record snapshot. It implements
only target/tag selection. The algorithms below now provide component-side
conflict/interval/offset calculations, but not native `g_conflict_elt` lifetime,
callback invocation or native node writeback. Its own
result structure is not a recovered native ABI. A selected target is not safe
execution authorization; future routing must preserve the distinct argument ABI.

No planner function is installed into the controller. The calculations below
remain task/offline code; hooks, native conflict-pointer lifetime, producer
binding/writeback and sleep/coexistence integration remain unfinished. The
registry and solvers do not by themselves constitute native runtime takeover.


## Interval, offset and range calculations — 2026-11-14

Implemented component request/result APIs, not guessed native query structs:

- `c3_sched_plan_interval_select` reproduces ROM400304ac..52a: initialize selected
  interval to maximum, exclude exact raw tag, find minimum registered period,
  choose its largest multiple within the range or descend maximum by TWO for a
  dividing candidate. With no peer, use byte-quantum floor if nonzero; a candidate
  outside the minimum/maximum range leaves maximum selected. Quantum is not
  applied when registered peers participate. Positive-minimum subset only.
- `c3_sched_plan_offset_request` implements ROM mode0 search/mode1 check at
  40030296..4aa, through a stable component request. Query period is the selected
  interval; ordinary and alternate peer widths are raw+12/+16. Exact raw tag is
  excluded. Search begins at raw parity byte and rounds restarted candidates to
  even/odd based on that byte's nonzero state. It compares circular interval
  occupancy only when minimum peer/query period divides both; it deliberately
  does not replace the native minimum-period test with a speculative GCD model.
  Raw statuses0/1/3 and conflict identity are returned separately. An insufficient
  base span can return3 without a conflict identity, matching native zero global
  conflict state; identity is provided for the specific-overlap check path.
- The offset wrapper tracks the native coarse bit27 state. A previous-high to
  current-low transition applies the registered offset wrap adjustment before
  calculations, then stores the new bit. This is native observed-bit behavior,
  not arbitrary elapsed-wrap recovery. Explicit `wrap` itself does not change
  this bit, matching the separately callable native routine; callers must not
  apply the same wrap twice. Generation/revision protect staged component state.
- `c3_sched_plan_offset_max` follows ROM400301ce..294, excluding exact tag,
  comparing compatible minimum periods, advancing each registered phase strictly
  beyond the candidate and subtracting requested width. It preserves RV32 final
  offset bound modulo behavior. Native assertion geometry is refused. A widened
  intermediate optimizes repeated positive period additions only when no RV32
  overflow is crossed; otherwise the operation is unsupported rather than
  inventing native progress through an overflowing loop.
- `c3_sched_plan_position_range` follows ROM4003067e..7ac in its16-bit nonzero
  period/width subset. Raw scan mode255 enables peer scanning; other values
  bypass it. This entry compares peer tag masked with127, unlike the exact-tag
  offset/interval entries. It preserves endpoint narrowing, scan restart, raw
  status and the fact that some status3 paths STILL write adjusted endpoints.
  Result `wrote` distinguishes those from no-write paths. No native pointer
  output is touched.
- `c3_sched_plan_request` composes interval selection and two offset passes as
  ROM40030610..666: alternate/max-width first, then ordinary/min-width on nonzero
  status when the minimum width is smaller. Caller supplies two preallocated
  workspaces so the full transaction does not copy a registry onto local stack.

Offset request scratch is caller-preallocated; unsupported operation leaves
live component state and result unchanged. Supported failure statuses can still
commit a native-style time-bit/wrap update. Fixed step budgets bound interval
factor scans and offset/range restarts. Budget exhaustion is UNSUPPORTED, not a
native conflict result; a runtime adapter must not silently map it to success.
Native unsigned width-sum overflow and offset-max assertion/overflow paths are
also explicitly refused. Modes beyond the observed0/1 offset contract and
position periods/widths beyond16bits are not implemented. These constraints must
be validated against native producers before enabling takeover.

## Offset hook and remaining native routing

Archive `.text.r_sch_plan_offset_req` additionally invokes IP+864 at entry and
normal exit. At function+34..46 original args are preserved, then a0=1,
a1=&local_status_byte, a2..a5=original a0..a3. A nonzero hook return takes the
local byte as the override result. At+10a..126 a0=0 and the same original args
are passed, allowing exit status-byte modification. Default archive
`r_sch_plan_offset_req_hook` is only `li a0,0;ret`. The algorithms implement that
default-hook behavior, not arbitrary installed hook overrides. Some immediate
invalid/assert/conflict paths bypass exit-hook processing. Hook ABI/source and
installed target must be observed/preserved by the native adapter; no native
prototype is introduced here.

Other remaining contracts: native query prefix decode/writeback (observed raw
request offsets are0/4 interval range,8/12 widths,16 tag,18 quantum,19 parity,
20 selected interval,24/28 offset results), actual caller entry-mode coverage,
installed-hook behavior, `g_conflict_elt` lifetime, native callbacks/IRQ/cache
context, list aliases and live route takeover. No binary, device or controller
state was changed. This does not claim a complete drop-in planner ABI.

## Validation

Strict-warning Clang ASan/UBSan tests PASS for native interval rounding/divisor
cases, exact-tag exclusion, both width paths, parity, conflict identity, wrap
phase, transactional budget refusal, range restart/endpoints/status3 writes,
masked-tag filtering, and the native two-pass request fallback.10,000 seeded
check-mode geometries are independently compared with finite circular occupancy
for the compatible-period domain. Original registry/overflow tests still pass.

Pinned C3 GCC15.2 `-Os -march=rv32imc -mabi=ilp32 -fstack-usage` compilation PASS.
Local frames: interval32bytes, offset-max48, offset-request96, position-range64,
combined-request144. These exclude called functions/helpers/preemption and are
not task-stack or WCET qualification. Models are not ISR/cache-qualified.
Artifacts `/private/tmp/c3-plan-extended-*` stay outside Git. No flashing,
controller callbacks or native/global planner execution occurred.
