# Custom ISO scheduler: recovered contracts and first implementation

2026-10-21. The new core is implemented and host-tested. It is **not yet the
radio scheduler**. Native arbitration/programming remains unchanged. No flash
or hardware writes were performed in this investigation.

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
