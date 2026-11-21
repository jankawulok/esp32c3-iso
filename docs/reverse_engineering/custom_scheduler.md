# Custom ISO scheduler: recovered contracts and first implementation

2026-10-21. The core now selects and admits real ISO reservations through an
opt-in adapter. Native global arbitration, timers and programming remain in use.
The initial static investigation below preceded the live tests documented later.
This is not a complete replacement of the controller scheduler.

## Tool and artifact evidence

Applied the `reverse-engineer-anything` workflow. REA6.7.0 CLI command:

```text
rea decompile /tmp/c3-ip-identity/c3/sch_arb.o --procedure r_sch_arb_insert --provider ghidra --format json
```

REA returned `capability_unavailable`/`architecture_unsupported`: its RISC-V
Ghidra lane accepts fixed-address ET_EXEC, not this relocatable object. No REA
Evidence ID was produced. Configuration and ELF flags were not altered.

Fallback: installed Ghidra12.1.4 headless imported the original object into a
private project and exported seven focused routines (insert, remove, conflict,
timer programming, element cancellation, start ISR and software ISR). Language
`RISCV:LE:32:AndeStar_v5`, compiler `gcc`; export succeeded. Decompiler types and
relocatable/global aliases are not ABI evidence. The findings below were checked
against GNU objdump2.45 `-dr` and readelf relocations.

Pinned IDF checkout `fff9895c82d744c7237be8847347bdd1b07c6643` (dirty).

| Input | SHA256 |
|---|---|
| C3 controller `libbtdm_app.a` | `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7` |
| extracted `sch_arb.o` | `c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c` |
| Ghidra focused export | `715d874ee06a750a8be847c760c76c002a7923d7581764f22a2b70aba26d0203` |

Private work: `/tmp/c3-custom-scheduler`, `/tmp/c3-scheduler-arb.dis`.
Vendor objects, exports and logs are not committed. Last hardware revision from
prior experiments was C3v0.4; no new hardware identity observation was made.

## Confirmed native insert reference

In `r_sch_arb_insert`, relative function offsets:

| Range | Checked behavior |
|---|---|
| `+0x28..0x30` | unsigned `(duration-625) <= 0x6180f`: native accepted validation range625..400000HUS |
| `+0x4e..0x54` | fine time at object+8 must be0..624 |
| `+0x80..0x8c` | IP slot0x860 hook may intercept before ordinary admission |
| `+0xbc..0xc8` | enter OS critical section, then call modules+0x2c4 |
| `+0xca..0xe0` | load `rwip_prog_delay`; add it to coarse clock and add1000 to fine clock |
| `+0xe8`, `+0x198..0x1a0` | normalize fine by subtracting625 and incrementing modulo28-bit coarse |
| `+0xec..0x110` | compare candidate against the normalized reference; fixed-time mode0 rejects an earlier candidate |
| `+0x112..0x124`, `+0x178..0x196` | ordinary rejection sets raw status1 and exits through critical-exit/post-hook path |

`modules_funcs.o` relocation0x2c4 identifies `r_rwip_time_get`; its dual-register
clock return and HUS units were already recovered. `ip_funcs.o` relocation0x860
identifies `r_sch_arb_insert_hook`, whose default body returns0. This establishes
the ordinary path's reference arithmetic:

```text
earliest = now + rwip_prog_delay * 625 + 1000 HUS (modulo clock wrap)
```

At delay3 this is2875HUS=1437.5us. The1000HUS term adds500us beyond the nominal
three-coarse-slot preparation offset. **CONFIRMED static arithmetic**, conditional
on the normal hook/path. It is not sufficient admission permission: conflicts,
priority, cancellation and ownership still matter. It makes late insertion a
plausible explanation of the old saved player's refusal, but that cause remains
**UNKNOWN** without a failed-call timing/ownership record.

No global-replacement contract is inferred from matching symbol names.

## Cancellation and ownership constraints

`r_sch_arb_remove+0x3e..0x48` clears arbiter-active+8 only if it equals the
supplied object. Mode-nonzero with a foreign active object exits without clearing
that pointer. Other paths manipulate pending and secondary lists via relocation-
identified list helpers. Modules+0x1c=`r_co_list_extract`,+0x40=`r_co_list_pop_front`,
+0x24=`r_co_list_extract_sublist`,+0x48=`r_co_list_push_back_sublist`.

`r_sch_arb_sw_isr` reads list size at arbiter+12, pops its entries and invokes
each non-null callback at object+32 (`+0x6c..0x72`). The deferred-cancellation path
therefore has an asynchronous callback/lifetime consequence; direct removal can
follow a different path. The custom core only cancels its
**unsubmitted** jobs. Published native jobs require backend cancellation and
retirement evidence; an empty software queue does not prove native quiescence.

`r_sch_arb_prog_timer` reads pending head+0, subtracts `rwip_prog_delay` from its
anchor and dispatches modules+0x2dc (relocation=`r_rwip_timer_hus_set`). It also
computes a now+400HUS lower reference. These are shared native timer operations;
the new core does not take over the timer or interrupts.

## New implementation

`components/c3_cis_re/c3_iso_scheduler.c` and internal header implement a new
component-owned scheduling policy, not a copied native structure or full clone.

- Eight fixed entries: two BIS with three copies each plus BIG control fit.
- Two protected ACL ranges; no displacement or preemption of native ACL.
- Modulo-clock selection, native duration limits, transactional batch validation.
- Explicit pending/published/active/retired/expired/canceled/blocked/uncertain states.
- Generation and token checks reject stale completion/cancellation calls.
- Expired unsubmitted opportunities do not discard later eligible copies.
- Duplicate cancellation affects only the matching BIS/payload's pending copies;
  another BIS and control traffic remain independent.
- Uncertain backend ownership blocks peeking, publishing and batch replacement.
- Published/active/uncertain objects require an independently supplied backend
  retirement receipt. The core cannot manufacture or verify that receipt.
- No allocations, MMIO or callback invocation. Task-side use only until ISR
  placement and worst-case runtime are qualified. Caller serializes access.

Native earliest-reference arithmetic is reproduced in a pure helper. Its use
does not establish that the whole native algorithm has been replaced.

## Failure capture prepared

Default-OFF `C3_CIS_RE_SPLIT_INSERT_TRACE` freezes one compact failure record in
preallocated DRAM. It records requested and returned timestamps, clock before/
after insert, duration/options, delay, arbiter pointers and programmer indices.
The normal logger drains it once and computes margins against the recovered
reference. No logging/allocation occurs in the callback.

Enabling the observer adds a native clock read before each split insertion;
instrumentation may affect marginal timing. Negative before-reference margin
would show insufficient lead at that observation, not prove the cause of the
earlier uninstrumented failure. Native hook/conflict behavior must still be
considered. Capture code is build-qualified only; no live refusal was provoked.

## Verification and remaining work

Sanitizer host tests cover full two-BIS/control geometry, ACL exclusion, missed
first opportunity, later-copy survival, duplicate cancellation, unresolved
ownership, stale generation, one active radio, clock/generation wrap, rejected
overlaps and transactional failure. Integrated host gate passes. Normal and
trace-enabled firmware builds pass; no live custom scheduling claim is made.

Before enabling dispatch:

1. Compare the core against native insertion failure captures and live plan
   replay; keep native scheduling as the default.
2. Implement a bounded backend adapter with fresh lead checks at publication,
   exact native queue binding and independently verified retirement.
3. Prepare the receive group at the first **eligible** opportunity. Existing
   native wrapper assumes slot0 performs preparation; merely omitting it would
   leave later receive jobs unprepared.
4. Qualify no-radio dispatch, then receive-only dispatch with a known source.
5. Integrate two-BIS recovery and protected ACL windows through the official ISO
   backend. Handle partial native batch acceptance without force-reuse.

A wholesale native arbiter replacement additionally requires every ACL/scan/
advertising/sleep/coexistence priority, timer and callback contract. Those remain
partially recovered. This core is the first stage, not completion of that task.

## Hardware policy replay

The optional `C3_CIS_RE_ISO_SCHED_PROBE` is now hardware-tested on C3v0.4.
Enable it for the split-reservation player with
`idf.py -D C3_CIS_RE_ISO_SCHED_PROBE=ON build`. It performs 30 startup checks
and samples a coherent calendar every 137 ms using fixed storage and a
3,072-byte priority-1 task. Each snapshot becomes a fresh hypothetical pending
batch; native canceled slots are excluded. It does not infer that native jobs
are pending, cancel actual jobs, or dispatch the model's selected request.

The wrap test uses 2,396-HUS spacing: at wrap minus2,000 with2,875-HUS
lead, opportunity4 is the earliest admissible one. Hardware startup PASS
was30 checks/812us. Live replay accepted356 snapshots alongside5,803
valid SDUs per BIS and no reported steady-state losses. See status/validation
for limits. Maximum elapsed task replay10,237us includes scheduling/preemption;
do not transplant this whole-plan computation into callbacks.

The subsequent startup capture measured19,148us maximum task-side replay
elapsed time, including scheduling. This reinforces the task-only restriction.
`c3_iso_scheduler_publish_at` now provides the future adapter's fresh-time
admission gate; stale selected requests expire independently. Host sanitizer
checks pass. The gate reserves model ownership before a prospective native
call; rejection after that call still needs proven retirement or UNCERTAIN.
It does not make native insertion atomic or bypass its own reference check.

## Experimental live ISO admission adapter, 2026-10-21

`C3_CIS_RE_ISO_SCHED_DISPATCH` (default OFF) now connects the new policy to
real split reservations. This is a replacement of ISO admission/selection,
not a replacement of the native global arbiter, timer, RF or programmer.
Native ACL scheduling remains unchanged; the normal receiver still requires
ACL idle. No public API changed.

The adapter loads seven fixed requests under existing controller serialization,
selects the first eligible BIS1 opportunity, and refreshes time before each
native insertion. It adds an experimental200-HUS/100us publication margin
above the recovered native minimum. This margin is policy, not a discovered
silicon constant. If time advances before any acceptance, an expired prefix
can be omitted; after acceptance, any failure retains unresolved ownership.
A native refusal is marked UNCERTAIN. Full native partial-batch rollback is
not implemented and no force-reuse is attempted.

All seven backing records and metadata are prepared once from the original BIG
anchor. The first eligible tail supplies the first actual packet descriptor,
activity, token and deadline. Omitted prefix jobs never reach native arbiter or
programmer; their group completion bits are recorded only after exact binding
and group acquisition, with no accepted/started prefix bit. Later SDU duplicate
cancellations still require native list removal and pool/group receipts. Model
publication tracks admitted reservations; exact programmer queue and RX ownership
remain in the existing backend. Model retirement follows independently verified
backend removal; it is not used as its own hardware receipt.

An isolated test option `C3_CIS_RE_ISO_SCHED_SKIP_PREFIX=0|1|2` can omit first
opportunities. It is not an application setting. A missing first copy no longer
prevents group bootstrap. Initialization also arms the first deadline against
the selected tail instead of an already elapsed original opportunity.

### Execution placement and bounds

The pure core now uses IRAM entry points on ESP and fixed storage. Modulo
clock difference and native-reference normalization use bounded conditional
arithmetic instead of64-bit remainder. Object disassembly shows the core calls
its own IRAM helpers and ROM memset, without remainder helpers. The linked map
places load/publish_at/retire in IRAM. The new adapter's model and requests are
preallocated DRAM. No callback logging or allocation was added.

Observed core load stack frame432 bytes and split insert224 bytes do not
establish a whole-call-chain stack bound; ISR stack configuration is1536 bytes.
WCET and worst-case stack/coexistence remain unqualified. The earlier
priority1 shadow timings are preempted task elapsed times, not callback WCET.

### Experiments and failures

1. Initial live admission, no added publication margin: first native insertion
   returned1; accepted mask remained00. No crash/assert. Software retained
   ownership. Exact native refusal reason UNKNOWN (no failure trace then).
2. Instrumented run: final policy gate expired the first request before any
   native insertion; again accepted00. CONFIRMED selection-to-publication time
   can consume the remaining lead. Neither run authorizes reusing native state;
   subsequent firmware starts used a full chip reset.
3. Added100us margin and late-prefix continuation: ten-second run naturally
   selected copy2 for1001 groups. All5007 started jobs released, zero rejects,
   policy errors or scheduler faults. Final group masks accepted/started=7e,
   retired=7f include never-published prefix accounting. Playback progress loss
   stayed0/0 through998 SDUs per BIS; final drain had1001 valid/BIS and2 lost/BIS.
   Shutdown receipt clean=1. Do not call this zero-loss end-to-end playback.
4. Forced first two omissions:1001 groups,4012 started/released, zero policy/
   scheduler errors, accepted/started=7c and retired=7f. Playback progress had
   one BIS1 miss and none on BIS2; final drain1001/1002 valid,2/1 lost. Decoder
   errors0 and clean=1. CONFIRMED copy3 can bootstrap the full receive group.

Both tests were unencrypted/unframed two-BIS48k100/10ms, BN1/PTO0/NSE3/2M
from the nRF source. Neither is an ACL coexistence or long-run qualification.
Host gate, focused scheduler and dual-prefix group sanitizers pass. Initial
unsigned-zero-loop build warning was fixed before flashing. Logs/images stay
outside Git. See status/validation for firmware and capture hashes.

Unlimited configuration follow-up also passed a35-second capture:3199 valid
SDUs/BIS, loss0/0, decoder errors0,3241 policy batches and16383 starts/releases,
no policy/native admission fault. Forced omissions and detailed tracing were
disabled; admission naturally selected copy2. One startup I2S underrun stayed
flat. This validates live later-copy dispatch without the shadow task, not
long-run stability or a whole native scheduler replacement. The experimental
unlimited image remains installed; option defaults remain OFF.

## Recovery before native submission

The adapter now distinguishes a wholly local empty plan from a native refusal.
`c3_iso_scheduler_abandon` refuses unresolved ownership and changes pending
model jobs only after validating the complete batch. It is not a native receipt.
The backend separately requires zero insertion calls and zero accepted/start/
retirement bits. It can then release only its local admission state and issue
an exact-parent one-shot retry receipt. The wrapper retries once via the BIG
planner, with no recursion; time, payload count and channel calculations all
advance normally. The omitted event is added to scheduled-skip statistics.
Malformed plans, ambiguous native calls and partial acceptance still fail closed.
Two consecutive empty attempts exceed the bounded budget; indefinite recovery
or reacquisition is not implemented here.

Fault injection (`EMPTY_EVERY=64`) is software preflight cancellation of BIS1's
three model opportunities, not falsified native success/retirement. On hardware
31 injected refusals yielded31 retries,1969 accepted groups and10911 verified
job releases in20s; shutdown clean. Final32 lost SDUs/BIS includes the deliberate
31 skipped events. Host sanitizer tests cover abandonment immutability for stale,
published, active and uncertain ownership. See status for hashes and follow-up.

Normal follow-up with injectionOFF reached2800 valid SDUs/BIS and loss0/0
in30s, with no policy/native scheduler fault or decoder error. FeatureOFF
build also passes. Unlimited custom-dispatch firmware remains installed;
serial closed. Retry receipts are invalidated at the beginning of every new
admission attempt, including failures before model creation.

## Callback cost and ISR stack investigation, 2026-10-21

Added default-OFF `C3_CIS_RE_ISO_SCHED_METRICS`. Four phases record model-load,
admission, native-insert and start elapsed CPU cycles, call/context counts and
observed stack-pointer headroom. The source-backed bounds are exactly
`StackType_t xIsrStack[portNUM_PROCESSORS][configISR_STACK_SIZE]` from IDF's
`FreeRTOS-Kernel/portable/riscv/port.c:117`; `portSTACK_TYPE` is uint8_t and
`configISR_STACK_SIZE=CONFIG_FREERTOS_ISR_STACKSIZE`,1536 here. No stack memory
is scanned or changed. This samples specific stack-pointer locations, not
whole-call-chain high-water or a proven worst-case bound.

Extrema records use a preallocated32-entry ring under a short critical section;
normal logging drains it. There is no callback allocation/logging. The counter
snapshot is advisory, never admission/ownership permission. Cycle intervals
exclude the closing probe's bookkeeping; outer intervals include nested probe
overhead and may include higher-priority interrupt time. PM is disabled and
CPU160MHz for these tests. Diagnostics can perturb admission and task logging.

### Instrumentation failure and repair

The first diagnostic used standard `rdcycle` (CSR0xc00). It caused an illegal
instruction at MEPC40389af6, MTVALc00027f3 before admission. The23-second capture
contains8 automatic panic/reboots. The device was then held in ROM bootloader;
no further radio experiment ran until the cause was analyzed. This was a probe
bug, not scheduler or baseband evidence. Bad firmware SHA256
`5cd649e9b9ad8322f7475731df600779833ad7564154ca73a7317ae922af16e6`,
capture `cfdf9f5d5dc0d09c7985d1af289849f1ea4026fcaad3b046c13a7c686ce5f0cd`.

Replaced it with official `esp_cpu_get_cycle_count()`. C3 defines
`SOC_CPU_HAS_CSR_PC=1`; `rv_utils_get_cycle_count()` selects machine performance
CSR0x7e2, confirmed in the generated object. No counter configuration is changed.
The corrected image ran and retired cleanly with no observed panic/reset.

### Stack risk and fixed-scratch implementation

The corrected probe found only64 bytes minimum observed ISR stack headroom in
model load over1000 calls. Admission/native/start minima were720/496/1040 bytes.
Max cycles4283/21362/1005/20503 respectively, approximately26.8/133.5/6.3/128.1us.
All observed calls were ISR context; invalid bounds and ring drops were0.
This small load headroom was treated as a software risk before further features.

Added internal `c3_iso_scheduler_load_workspace`: caller supplies separate fixed
scratch instead of placing a complete328-byte scheduler object on the ISR stack.
The adapter owns this scratch in DRAM. Generic load retains its original API and
local workspace for task-side callers. Model commits only after complete
validation; scratch is unspecified on failure. Overlap with target, requests
or protected blocks is rejected before scratch writes. Host sanitizers cover
valid equivalence, aliases, null scratch and late malformed-input immutability.

Same-profile ten-second retest:1002 admissions,6012 native insertion calls and
5206 starts/releases; model/admission/native/start observed ISR minima
640/960/736/1040 bytes. Model function's compiled frame is96 bytes. Max cycles
4308/21134/1002/20521, approximately26.9/132.1/6.3/128.3us. No ring drops or
invalid stack observations. No scheduler/policy faults, decoder errors or
observed asserts/watchdogs/unexpected resets; shutdown clean=1. Progress loss
stayed0/0; final drain1001 valid SDUs/BIS and6 losses/BIS. The earlier probe
had1001 valid/BIS and1 final loss/BIS; these are bounded diagnostics, not a
controlled RF loss comparison or proof that stop losses are fixed.

CONFIRMED: substantially more observed stack headroom in this workload.
UNKNOWN: worst-case nesting, unsampled callees, hard WCET and native refusal
classification. Native/partial-acceptance failure handling is unchanged.
Further raw return-code recovery requires independent native ownership evidence.

Uninstrumented workspace follow-up reached2600 valid SDUs/BIS, loss0/0 and
decoder errors0 in30s; no admission/scheduler fault or unexpected reset.
One startup I2S underrun stayed flat, drops/errors0. Unlimited custom-dispatch
firmware is installed with metricsOFF. The scratch improvement is retained.


## ROM fixed-time refusal recovery, 2026-10-21

CONFIRMED on C3v0.4, pinned IDF/controller: normal ROM insertion differs from
`sch_arb.o`. The archive calls IP slot0x860 before/after insertion; the actual
ROM body does not. Archive symbol names alone do not establish ROM hook use.
The trampoline at0x40001500 jumps to0x4002fc42; body ends at0x4002ff2e.
ROM map address0x40001ce0 for the insert hook contains zero in the rev3 ELF
and live reads. The initial archive-hook guard therefore correctly refused to
inject or recover anything (15 unsupported observations, zero injections).

GNU disassembly and a focused read-only Ghidra export agree:

| ROM address | Behavior |
|---|---|
| 0x4002fcc0..0x4002fcc8 | clock getter through modules+0x2c4 |
| 0x4002fcca..0x4002fce0 | add coarse programming delay and1000HUS |
| 0x4002fcee..0x4002fd12 | compare fixed candidate time with normalized reference |
| 0x4002fd14 | raw status1 for late candidate |
| 0x4002fd16..0x4002fd40 | critical exit and return, no post-hook |
| 0x4002fd96 /0x4002febc | later list examination / mutation |

Thus a verified late fixed-time call returns before list traversal/mutation.
The recovered reference remains `now + delay*625 +1000HUS` modulo the clock.

REA could not process this ROM artifact (provider unavailable/unsupported float
ABI lane); no REA evidence ID exists. Installed Ghidra12.1.4 headless processed
the original ROM ELF read-only; no ELF flags or provider configuration changed.
The export is interpretation checked against disassembly, not a recovered C ABI.

| Artifact | SHA256 |
|---|---|
| esp32c3_rev3_rom.elf, esp-rom-elfs20241011 | 19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c |
| focused ROM Ghidra export | 761cbf8406ee8426a46adbc68ea73098a4a252e0a7364b09afa69f9edde93f12 |

`C3_CIS_RE_NATIVE_REJECT_AUDIT` defaultsOFF. When enabled with custom dispatch,
a task verifies the ROM trampoline and entire insertion body:752 bytes,
FNV-1a64=a32a43332d035b42. Aligned word reads avoid instruction-ROM byte loads.
This is a pinned code identity check, not cryptographic authentication.

The component-owned evidence record is not a native structure declaration.
Recovery requires exactly one call, raw status1, zero accepted jobs, exact ROM
entry/fingerprint and clock getter0x400014b4, unchanged table pointers, five
empty arbiter words, an unchanged empty programmer queue, all33 private node
words unchanged, valid fixed-time parameters, a candidate already late before
the call and bounded monotonic clock advancement. Failure of any gate retains
ownership. No native list is cleared or object forcibly removed. Verified
absence permits one retry through the existing future BIG planner. Partial
acceptance and other native refusal paths remain unclassified/fail-closed.

Test-only `C3_CIS_RE_NATIVE_REJECT_EVERY=64` makes an owned, unpublished node
late before a real ROM call. It does not forge a return value. Unexpected native
acceptance faults and retains ownership. The fixture requires the audit and
custom dispatch; normal value is0. A ten-second two-BIS run produced15 real
status1 refusals,15 verified retries,987 admitted groups and4954 started/released
jobs, zero scheduler faults and clean retirement. Valid SDUs988/987, lost15/16;
these include deliberate gaps, not a zero-loss qualification. First proof:
target8033,52; before8033,69; after8033,87; queue000d0d unchanged.
Host tests include rejected evidence, boundary/wrap cases and immutable inputs;
ASan/UBSan pass. Full callback WCET and stack qualification remain outstanding.


## Refreshable protected scheduler intervals, 2026-10-21

Implemented internal `c3_iso_scheduler_protect`: serialized, allocation-free,
transactional geometry refresh for up to two protected intervals. Pending ISO
jobs overlapping a protected range become BLOCKED; later copies remain eligible.
Overlap with PUBLISHED, ACTIVE or UNCERTAIN jobs rejects the entire refresh
without changing ownership. Previously blocked jobs are not revived by an empty
or newer snapshot. Uses an eight-bit decision mask, not a full ISR stack copy.

CONFIRMED host tests cover exact endpoints, controller wrap, stale generation,
invalid ranges, no mutation on ownership conflict, all three unresolved ownership
states, and seven-job two-BIS selection preserving later copies/control. Full
receiver host gate, focused ASan/UBSan and player target build PASS. No new
undocumented ABI, register access, native hook, public API change or hardware
flash. Installed working unlimited playback image remains unchanged.

Integration boundary: live split admission currently supplies zero protected
ranges and its completion checks expect all seven jobs. This helper is not yet
wired to ACL capture and does not enable BIS+ACL. Next adapt skipped-job masks
and completion/retirement as one transaction, then connect independently fresh
ACL snapshots under controller serialization. Never reinterpret BLOCKED as a
receipt for a job already submitted to the native scheduler. Freshness, guards
and ACL coexistence remain UNKNOWN on hardware. IDF/controller and last tested
chip pins unchanged from the preceding section; no crashes in host checks.


## Non-prefix split omissions, 2026-10-21

CONFIRMED implementation: custom split dispatch now derives an explicit
seven-bit never-submitted omission mask from scheduler state. Selection requires
ordered matching BIS1/BIS2 copies and control for the same full payload count,
at least one pending copy per BIS, and a pending control job. Published, active,
uncertain, retired and malformed batches are not valid new selections. Selection
is read-only and preserves outputs on failure. All128 omission masks and all
three unresolved ownership states are covered by host checks.

Only selected nodes reach native insertion. Commitment compares acceptance
against the selected mask, not a contiguous tail. After binding the exact group
tokens, `c3_split_radio_omit_unsubmitted` accounts EXPIRED/CANCELED/BLOCKED
holes through the existing prepared-job discard receipt. It verifies that each
omitted bit was never accepted/started/retired/canceled. Native accepted nodes
still require normal completion/removal; omission is not native cancellation.
A late initial job can bootstrap past a protected middle copy to copy3. Empty
selection still uses the existing zero-call bounded retry guard.

DefaultOFF `C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE` provides two protected ranges
matching the middle-copy windows. This is synthetic geometry, not a captured
ACL reservation or ACL scheduling permission. It requires custom dispatch.

C3v0.4 hardware, same pinned dirty IDF/controller as preceding tests: ten-second
fixture completed1002 groups,3269 starts/releases, scheduler/policy faults0,
decoder errors0 and clean shutdown. Omitted3006 jobs: initial expired copy plus
both protected middle copies per group; first selected index2. Final valid
SDUs997/1002, lost6/1. This validates ownership/retirement, not zero-loss audio.
No observed assert/watchdog/uncommanded reset. Firmware SHA256
85435c5fe954746231b39f5aa42c27ba3b7cc798233573891699eeaba35c016f;
capture23ebd633d0835bbae992800c9548593d11972332fff5886ddf39a1ad45968437.
Full host gate, focused ASan/UBSan and fixture/normal target builds PASS.

UNKNOWN: real two-BIS+ACL coexistence. Fresh ACL capture is not yet connected
to these ranges. Calendar snapshots deliberately retain their conservative
mask restriction: omitting first copies cannot silently authorize ACL admission.
Next: bind a fresh, identity-checked ACL window to one BIG admission, with
expiry at ACL rescheduling/start. Arbitrary native partial acceptance remains
fail-closed. Official public headers unchanged; no RF/PHY changes.


## Native no-radio insertion at the controller boundary, 2026-10-22

Implemented defaultOFF `C3_CIS_RE_ACL_CONTROLLER_NOOP`, requiring prompted
controller preflight and the qualified controller clock helper. Starts with the
same fresh whole-batch check under the same controller critical section, then
checks time again immediately before preparing/submitting its own node.
Reuses the already-qualified132-byte raw node offsets from c3_sched and
c3_split_radio: time+4/+8, duration+16, flags/priority+20, start+24, cancel+32.
It inherits the captured ACL flags/priority word and clears the existing
0xc000 fixed-time policy mask exactly as the split backend does. No native C
structure/prototype was invented. Raw insertion/removal shims use the existing
a0/a1 evidence. Direct calls invalidate the observation epoch explicitly.

Three distinct fixed nodes are used once each per boot. The next is considered
only after earlier nodes are RETIRED; none is recycled. Raw refusal, changed
accepted time, unexpected/duplicate callback, cancel/defer or ambiguous removal
latches failure and retains all nodes. No force-removal/ownership relaxation.
The start callback only records time/ownership/queue words and removes its own
exact active node(mode1) if the programmer is consistently empty. A clean
receipt requires raw removal0, active own->0 and identical programmer indices/
count before/after. Compact receipts have fixed storage; logging/fault reporting
runs in the normal task. Callback/helpers are emitted in IRAM; nodes/receipts in
DRAM. There is NO BLE programmer push, packet TX/RX, exchange-memory write or
RF/PHY setting change. Duration625HUS is an arbiter parameter; active ownership
is released in the callback, so this does not hold the radio for312.5us or prove
hardware event completion.

CONFIRMED first one-node test: insert0, callback, remove0, own active pointer
cleared and empty queue unchanged; both ACL connection cycles completed. Then
extended to three independent nodes to test repeatability without reuse.

CONFIRMED final C3v0.4 + Debian MT7925 hardware run,43-second startup capture:
- Three native insertions returned0; three callbacks; all states RETIRED(4).
- Distinct addresses3fc9ef08/3fc9ef8c/3fc9f010; active own->0 for all three.
- Programmer queue000b0b/000b0b/000202 respectively stayed unchanged; removals0.
- Callback time minus requested time=-1861HUS for all three (-930.5us).
  This is the native preparation callback before the anchor, not an on-air
  timestamp. LIKELY corresponds to3 coarse slots of preparation lead plus
  ~7us callback/getter overhead, consistent with recovered native timing.
- Two successful connect/hold/requested-disconnect cycles; no further nodes
  after quota exhaustion or reconnect. No observed assert/panic/watchdog/reset,
  stack overflow, cancellation or latched fault. Event counters kept advancing.
- Observed controller critical-check cost15113..29701cycles (~94.5..185.6us at
  fixed160MHz); includes the extended diagnostic path, not a WCET bound.
  Sampler low-water992bytes, logger912bytes. Controller/ISR stack not qualified.

Full receiver host gate and all target builds PASS. Host mailbox tests cover
the default no-submission branch; the raw native no-op ABI/path is validated by
these bounded hardware receipts, not host mocks. No official ISO API change.
Pinned dirty IDF/controller unchanged; coexistence remains enabled, no offload
slot was stolen. Wi-Fi airtime and full RF coexistence were not exercised.

SHA256 final firmware31636087ecd986feb72a439bf2e2fcad6b195c014aa5262df0e699ba93645b5d;
final serial60c0d7995b4517d0c470e092a9111c6814493ea147986640dd585caa29809953;
Debian df4a90bd15b1cc399862a2ab41bcc7500c7c2c49533a32c3cc40239ed86008d9.
Initial single-node firmware23b70f8202de8f36a22bb9e84ea431f36b53ed5f17bdd25ecb556e1f3bd1b8c9;
capture92328725e5f1cccd7c3e22200cd7ce99e80d885e1b0541628fa2723931038727.

No restoration: diagnostic image remains installed/advertising with its three
nodes already retired and quota exhausted. Serial closed; Debian disconnected.
This proves bounded native arbiter admission/callback/retirement alongside ACL
at the controller boundary, NOT concurrent BIS RF reception, whole seven-job
publication or partial-acceptance recovery. Next qualify a selected no-radio
batch at that boundary, then integrate independent BLE activity backing while
preserving ACL state. Normal RF admission/ownership guards remain intact.


## Seven-node controller-boundary batch (2026-10-22)

CONFIRMED on C3 v0.4, pinned dirty ESP-IDF commit
`fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`:
the opt-in `C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH` prepares seven distinct static
nodes before publishing them in one controller-task critical section. It checks
lead again before each insertion. No packet programmer, exchange-memory or RF
configuration is touched. All options remain off by default.

A conservative software bound was corrected: the 10 ms event envelope now has
its publication lead in addition to that envelope. Previously the lead consumed
the same 10 ms horizon. The complete modeled envelope must still fit 10 ms and
the concrete guarded next ACL anchor remains the earlier hard cutoff. This is
a planning-policy correction, not evidence of a changed hardware limit.

43-second capture with two Debian MT7925 connect/hold/requested-disconnect cycles:
- planned/called/accepted/retired masks all `7f`, fault=0;
- seven inserts returned 0, seven exact-own callbacks removed with return 0;
- all seven states RETIRED(4); each active pointer became zero;
- packed empty programmer queue `000707` stayed unchanged in each receipt;
- callback minus requested time -1861 HUS for six nodes, -1860 HUS for one
  (-930.5/-930 us): native preparation callbacks, not on-air timestamps;
- no observed assert, panic, watchdog, cancellation or unexpected reboot;
- 25 reported controller checks cost 10357..37308 cycles (64.7..233.2 us at
  fixed 160 MHz), not a WCET bound; sampler/logger low-water 992/800 bytes.

Full receiver host gate, focused ASan/UBSan preflight tests (including seven-job
geometry, guarded ACL rejection and wrap), batch-ON and batch-OFF target builds
PASS. Partial-acceptance failure and node reuse remain unqualified: ambiguous
ownership latches failure and retains storage. Busy mailbox offers are not RF
packet losses. Controller/ISR stack usage remains unqualified.

Installed firmware SHA256:
`b28aa4a21032d40c6ff4ce128299e2a460f554f5cb7692e55b783f3f232db6e3`.
Serial capture SHA256:
`e6acc24476cea37c5feb9207f27a1bc0719dfe800b69b2dd5c0e026e13ebbc54`.
Debian transcript SHA256:
`9adc8863ff189dfbfb5acd5a1e96bfb4b4da712cb263acfb9fa7cc43609b8636`.
Logs and firmware are outside Git. Diagnostic image stays installed, its one
batch quota exhausted; serial closed, Debian disconnected, audio disabled.

UNKNOWN: actual concurrent two-BIS RF reception with ACL. This test retires
nodes at preparation and does not occupy the radio for their declared duration.
Next experiment: audit independent BLE activity backing and packet-programming
ownership with ACL preserved, then qualify a bounded RX event. No normal
BIS+ACL admission guard is relaxed by this result.


## Controller-boundary backing preview (2026-10-22)

CONFIRMED on C3 v0.4, same pinned dirty IDF/controller as the preceding batch
experiment: controller preflight now reads the existing mapped seven-record
backing plan under its task critical section. It reuses the qualified mapper,
manager/identity/overlap validator and ordered activity IDs 2/3/8/4/5/6/7.
Observed lifecycle epoch must match the captured ACL before and after reading;
the captured ACL binding must also match. A static result stores the observation.
The existing scoped observer retains its allocator-scope checks. The preview
acquires NO lease, performs NO record stores, and cannot authorize radio writes.
A valid preview is diagnostic only and does not relax normal admission guards.

38-second live capture with Debian MT7925: 19/19 reported previews valid,
mask `1fc`; seven no-radio nodes again accepted and retired with masks `7f`
and fault=0. ACL held approximately 19.7 seconds and disconnected on request;
no observed panic/assert/watchdog/reset or ownership fault. Sampler/logger
low-water 992/880 bytes. Observed controller critical cost 41728..70180 cycles
(260.8..438.6 us at 160 MHz), including the additional read-only mapping checks;
not a production timing guarantee or WCET. Controller stack is still unqualified.

Full host gate PASS after adding the new observer substitutes to the mailbox
harness (the first gate failed at link because those substitutes were missing).
Target build PASS. Mapper/record validity is hardware evidence; mailbox host
substitutes do not prove native ABI. The final source combines the two diagnostic
log lines into one; that logging-only revision built and passed the host gate,
while the installed tested image retains the two-line format.

Tested/installed firmware SHA256:
`0728da5ccda49e5218f81c3dca62a8b946ac04959da9ea8d24f250b15490a096`.
Capture SHA256:
`30b441abdfd8847ab6beccbf3fc42cdde6d25f5b9bd36eeaedfe7dd024b6b5ed`.
Debian transcript SHA256:
`24983123299ed9e34dcfb0b53e056c473ff744f4f15dde14252185439d226f51`.
Serial closed, Debian disconnected; diagnostic firmware remains installed with
its batch quota exhausted, no playback restoration.

UNKNOWN: reservation/allocator ownership spanning controller publication through
packet-programmer retirement. Mapping and raw free state are not that lease.
Next: connect the existing ACL-preserving constructor lease to publication with
fresh identity/epoch validation, then exercise one bounded RX job and exact
queue/backing retirement before enabling a full two-BIS batch. Do not call
this preview actual BIS reception or software/hardware impossibility evidence.


## Explicit constructor map held across controller batch (2026-10-22)

CONFIRMED software mismatch: the compiled playback map3 contains activity1,
which is the live ACL slot in this diagnostic. The prior constructor acquisition
therefore correctly rejected that map. The validated candidate map2 is ordered
2/3/8/4/5/6/7 and does not overlap ACL1. This was a map-policy mismatch, not a
hardware limit or permission to weaken the ACL exclusion.

Added component-internal explicit-map constructor acquisition. Existing default
map acquisition remains unchanged; both validate the selected map before and
after the HCI barrier. The lease stores its own seven-byte map and revalidates
it on ready checks. A task-only authorization check lets the controller validate
an existing constructor lease without becoming its owner. Wrong handle,
changed ACL binding, changed RX owner generation and busy/duplicate/ACL-aliasing
maps remain refused. Original owner task alone can release.

Default-OFF `C3_CIS_RE_ACL_CONTROLLER_LEASE` requires the existing batch and
radio-scope diagnostics. Sampler acquires the explicit map; controller requires
fresh timing/backing preview plus authorization before no-radio insertion;
sampler releases only after every planned node is RETIRED and fault is clear.
No record stores or BLE programming occur. A partial/uncertain batch retains
its nodes and allocation guard. If no batch is admitted the diagnostic retains
the lease rather than guessing cleanup; no production timeout is implemented.
The wrapper guards the verified IP+1196 allocator path, not all unknown internal
allocation paths. No native manager busy-state values are invented.

CONFIRMED 40-second C3v0.4/Debian MT7925 capture, pinned dirty IDF
fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd:
- ACL connected at8069ms, explicit lease acquired8086ms, clean release8177ms;
- planned/called/accepted/retired all7f, fault0; all seven native removals0;
- ACL held until requested disconnect27618ms (~19.5s), no observed reset,
  assert, panic, watchdog or ownership fault;
- 20 reported checks cost41635..83104cycles (260.2..519.4us at160MHz);
  sampler/logger low-water848/896bytes. Not WCET; controller stack unqualified.

Full host gate and target lease-ON build PASS; lease-OFF regression build PASS.
Guard tests additionally check explicit-map alias rejection, caller map-copy
independence, delegated authorization without release permission, changed
binding rejection, and successful alternative map when the default aliases ACL.
Firmware SHA256 b9aa6e2cadd55980ea006a5de07d0b2edd1f5fa9c7d80095f81ca527e3a42451;
serial b8e5642901148ad2889cbaa97aed7d62b4a611f9586d93ad3588784ed0b441af;
Debian a3a1a647c269dca650ccfe7b793171f0e3b696afbc6487f2fad9149dd716e7c4.
Logs/images excluded from Git. Installed diagnostic remains, quota exhausted,
lease released, serial closed, Debian disconnected; no playback restoration.

Next: use this explicit map/owner lifecycle to stage a bounded RX descriptor,
then prove exact packet-programmer and backing retirement with ACL preserved.
Actual two-BIS+ACL RF operation is still UNKNOWN. No official API changes.


## 2026-10-22 — RX backing staged under controller-batch lease

CONFIRMED: explicit-map lease now stages seven free RX-shaped records through
the existing fourteen-offset write set, holds them across the seven-node native
batch, verifies/restores all90bytes per record and releases cleanly. Template0
is unchanged; fixed scratch preserves the compact task stack. C3v0.4+MT7925
ACL stayed connected until requested disconnect; no observed fault/reset.
Full host gate and staging-ON build PASS. This does not program the radio or
prove packet reception. Details, hashes and timing: latest leased RX-record
staging entry in [validation](../validation.md). Next: one bounded packet-programmer
submission with exact queue retirement, then a full BIS batch.


## 2026-10-22 — One programmed RX event with live ACL

CONFIRMED: the new controller-boundary path published one native RX descriptor,
requested an owned deadline end, received EOF, proved the exact queue pop,
restored staged records and released its lease. Two boots passed independently;
final ACL stayed connected~19.45s until requested disconnect. Initial lead-time
refusal made zero native calls; an extra250us synthetic lead fixed the bootstrap
without relaxing guards. Full host gate and RX-ON/OFF builds PASS.

No valid payload was received/decoded and no continuous BIS+ACL claim follows.
Next attach a real BIS plan and activity-specific drain, then receive a known
packet. Evidence, budgets, hashes and limits: [validation](../validation.md),
“One controller-boundary RX programmer event with ACL”.


## 2026-10-22 — Real LC3 BIS packet received alongside ACL

CONFIRMED: controller-boundary RX now admits one real BIS request, binds its
AA/CRC/channel under the explicit lease and uses the qualified activity-specific
descriptor drain. A100-byte LC3 packet matched the nRF's known tone frame exactly;
queue retirement, backing restoration and lease release passed with ACL connected.
A separate run matched the sender's LC3 silence frame. Full host gate and
BIS-ON/OFF builds PASS; capture checker passes and rejects corrupt expected data.

This is one-packet coexistence evidence, not continuous two-BIS+ACL playback.
The source is cached before ACL; no active-ACL reset is used. Next: repeated
real events, source refresh, then integration with existing SDU/official ISO
callbacks. See [validation](../validation.md), “Real BIS packet through controller
boundary with live ACL”, for exact evidence, source-test fixes and limitations.


## 2026-10-22 — Seven repeated BIS packets with ACL and timestamp feedback

CONFIRMED: seven distinct native nodes now receive real BIS packets sequentially
under one retained lease. Fixed programmer/timer storage rearms only after clean
retirement and logger acknowledgment, with no per-event timer allocation.
Initial untracked test received2/7; timestamps showed packets moving toward the
window edge. Added bounded sparse software anchor feedback; final7/7 targeted
packets matched the known100-byte tone, all nodes retired and lease released.
ACL stayed connected~27.84s until requested disconnect, no observed reset/fault.
Full host gate and repeat-ON/OFF builds PASS.

This is task-paced bounded evidence, not continuous playback or a loss-rate
measurement. Cache remains15s and quota7, no native node reused. Next: reusable
node lifetime and faster planning, source refresh, then existing SDU/ISO delivery
and two-BIS opportunities. See [validation](../validation.md), “Seven real
controller-boundary BIS events with sparse clock feedback”.

The split adapter records a policy entry as dispatched when its verified
native start callback runs. Dispatched entries may coexist until each
reservation and programmer lease has an independent retirement receipt.
The single-active path still excludes a second active event. Outstanding
dispatched entries block batch reuse, abandon and conflicting protection
updates. Host sanitizer fixtures passed for overlapping dispatch and
out-of-order retirement.

The bounded C3 v0.4/nRF two-BIS run passed 1002 groups, 6012 checked starts
and releases, and 6019 native queue retirements. In 5010 starts a previous
reservation still awaited release. Receiver cleanup was clean and the
decoder reported zero errors. Native start dispatch and radio programming
remained in use. No ACL was active.

Deferred programmer publication now requires the exact dispatched split
node, bound radio token and active native pointer. A stale or wrong-slot
receipt refuses before the programmer push. Retirement validates policy
identity before native removal. The C3 v0.4/nRF repeat passed 1002 groups,
6012 checked starts and releases, 6019 native queue retirements and clean
shutdown with the dispatch guard enabled.

The split start callback now measures controller time relative to the
native preparation target (accepted node coarse minus `rwip_prog_delay`,
with the node fine value). The fixed counters and extrema are logged by
the task. On C3 v0.4, the complete 10-second nRF two-BIS run recorded all
6012 starts within the measurement range, at +16 to +55 HUS (+8 to
+27.5 microseconds). All 6012 starts retired and shutdown was clean.
These samples timestamp native callback arrival with diagnostic overhead.
They do not measure the subsequent radio-programming latency or bound
jitter with active ACL.

Optional `C3_CIS_RE_ISO_SUBMIT_TIMING` timestamps the programmer queue
readback after each push and aggregates the lead to the job's scheduled
start only after token-matched publication confirmation. First and deferred
descriptors are included. Fixed per-slot counters record valid, invalid and
late samples plus minimum and maximum lead in half-microseconds. The
application task prints them after the run. The option defaults OFF.
The capture checker can require these receipts with `--submit-timing`.
This measures queue publication, with the baseband's internal fetch and RF
start outside the measurement. The receipt is prepared for the first
component-owned receive dispatch test.
