## Software late marking versus baseband skip — 2026-10-03

Read-only reinspection of archive evidence
`evidence/20260930_rxend_r_sch_prog_ble_push_hack.dis` establishes:

- CONFIRMED raw instructions +0x172..0x18e call modules table +708 and add
  350 to returned fine time; +0x194/+0x278 normalize by625 and coarse28-bit wrap.
- CONFIRMED +0x198..0x1b8 compare descriptor +4/+8 with that adjusted time.
  Past time, or equal coarse with scheduled fine below adjusted fine, enters
  +0x1bc. The other branch enters +0x286.
- CONFIRMED late branch +0x1ec/+0x1f6 clears mask0x38 and ORs0x30 into the
  selected hardware queue halfword: extracted `(word>>3)&7` becomes6.
  This branch does not issue the +0x2b4 trigger write.
- CONFIRMED accepted branch +0x286 clears a private byte and +0x2a8..0x2b4
  writes `0x80000000 | producer_index` to0x60031100.
- With independently recovered half-microsecond time units,350 HUS is175 us.
  This is a submission-time software threshold, not proof of radio turnaround
  time or of the earliest possible subsequent event.

Correction to causal interpretation: raw state6 at skip entry has at least a
software producer. It must not be described as exclusively a hardware rejection.
The skip ISR reads that state; it does not identify its origin. Previously seen
skip196 us before planned middle start is inconsistent with an uncomplicated
same-epoch submission later than start-minus175 us, but that inference requires
matching publication timestamps and queue records; those are not yet retained.
UNKNOWN whether this software branch executes for the skipped middle jobs.

Next minimal probe: capture scheduled time, submission controller time, and
selected queue control immediately before/after the already-qualified packer
call. Preserve the real call and inputs, bounded static records only, task drain.
Compare actual post-submission state with later skip state. If initially6,
investigate publication timing; if initially2 then later6, investigate baseband
preparation and H4 shadow-buffer handover. No guessed bit change or replacement
of this packer is justified by this evidence alone.

No firmware change or RF test in this read-only step. IDF/chip/archive identity
unchanged; latest780 fixture stopped cleanly and Debian source process absent.

## Grouped reservation receipt — 2026-10-02

Bounded live C3v0.4 tests now confirm two upfront descriptors with separate
activity1/2 backing under one active arbiter object. Per-job programmer occupancy
2000HUS,shared reservation8000HUS,and first→third spacing3256HUS for the source.
First EOF retains the arbiter pointer; only after second EOF and both native
queue retirements does component mode1 removal observe matching pointer→zero.
Group completion count502/1001 and native retirements1004/2002 matched in5s/10s
runs. No native queue counters were manually updated. See grouped_receive.md.
This qualifies the tested scheduler use,not an undocumented hardware-autochain
ABI or all skip/cancel cases.

# Scheduler layout evidence (partial, static-only)

## H4 cross-reference

H4 archive scheduling cross-reference and the deeper CIS handoff are recorded in [`h2_h4_cis_reference.md`](h2_h4_cis_reference.md#h4-cis-to-common-scheduler-handoff-2026-09-27). C3 has relocation and producer-to-consumer evidence for the radio arbiter (`r_sch_arb_insert`) and program queue (`r_sch_prog_push`). H4 CIS setup now has a traced edge through an H4 per-event record helper into common scheduler list/timing code and a scheduler-associated global record list. The mapping between H4's 92-byte records and C3's arbiter/program records is still unknown; no H4 layout or call contract has been transferred to C3.

No scheduler API has been called and no structure declarations have been added. This file records only raw machine-level call-site observations from the C3 normal controller archive.

## Connection activity passed to scheduler arbiter

The archive function `ble_con_funcs_reset` stores `r_lld_con_sched_hack` in the `r_ip_funcs_p` slot at offset `0x3a8`, whose relocation is `r_lld_con_sched`. This confirms the controller installs the `_hack` function as its `r_lld_con_sched` implementation during function-table setup. The replacement loads a connection object from `lld_con_env[a0]`, calculates schedule fields, and calls the IP function-table slot at byte offset `0x6b0`. The relocation at `ip_funcs.o` table offset `0x6b0` resolves to `r_sch_arb_insert`. The call passes the connection environment pointer in `a0`.

Immediately before this call path, the scheduler helper writes these raw words to the same object:

| Object offset | Width | Observed writer / reader evidence | Meaning |
|---:|---:|---|---|
| `+4` | 32 bits | `r_lld_con_sched_hack` stores a calculated value; `r_sch_arb_insert` compares it with coarse controller time from `r_rwip_time_get` after adding `rwip_prog_delay`. | CONFIRMED coarse half-slot time field. |
| `+8` | 32 bits | Helper stores a calculated value; `r_sch_arb_insert` validates it is at most `624`, compares it with fine controller time, and normalizes its reference time in 625-tick steps. | CONFIRMED fine HUS time field, range 0..624. |
| `+16` | 32 bits | Helper stores the event occupancy value; `r_sch_arb_insert` checks it against 400000 HUS, and `r_sch_arb_conflict_check` adds/subtracts it against neighboring event start times while resolving overlap. | Scheduled event duration/occupancy in HUS CONFIRMED from arbiter time arithmetic. |
| `+20` | 16 bits | Arbiter loads a halfword and checks its upper two bits while resolving candidate conflicts. | Raw access CONFIRMED; flags/type meaning UNKNOWN. |
| `+22` | 8 bits | `r_lld_con_start` initializes this byte from `rwip_priority + 10`. | Priority source CONFIRMED by data flow; encoded range/priority meanings UNKNOWN. |
| `+24` | 32-bit pointer | `r_lld_con_start` loads the `r_ip_funcs_p + 840` function pointer and stores it here; relocation `ip_funcs.o + 0x348` is `r_lld_con_evt_start_cbk`. | Start callback pointer CONFIRMED. Invocation context is not established. |
| `+32` | 32-bit pointer | `r_lld_con_start` loads the `r_ip_funcs_p + 828` function pointer and stores it here; relocation `ip_funcs.o + 0x33c` is `r_lld_con_evt_canceled_cbk`. | Cancel callback pointer CONFIRMED. Invocation context is not established. |

Further consumer tracing of `r_sch_arb_elt_cancel` establishes `+0` as the intrusive next pointer followed while walking a scheduler list: it loads the word at the current object, preserves that as the next object, and continues the list traversal. It also confirms the callback helper compares two event objects using each object's `+4/+8/+16` values. The halfword at `+20` and byte at `+22` are read and changed during repetition/conflict handling, but their flags/count encoding is still UNKNOWN. This narrows the raw record without establishing a safe application ownership or callback contract.

The bit-level operations in `r_sch_arb_elt_cancel` are now recorded without assigning protocol names: it tests `(halfword_at_+20 >> 14)`, extracts `(halfword_at_+20 >> 4) & 0x3f`, decrements that extracted value when both tests are nonzero, clears only bits 4..9 (`& 0xfc0f`, preserving the low nibble including bit0) before inserting the decremented value and writing the updated halfword back, and adds the original low nibble to byte `+22`. In one separately inspected RPA producer, the initial halfword is `0x60a1`; in the normal ACL constructor it is `0x2000`. These examples prove different controller activities initialize this field differently, but they do not identify a public flag or safe value for a custom event.

The arbiter function takes a pointer in `a0` and returns an 8-bit status from its local result byte in `a0`. Full `r_sch_arb_insert` disassembly shows the byte initialized to zero; the only observed write of one is on two branches reached when overlap cannot be adjusted around the existing scheduled activity (time-window conflict checks at function offsets `0x1e4` and `0x2a4`, with a secondary special-case path at `0x2e0..0x2fe`). Those branches exit before list insertion/reordering. The LLD caller branches on nonzero and skips its post-insert work on that path. Thus **LIKELY** `1` denotes rejected/conflicting insertion and `0` denotes a non-rejected path. This does not establish whether every zero path inserts a new node, nor the complete return contract for malformed objects; several range checks only report through a logging table and continue. No public status enum is inferred.

For its reference time, `r_sch_arb_insert` calls the controller time getter through the `r_modules_funcs_p` table slot at byte offset `708`, adds `rwip_prog_delay` to the coarse component and 1000 HUS to the fine component, and repeatedly subtracts 625 HUS while advancing coarse slots as needed. It compares object fields `+4/+8` against that adjusted controller time. This supports the two time-field labels above; it does not establish callback context/ownership or make direct app insertion safe.

The arbiter's timer path is now linked to the timer service by table relocation evidence. `r_sch_arb_prog_timer` obtains time through `r_modules_funcs_p + 708` (relocation `modules_funcs.o + 0x2c4` -> `r_rwip_time_get`), compares the scheduler head at `sch_arb_env` offsets `+4/+8` to a computed target, then tail-dispatches through `r_modules_funcs_p + 732` (relocation `modules_funcs.o + 0x2dc` -> `r_rwip_timer_hus_set`). At that tail dispatch, `a0` contains the computed coarse word and `a1` the computed fine word; the empty-head branch supplies `a0=-1`, `a1=0`. This confirms the table target and observed register values, but does not independently establish the timer API contract, exact trigger instant, or whether the sentinel has any public meaning.

## Pairwise arbiter conflict helper

`r_sch_arb_elt_cancel` invokes `r_sch_arb_conflict_check` through IP-table offset `+0x6a0` with `a0` = new candidate and `a1` = existing list entry. The helper reads `+4` (coarse time), `+8` (fine time), and `+16` (duration) from both. It calculates a wrap-aware difference between the coarse times, includes the fine-time ordering, and checks whether each event duration intersects the other event's start/end window, normalizing with 625 HUS per half-slot. This independently supports the time/duration field labels; it does not assign values to the other descriptor fields.

The helper emits raw integer values `0`, `1`, `3`, `4`, or `5` on distinct non-overlap/overlap ordering branches. `r_sch_arb_elt_cancel` treats these codes differently: value `5` follows a special skip path, zero enters a list-update path, and other values may cause the candidate time at `+4` to be advanced and checked again. These are observed control-flow effects, **not** a documented status enum or cancellation contract. The exact mapping from each code to event ordering/priority remains UNKNOWN; no custom object should depend on these values.

## `r_sch_arb_remove` raw evidence

The function saves incoming `a0` and `a1`, synchronizes through `r_osi_funcs_p` entries at offsets `+20/+24`, and returns a byte-shaped value in `a0`. The observed branch flow is:

| Condition | Operation | Confidence |
|---|---|---|
| `a0 == 0` | Return `0`. | CONFIRMED. |
| `sch_arb_env +8 == a0` | Clear `sch_arb_env +8`; return `0`. | Field is the currently dispatched arbiter-object pointer: `r_sch_arb_event_start_isr_hack` stores the popped object there before calling its `+24` callback, and remove compares and clears the same slot. CONFIRMED by producer/consumer dataflow. |
| Not the `+8` pointer and `a1 != 0` | Return `0` without entering the list-removal path. | Branch behavior CONFIRMED; `a1` meaning UNKNOWN. |
| `a1 == 0` and `a0` equals pointer at `sch_arb_env +0` | Call module-table offset `+64`, relocation-confirmed as `r_co_list_pop_front`, with `sch_arb_env`; then call `r_sch_arb_prog_timer`; return `0`. | Calls/arguments CONFIRMED; list-head role inferred from the preceding pointer comparison. |
| `a1 == 0` and target is not that pointer | Call module-table offset `+28`, relocation-confirmed as `r_co_list_find`, first with `sch_arb_env` and target. If nonzero, return `0`. Otherwise call `r_co_list_find` with `sch_arb_env +12` and target; convert the result using `(value XOR 1) << 1`, producing `0` or `2`. | Raw calls/arguments/conversion CONFIRMED; list roles and returned-status meanings UNKNOWN. |

The caller/consumer evidence now explains part of the mode distinction. If the target is the currently dispatched pointer at `sch_arb_env+8`, either mode clears that slot. For another pointer, nonzero `a1` returns without pending-list removal, while zero `a1` searches the primary and secondary arbiter lists. Thus `(environment,1)` from frame handling is consistent with releasing the active-dispatch slot, and `(environment,0)` from teardown/data maintenance may remove a pending entry. These raw branch meanings are CONFIRMED; broader lifecycle consequences and callback quiescence remain unknown. This still is not a safe custom-scheduler cancellation contract. The `+0x6b4` relocation is confirmed in `ip_funcs.o` as `r_sch_arb_prog_timer`; `modules_funcs.o` relocation entries identify offsets `+28` and `+64` as `r_co_list_find` and `r_co_list_pop_front`.

### Removal callsite context and observer risk — 2026-09-28

Static disassembly of `lld_con.o:r_lld_con_frm_cbk` dispatches frame status cases through the `r_ip_funcs_p` slot at byte offset `+860`; `ip_funcs.o` relocation identifies that target as `r_lld_con_frm_isr`. In `r_lld_con_frm_isr`, the first operation on a valid connection environment is an indirect call through IP slot `+1720` (`r_sch_arb_remove`) with `(a0=connection environment, a1=1)`. The function then continues its event/frame state processing. Separately, `r_lld_con_stop_hack` calls the same remove slot with mode argument `0` from connection teardown.

This makes the recurring remove invocation part of the scheduler/baseband callback flow, unlike the slower application task logger. `r_sch_arb_remove` itself enters and leaves the OS critical section through its function table; an observer that appends a ring record after the stock call avoids extending that internal critical section, but still adds instructions to a timing-sensitive callback chain. A successful insertion-only trace run followed by intermittent GATT-discovery drops with both remove-wrapped and remove-unwrapped builds leaves causality UNKNOWN. The remove observer is independently gated by `CONFIG_C3_CIS_RE_ARB_REMOVE_TRACE` (default `n`) and remains disabled for further stability work.

## Arbiter event-start and software-ISR callback evidence

`arch_main.o:ble_base_funcs_reset` writes `r_sch_arb_event_start_isr_hack` into `r_ip_funcs_p + 0x6a8` (decimal 1704); the matching relocation in `ip_funcs.o` identifies that slot as `r_sch_arb_event_start_isr`. `rwip_driver.o:r_rwip_timer_hus_handler` clears the HUS timer state and tail-dispatches through this slot without setting an explicit callback argument. This establishes the timer-to-event-start dispatch chain in this archive. It does not establish that the function has a source-level `void` prototype; no declaration is added.

Disassembly of `sch_arb.o:r_sch_arb_event_start_isr_hack` shows it loads the arbiter list head from `sch_arb_env +0`, gets controller time through module-table offset `+708`, and compares candidate objects' `+4/+8` against time and `rwip_prog_delay` using wrap-aware arithmetic. When it dispatches a due candidate, it calls module-table `+64` (relocation-confirmed `r_co_list_pop_front`) with `sch_arb_env`, receives the candidate pointer, reads its function pointer at `+24`, stores the pointer at `sch_arb_env +8`, then invokes the non-null function with `a0` equal to that candidate pointer. On completion it tail-dispatches through `r_ip_funcs_p + 0x6b4`, whose relocation is `r_sch_arb_prog_timer`, to re-evaluate/program the next alarm. The function also checks/updates BLE event kick delay and may dispatch the scheduler skip ISR with literal `a0=255`. These are CONFIRMED machine-level call and argument observations; precise timing relative to RF and callback safety from application-owned objects remain UNKNOWN.

Disassembly of `r_sch_arb_sw_isr` obtains a count from module-table offset `+80`, repeatedly pops from the list rooted at `sch_arb_env +12`, and invokes each returned object's non-null function pointer at `+32` with `a0` equal to the object pointer. Relocations identify `modules_funcs.o +0x50` (table byte offset `+80`) as `r_co_list_size`, and `modules_funcs.o +0x40` (table byte offset `+64`) as `r_co_list_pop_front`. This confirms that the path snapshots the list size, pops up to that many entries from the secondary list, and calls the second callback slot. It does not establish the meaning of the list, whether the callback is an end/cancel handler in all cases, or when this ISR runs relative to radio activity.

### Arbiter insertion moves a removed sublist to the secondary list

In `r_sch_arb_insert`, after conflict processing, a non-null temporary list head in saved register `s5` enters a path that calls module-table offset `+36` with `a0=sch_arb_env`, `a1=s7`, and `a2=s11`; it then calls module-table offset `+72` with `a0=sch_arb_env+12`, `a1=s5`, and `a2=s11`. The module-table relocations identify these entries as `r_co_list_extract_sublist` (`modules_funcs.o +0x24`) and `r_co_list_push_back_sublist` (`modules_funcs.o +0x48`). At machine level, this path extracts a range from the primary arbiter list and appends the temporary sublist to the list consumed by `r_sch_arb_sw_isr`. The exact conditions that put an object into the temporary sublist and the callback contract remain unresolved. Do not infer that this is safe cancellation, completion, or freeing from the list movement alone.

The archive ISR dispatcher `r_rwble_isr_hack` independently shows pending hardware bits `0x02`, `0x04`, `0x40`, and `0x20` dispatching through internal IP-table offsets `+0x6d4`, `+0x6cc`, `+0x6d0`, and `+0x6c0`, respectively, each with literal `a0=255`. This corroborates the four wrapped queue callbacks observed live. The separate `r_rwip_sw_int_handler` clears bit `0x1000` in MMIO register `0x6003100c`, optionally writes `0x1000` to `0x6003138c` under the controller configuration byte at `sdk_cfg_priv_opts+0x45`, then tail-calls through IP-table offset `+0x6bc`; that table relocation is `r_sch_arb_sw_isr`. Thus the identified dispatch entry is the RWIP software-interrupt handler, distinct from the live `r_sch_prog_end_isr_hack`. What raises this software interrupt, and whether it is raised for each secondary-list append or coalesced, remain unknown.

### What the ACL `+32` callback does

The 156-byte ACL arbiter entry has `r_lld_con_evt_canceled_cbk_eco` at `+32`. The archive wrapper calls `r_lld_con_evt_canceled_cbk_hack`, then performs additional scheduler bookkeeping. In the hack, when `a0` is non-null it calls an IP-table function at byte offset `+612`, reads ACL environment bytes `+142/+143`, advances its scheduled coarse value at `+72` by the period-like value at `+100`, increments a halfword at `+126`, adjusts byte `+22`, and tail-dispatches through the installed `r_lld_con_sched` slot at IP-table byte offset `+936` with registers `a0=internal link ID`, `a1` equal to the prior `+612` return, `a2=0`. The `+612` function is not assigned a semantic name here. This is strong evidence that the ACL `+32` callback is a controller reschedule/cancel path, not a no-op reclamation callback. It still does not establish that every object moved to `sch_arb_env+12` is an ACL connection or that all such callbacks have identical effects.

### Additional controller callers of `r_sch_arb_remove`

Relocation-aware disassembly of the selected `lld_con.o` shows several distinct call contexts. They all load the same `r_ip_funcs_p +1720` slot and pass an LLD environment pointer in `a0`, but do not use a single mode value:

| Caller | Observed call condition/context | Raw arguments at remove call | What this establishes |
|---|---|---|---|
| `r_lld_con_stop_hack` | Active environment and stop-argument branch; then continues through a separate controller dispatch. | `(a0=connection environment, a1=0)` | Teardown requests remove mode 0. This call does not itself free the environment. |
| `r_lld_con_frm_isr` / `r_lld_con_frm_skip_isr` | Frame-status/skip callback path after validating the environment. | `(a0=connection environment, a1=1)` | Frame processing requests remove mode 1 before subsequent state-dependent scheduling work. |
| `r_lld_con_terminate_max_evt_update` | If a per-link byte has advanced beyond 5 and the environment state byte `+143` is not 2. | `(a0=connection environment, a1=1)` | This maintenance path also uses mode 1; the higher-level reason and state-byte semantics remain unknown. |
| `r_lld_con_data_tx` / `r_lld_con_data_flow_set` | Under gates on environment halfword `+132` and byte `+150`, computes a wrap-masked difference between environment word `+72` and a controller time-helper result; if the difference exceeds environment word `+100`, calls remove. | `(a0=connection environment, a1=0)` | Data-path maintenance uses mode 0 behind a time-age comparison. Do not name the compared values a timeout/deadline without identifying the helper and fields. |

These callsites confirm the raw ABI shape only for controller-owned ACL teardown and maintenance: environment pointer in `a0`, small integer mode in `a1`. The mode changes with caller purpose, and `r_sch_arb_remove` enters its own OS critical section. They do not reveal a valid application object, callback-quiescence guarantee, or safe time to reuse memory after removal. The caller diversity makes it unsafe to invoke remove experimentally until the return/list-removal semantics and concurrent callback lifetime are recovered.

### HUS timer setter observation, 2026-09-28

The `r_rwip_timer_hus_set` wrapper records the raw `(a0,a1)` arguments after calling the stock setter; it does not read or write scheduler state. Static evidence maps these arguments to the stored coarse/fine deadline and establishes `0xffffffff` in the coarse argument as the timer-disable branch. On the Debian connection attempt `/root/debian_bt_logs/20260928T111658Z/`, the connected trace briefly showed roughly 21 event-starts, 42 frame callbacks, and 42 HUS setter calls per one-second window, with the latest programmed pair close to the current event-start time and zero trace-ring drops. The board then panicked in `c3_probe_log` due a detected task stack overflow, and the host link dropped. This capture is incomplete and is not stability evidence for the wrapper. It does not establish timer-to-RF phase or prove the wrapper caused the logger overflow.

**Confidence and boundary:** the object offsets, loads, branches, table relocations, and register arguments are CONFIRMED from the normal C3 controller archive. Calling context, ownership, callback lifetime, and external-use safety are UNKNOWN. No application prototype or C structure is justified by this evidence.

## Existing LLD arbiter-object producer: RPA renewal

`lld.o:r_lld_rpa_renew` is a concrete in-controller producer to compare against, not an application template. Its disassembly calls module-table slot `+288` with `a0=48`, `a1=0`, checks the returned pointer, then initializes that returned memory and submits it through IP-table slot `+1712` (relocation-confirmed `r_sch_arb_insert`). The available `ip_funcs.o` relocation table identifies the function pointers loaded from IP slots `+668` and `+664` as `r_lld_rpa_renew_evt_start_cbk` and `r_lld_rpa_renew_evt_canceled_cbk`, respectively.

| Object offset | Observed initialization in this producer | Evidence limit |
|---:|---|---|
| `+0` | Not explicitly written in the shown producer before insertion. | Allocator initialization/zeroing is UNKNOWN. |
| `+4` | Value returned in `a0` by module-table slot `+612`. | Slot semantics and time domain for this callsite UNKNOWN. |
| `+8` | 32-bit zero. | Meaning UNKNOWN. |
| `+16` | 32-bit `5000` (`0x1388`). | This producer's occupancy/duration input is 5000; units are inherited from the arbiter interpretation, but RPA-specific use is not generalized. |
| `+20..+23` | Halfword `0x60a1` is stored at `+20`, then a byte from `rwip_priority +20` overwrites `+22`; byte `+23` is zero. | Raw values CONFIRMED; option/repetition semantics UNKNOWN. |
| `+24` | Pointer to `r_lld_rpa_renew_evt_start_cbk`. | Callback identity confirmed by table relocation; lifetime/context UNKNOWN. |
| `+28` | 32-bit zero. | Meaning UNKNOWN. |
| `+32` | Pointer to `r_lld_rpa_renew_evt_canceled_cbk`. | Callback identity confirmed by table relocation; lifetime/context UNKNOWN. |

This is the first concrete producer that jointly demonstrates an allocator-like call, callback installation, raw field initialization, and arbiter insertion. It strengthens the internal object contract, but still leaves allocation policy, untouched bytes, list membership, cancellation behavior, object freeing, time-slot semantics, and use of other fields unresolved. Reusing the RPA renewal routine as a test event would exercise privacy/address-renewal behavior and would not be a harmless generic scheduler test. Do not call this routine or construct a lookalike object as an experiment.

The corresponding `r_lld_rpa_renew_evt_start_cbk` and `r_lld_rpa_renew_evt_canceled_cbk` bodies add these lifecycle constraints:

- The start callback receives the object pointer in `a0`, reads/writes object offsets `+40/+44` and passes `object +36` to an opaque IP-table slot (`+1804`). It also calls through IP slot `+612` and updates MMIO at `0x60031000`. Thus an object initialized at only the arbiter-visible offsets is insufficient for this activity.
- The canceled callback receives the object pointer in `a0`, reads object byte `+22`, adds `rwip_priority +21`, stores it back, and calls arbiter insertion with the same object pointer. The raw flow is CONFIRMED; the repetition/priority policy is UNKNOWN.
- Neither callback body shown invokes an evident object-free call. That does not prove the object is never freed elsewhere or establish its final lifetime.

This reinforces the distinction between a controller-owned concrete producer and a generic application event. The RPA example is not suitable for an inert scheduler test.

## ACL connection environment as an arbiter entry

Disassembly of `lld_con.o:r_lld_con_start` shows the normal ACL path obtains a 156-byte object from the same opaque module-table allocation slot `+288`, zeroes all 156 bytes, stores the internal connection index at `+142`, installs `r_lld_con_evt_start_cbk` at `+24` and `r_lld_con_evt_canceled_cbk` at `+32` using relocation-confirmed IP-table slots `+840/+828`, then fills schedule fields and controller-specific state. The `r_lld_con_sched_hack` call path passes this environment pointer into `r_sch_arb_insert`; the event-start scheduler later pops the object and calls its `+24` callback. This closes the pointer-identity question for the normal ACL path: the connection environment itself is the arbiter entry.

The ACL object is a 156-byte LLD state allocation, not a small standalone event descriptor. It contains substantial connection, timing, and scheduler-programming state through at least `+149`; `r_lld_con_evt_start_cbk` uses this state and emits a `r_sch_prog_push` descriptor. Do not allocate or synthesize this environment for an auxiliary event. Its layout and cleanup remain tied to connection setup/stop code.

## `r_sch_arb_insert` list-helper callsites

Relocation inspection of `modules_funcs.o` also resolves three helper calls in `r_sch_arb_insert`: module-table offsets `+36`, `+48`, and `+72` map to `r_co_list_extract_sublist`, `r_co_list_insert_after`, and `r_co_list_push_back_sublist`. The insertion routine calls them conditionally with these register sources:

| Module-table offset | Resolved helper | `a0` | `a1` | `a2` | Confidence / remaining uncertainty |
|---:|---|---|---|---|---|
| `+36` | `r_co_list_extract_sublist` | `sch_arb_env` | saved value `s7` | saved value `s11` | Function identity and register values CONFIRMED; values’ semantic roles UNKNOWN. |
| `+72` | `r_co_list_push_back_sublist` | `sch_arb_env +12` | saved value `s5` | saved value `s11` | Function identity and register values CONFIRMED; list roles and values’ meanings UNKNOWN. |
| `+48` | `r_co_list_insert_after` | `sch_arb_env` | saved value `s7` | input pointer preserved from `a0` in `s0` | Function identity and arguments CONFIRMED; ordering key/list ownership UNKNOWN. |

In the same conditional insertion region, `r_sch_arb_insert` calls IP-table offset `+0x6a4`, relocation-confirmed as `r_sch_arb_elt_cancel`, with `a0=s0` (the input pointer preserved on entry). The surrounding conflict/priority decisions are complex, so this documents the call only; it does not establish the callback contract or that every insertion cancels a competing activity.

`ip_funcs.o` relocations place `r_sch_prog_push` at table offset `0x6c8` and `r_sch_prog_ble_push` at `0x7a8`; `r_sch_arb_insert` and `r_sch_arb_remove` are at `0x6b0` and `0x6b8`. These are controller-internal table positions with archive relocations, not exported application interfaces. `ble_base_funcs_reset` installs the BLE replacement in a different `r_ip_funcs_p` slot at byte offset 1960; this internal dispatch slot is not the `r_sch_prog_ble_push` entry at `0x7a8`.

## Live scanner object constructor and callback lifecycle — 2026-09-28

The selected C3 `lld_scan.o` constructor `r_lld_scan_start` provides direct evidence for how one real controller-owned arbiter object is created. If the scan request selects the corresponding scan type, the constructor calls the module allocator at `r_modules_funcs_p+288` with size 132 and zero-initialization mode, then explicitly clears all 132 bytes. It stores the scan start callback from `r_ip_funcs_p+1004` at object `+24`, the second callback from `r_ip_funcs_p+1000` at `+32`, `rwip_priority[0]` at `+22`, and duration at `+16` as `max(request_window * 1250, sch_slice_params[+4])`. It builds halfword `+20` as `0x6000 | (rwip_priority[1] & 0x0f)`. The live passive-scan capture observed `0x6001`, 20,000 HUS duration, priority 5, and callbacks resolving to `r_lld_scan_evt_start_cbk_eco` and the ROM veneer for `r_lld_scan_evt_canceled_cbk`. The separate scan environment stores the allocated object pointer at `+0` (and a second scan type, if enabled, at `+4`). These are constructor-specific observations; the allocation size is not a generic arbiter ABI size guarantee.

`r_sch_arb_event_start_isr_hack` clarifies the dispatch seam: it gets controller time, pops a selected object from the primary arbiter list, writes that pointer into `sch_arb_env+8`, loads its `+24` word, and if nonzero calls it with the object in `a0`. It then processes the BLE event-kick delay and reloads the primary-list head. This confirms the start callback's raw argument and that `+8` is occupied through callback execution unless an owner clears it. The previously documented `r_sch_arb_elt_cancel`/`r_sch_arb_remove` callers include mode 1 for the currently dispatched controller-owned object. It does not prove that an application callback may safely remove itself or what timer/program completion is required.

The second scanner callback is not a generic end callback. Disassembly of `r_lld_scan_evt_canceled_cbk` reads scan-specific fields including `+40`, `+48`, `+60` through `+64`; it may adjust the next scan time and priority, invoke the arbiter insertion slot, clear scan-specific state, or call an internal scan restart helper. The separate `r_sch_arb_sw_isr` deferred-list dispatcher invokes object `+32` only when non-null. For the scanner, the callback's field dependencies and rescheduling behavior make it unsafe to reuse as a generic no-op completion callback. The observed `+32` slot is a cancellation/reschedule path, not an established generic event-end slot.

**Phase 6 consequence:** constructor, raw start callback argument, and one live controller descriptor are better understood. There is still no confirmed generic end-callback contract, no confirmed app-owned object lifetime, and no safe callback sequence that releases a one-shot object while preserving scheduler timing. The no-op insertion experiment remains gated. Do not fabricate a C struct from the scanner object or copy scanner-private callback/context fields into another event.

## Opt-in no-radio insertion test — 2026-09-28

The dedicated `CONFIG_C3_CIS_RE_SCHED_NOOP_TEST` path was enabled for one controlled runtime experiment. It constructs one fixed, aligned 132-byte raw area; only fields whose offsets and raw values were observed in C3 constructors/callsites were set (`+4/+8`, `+16`, `+20`, `+22`, `+24`, `+32`). A controller-time read scheduled each insertion at the current coarse count plus 80 coarse ticks (25 ms), preserving the fine count. No packet descriptor, EMI record, packet buffer, radio register, or RF/PHY setting was touched by the test callbacks. The start callback records time to the fixed ring and immediately calls the recovered mode-1 remove path for the currently active object; the second callback only records if called.

On C3 v0.4 / controller `51d9dfd`, all three insertion calls returned raw `0`; each then reached the start callback, and each mode-1 remove returned raw `0`. The recorded raw pairs were:

| Attempt | Requested `(coarse,fine)` | Callback `(coarse,fine)` | Raw callback lead |
|---:|---|---|---|
| 1 | `(000eed4f,218)` | `(000eed4c,230)` | 3 coarse ticks earlier, fine +12 HUS |
| 2 | `(000efa2f,208)` | `(000efa2c,220)` | 3 coarse ticks earlier, fine +12 HUS |
| 3 | `(000f070f,206)` | `(000f070c,218)` | 3 coarse ticks earlier, fine +12 HUS |

This is a raw, repeatable scheduler-callback lead of 1,863 HUS (931.5 µs): `3*625 - 12`. It is consistent with the arbiter's use of `rwip_prog_delay` when comparing an entry to current time. The exact timer-to-callback phase and the relation to RF transmission time are **UNKNOWN**; this measurement must not be called a radio anchor. The custom callback ring reported zero drops. The `+32` deferred/cancel callback did not appear in this run. The callback object had no separate validated completion callback; duration `625` HUS was accepted as an arbiter field but the radio did not occupy that duration.

### Active-slot lifetime limits

Cross-checking the scheduler disassembly clarifies why the test callback released itself immediately. The due-event ISR stores the popped object at `sch_arb_env+8`, calls `+24`, and returns to timer programming without an observed automatic clear at the callback boundary. The mode-1 remove operation clears this active pointer. `r_sch_arb_sw_isr` separately invokes `+32` on objects already popped from the deferred list at `sch_arb_env+12`; this is not evidence that elapsed duration queues an end callback. ACL and scan producers use activity-specific `+32` routines that reschedule/cancel controller state. Therefore retaining a custom no-op object while waiting for presumed expiration could keep the single active slot occupied, while calling `+32` as an assumed completion would invoke an unproven contract. The earlier repeatable insertion result remains only an admission/start-dispatch result.

Debian run `/root/debian_bt_logs/20260928T212922Z/` passed 60 seconds with nine GATT reads while the opt-in test was enabled. The serial artifact is `evidence/20260928_noop_scheduler/serial.log` (SHA-256 `9fca706439667a304d7350c6b06740fe5f1670f0358c1fd4971123263d751202`). No panic, assert, watchdog reset, or controller reset was present in the retained interval. The separate ACL trace frame ring reported five drops during the full run; this is distinct from the custom scheduler ring's zero drops. No CIS opcode was sent.

**Assessment:** insertion acceptance, event-start dispatch, the measured callback offset, and three repeated executions within a stable 60-second ACL session are **CONFIRMED**. This passes the scheduler-only acceptance portion of Phase 6. It does **not** prove duration ownership, a generic end callback, a nonoverlapping occupied BLE event, controlled RX/TX, or the full Phase 6 start/end lifecycle. It also does not pass Phase 7: no radio program was built for this object and no PDU was received/transmitted. The test is default-off and was disabled before the board was returned to the normal observer image.

## BLE programming replacement raw evidence

### `r_sch_prog_push` producer cross-check

An archive-wide callsite scan resolves the internal `r_ip_funcs_p +0x6c8` (`r_sch_prog_push`) slot from eight controller event-start callbacks: `lld_adv.o:r_lld_adv_evt_start_cbk`, `lld_adv.o:r_lld_adv_aux_evt_start_cbk`, `lld_con.o:r_lld_con_evt_start_cbk`, `lld_init.o:r_lld_init_evt_start_cbk`, `lld_per_adv.o:r_lld_per_adv_evt_start_cbk`, `lld_scan.o:r_lld_scan_evt_start_cbk`, `lld_sync.o:r_lld_sync_evt_start_cbk`, and `lld_test.o:r_lld_test_evt_start_cbk`. The literals are checked against the `ip_funcs.o` relocation table. This confirms the standard controller activity owners build and submit BLE programming descriptors through the same internal packing path. It does not imply an application registration or descriptor-lifetime contract.

The connection producer constructs its descriptor in a local stack block before calling the slot. Its base pointer at the call is `sp+16`; the observed stores populate raw words/bytes from the connection environment, callback slot `r_ip_funcs_p +0x358` (`r_lld_con_frm_cbk`), connection index, and fixed zero/`0x0f00` values. The observed ACL stores reach descriptor byte `+28`; there is no explicit extent/size declaration. The BLE packer has conditional reads through `+30`, but the ACL producer writes zero to gate byte `+28`, so those optional reads are not established for this specific path. Values at descriptor offsets used by the BLE replacement remain covered in the field table below. The descriptor pointer is temporary stack storage for this synchronous call and must not be retained.

The dataflow shows a two-stage controller-owned path: `r_sch_arb_insert` manages an intrusive activity environment and invokes its event-start callback; that callback builds a separate short-lived BLE program descriptor and calls `r_sch_prog_push`, which selects a hardware-program slot and reaches the installed BLE packer. The arbiter environment and program descriptor are distinct objects. This clarifies the stock path only; it supplies no safe recipe for synthesizing an auxiliary arbiter object or calling the packer directly.

`ble_base_funcs_reset` in `arch_main.o` loads `r_ip_funcs_p` and stores `r_sch_prog_ble_push_hack` at byte offset `1960` (`r_ip_funcs_p + 1960`). `r_sch_prog_push` later loads and calls this same slot with its input object in `a0` and a derived value in `a1`. The BLE push implementation is therefore an internally installed replacement reached through a controller table; the `_hack` suffix does not indicate an application hook. The derived `a1` value’s semantic meaning is not recovered.

Disassembly of archive member `sch_prog.o`, symbol `r_sch_prog_ble_push_hack` (section size `0x2d0`), establishes that entry `a0` is dereferenced as a byte-addressed object and `a1` is retained in a saved register and shifted left by 10 before being combined with packed fields. The function reads these input byte offsets on its primary path:

| Input offset | Width | Raw observation | Meaning |
|---:|---:|---|---|
| `+20` | 8 bits | Clamped to 31, shifted left by 11, then ORed into a 16-bit packed word. The connection producer sources it from environment byte `+22`, initialized from `rwip_priority + 10`. | LIKELY priority-class input; exact priority semantics UNKNOWN. |
| `+23` | 8 bits | Shifted left by 8 and combined with zero from `+28`, or with byte `+29` when `+28` is nonzero. High-bit validation uses mask `0xe000`. | Packing and validation CONFIRMED; meaning UNKNOWN. |
| `+24` | 8 bits | Multiplied by 90; the resulting offset selects an internal 90-byte-stride record, where a halfword is written at offset `+8` after time-related conversion. | Record-slot selector CONFIRMED for this function; identity/domain UNKNOWN. |
| `+25` | 8 bits | Nonzero takes an early exit path before the remainder of the packer. | Gate behavior CONFIRMED; meaning UNKNOWN. |
| `+26` | 8 bits | Shifted left by 8; code checks that only bit 0 can be set before packing. | Boolean-shaped packed input CONFIRMED; meaning UNKNOWN. |
| `+27` | 8 bits | Shifted left by 7; code checks that only bit 0 can be set before packing. | Boolean-shaped packed input CONFIRMED; meaning UNKNOWN. |
| `+28` | 8 bits | If zero, the OR value is zero; if nonzero, the packer instead loads `+29`. | Optional-value gate CONFIRMED; meaning UNKNOWN. |
| `+29` | 8 bits | Selected when `+28` is nonzero; selected value is checked for two-bit alignment and ORed with `+23 << 8`. | Conditional packing and validation CONFIRMED; meaning UNKNOWN. |
| `+30` | 8 bits | Shifted left by 9; code checks that only bit 0 can be set before packing. | Boolean-shaped packed input CONFIRMED; meaning UNKNOWN. |
| `+4` | 32 bits | Compared with controller coarse time and used as the coarse part of a wrap-aware scheduling comparison. | Coarse schedule-time field CONFIRMED; epoch/wrap contract UNKNOWN. |
| `+8` | 32 bits | Compared with normalized controller fine time; time logic uses 625 ticks per coarse unit and adjusts by 350 HUS. | Fine schedule-time field CONFIRMED; trigger lead/epoch contract UNKNOWN. |
| `+12` | 32 bits | Compared with `0x8000`; large values are converted with division by 625, smaller values use a separate half-value conversion. Producer call sites copy arbiter object `+16` here. | Event-duration/occupancy input CONFIRMED by producer provenance; BLE representation/rounding UNKNOWN. |
| `+21` | 8 bits | Not read by `r_sch_prog_ble_push_hack` in the inspected function body. `r_sch_prog_push` clamps input bytes `+22` and `+21` to five bits and packs them into the halfword written at hardware-record `+12`. | Consumer and raw clamp/pack behavior CONFIRMED; meanings UNKNOWN. |
| `+22` | 8 bits | Not read by `r_sch_prog_ble_push_hack` in the inspected body. `r_sch_prog_push` clamps it to 31 and packs it with input `+21` into hardware-record `+12`. | Consumer and raw clamp/pack behavior CONFIRMED; meanings UNKNOWN. |

The function calls the controller time getter through `r_modules_funcs_p + 708`, adjusts/normalizes time in 625-unit steps, mutates an internal scheduler record, and writes a status/control word to MMIO `0x60031100` on one path. It writes a packed value to the current 16-byte platform record at `+0`, the selector-derived value to `+8`, and the `+23/+28/+29` combination to `+14`. The `+24`-selected backing records are reached through the platform helper and have a 90-byte stride in the observed address calculation. Input `+21` is not consumed by this packer; `r_sch_prog_push` independently uses input `+21/+22` to write hardware-record `+12`. A nonzero `+25` takes an early exit; otherwise, packed bits from `+20/+26` are formed, with optional `+27/+30` contributions when `+28` is nonzero. The function also sets/clears controller state around the wrap-aware time comparison, then may write `0x80000000 | queue_index` to MMIO `0x60031100`. The internal record addresses are derived from scheduler state and are not caller-provided output buffers.

The disassembly confirms an internal BLE programming path and a schedule-time comparison. It does not recover descriptor boundaries, field semantics, packet pointers/lengths, PHY, channel, access address, CRC init, queue ownership, or an application-callable signature. Do not construct a C structure or call this function.

## ROM BLE packer versus installed archive replacement

The rev3 ROM ELF contains `r_sch_prog_ble_push` at body address `0x40030bda` (the map entry is `0x40001b8c`). Direct ROM disassembly shows the same core record transforms observed in archive `r_sch_prog_ble_push_hack`: it stores a packed halfword at platform-record `+14`, a selector-derived halfword at `+8`, and packed control bits at `+0`, then writes `0x80000000 | sch_prog_env[+257]` to MMIO `0x60031100` on the active path. It consumes the same raw descriptor bytes and range checks, including `+20`, `+23`, `+24`, `+25`, `+26..+30`; it does not read `+21` in the inspected ROM body either.

The ROM implementation does **not** read descriptor time words `+4/+8` or call the controller time getter. The installed archive replacement adds that wrap-aware schedule-time comparison, marks an internal state byte on one branch, updates the current platform record’s raw state halfword, and performs diagnostic reporting, while retaining the ROM-like packing and MMIO trigger path. The relationship is established by matching read/write patterns and direct function-table wiring, not by a call from the replacement to the ROM function (none is observed).

This comparison establishes that the low-level ROM BLE packer interface is a compact internal record/control trigger, not a caller-provided radio-parameter structure. Neither body exposes an observed independent access address, CRC init, channel value, packet pointer, or packet length input. Another controller path could configure such parameters elsewhere, so their general availability remains UNKNOWN.

## Not yet recovered

- Exact semantics of `r_sch_arb_remove` argument `a1`, raw return values 0/2, and which list each branch manipulates.
- Meanings of arbiter `+20/+22` fields, priority/repetition encoding, and conflict-helper result values.
- Full object ownership/copy/lifetime rules, callback context, and a safe destructor/cancel path for any independently scheduled activity.
- Meaning of packed BLE fields and the platform record memory’s backing/ownership; no observed producer establishes independently configured access address, CRC init, channel, or arbitrary TX/RX buffer for a custom scheduled event.
- An application-safe insertion/programming API or extension contract. The inspected `_hook` stubs do not establish one.

## Cross-activity references to the arbiter insert slot

An archive-wide disassembly pass searched every member of the selected C3 controller archive for loads from `r_ip_funcs_p +1712` (`+0x6b0`). The table relocation resolves this slot to `r_sch_arb_insert`. The following functions/sections contain calls through that slot:

| Archive member / function or section | Number of observed calls | Evidence and boundary |
|---|---:|---|
| `lld_con.o`, connection scheduler path | 1 | Passes the connection environment, as documented above. |
| `lld.o:r_lld_rpa_renew`, `r_lld_rpa_renew_evt_canceled_cbk` | 2 | RPA event construction and reinsertion path, as documented above. |
| `lld_adv.o:r_lld_adv_evt_canceled_cbk`, `r_lld_adv_aux_evt_canceled_cbk`, `r_lld_adv_frm_isr`, `r_lld_adv_frm_skip_isr`, `r_lld_adv_start_schedule_asap` | 10 | Static insert-slot call sites confirmed; per-call object origin/lifetime not yet fully traced. |
| `lld_init.o:r_lld_init_sched`, `r_lld_init_frm_skip_isr`, `r_lld_init_evt_canceled_cbk`, `r_lld_init_start` | 5 | Static insert-slot call sites confirmed; per-call object origin/lifetime not yet fully traced. |
| `lld_per_adv.o` (`.iram1.1`), `r_lld_per_adv_start` | 2 | Static insert-slot call sites confirmed; function/section naming is treated only as a search hint. |
| `lld_scan.o` (`.iram1.9`, `.iram1.11`), `r_lld_scan_sched`, `r_lld_scan_frm_skip_isr`, `r_lld_scan_evt_canceled_cbk`, `r_lld_scan_restart`, `r_lld_scan_start` | 7 | Static insert-slot call sites confirmed; per-call object origin/lifetime not yet fully traced. |
| `lld_sync.o:r_lld_sync_insert` | 1 | Static insert-slot call confirmed; object provenance not yet fully traced. |
| `lld_test.o:r_lld_test_evt_canceled_cbk`, `r_lld_test_frm_isr`, `r_lld_test_start` | 3 | Static insert-slot call sites confirmed; likely test-activity path by symbol names, but no semantics inferred from names alone. |

Counts come from instruction matches in disassembly, so they include retry/reschedule/cancel paths and do not equal unique activity types. These references establish that the arbiter is shared by several controller subsystems; they do not reveal an application extension point. The next static step is to trace object origins, sizes, callback pairs, and release paths for candidates whose callbacks can be proven not to start RF or mutate unrelated controller state. No candidate has yet met that condition.

The archive also defines `r_sch_arb_insert_hook` as a separate `li a0,0; ret` stub and `ip_funcs.o` installs it at internal `r_ip_funcs_p +0x860`. (Correction: an earlier callsite note misread GNU RISC-V `objdump`'s `lw t1, 860(a5)` in `lld_con.o:r_lld_con_frm_cbk` as hex `+0x860`; objdump prints 12-bit signed immediates in decimal, so `+860` decimal is actually `r_ip_funcs_p +0x35c`, relocated to `r_lld_con_frm_isr` = `0x400010d0`. Full disassembly scan of `esp32c3_rev3_rom.elf` confirms zero ROM callers load `IP+0x860`.) In `r_lld_con_frm_cbk`, that five-entry status table routes status `0` and `1` through `IP+0x35c` (`r_lld_con_frm_isr`) and tail-returns its result. At entry the dispatcher saves original `a0`, then moves original `a1` into `a0`, original `a2` into `a1`, and uses original `a2` to select the five-entry status table. On status `0`/`1` it calls `IP+0x35c` (`r_lld_con_frm_isr`) with `(a0=original a1, a1=original a0, a2=0)` for status 0, or the same first two values and `a2=1` for status 1. Those raw register flows and status routes are CONFIRMED; `r_sch_arb_insert_hook` (`IP+0x860`) itself has no observed ROM callers and remains preserved byte-for-byte (`0x40001ce0`).

## Link-layer test activity candidate

`lld_test.o:r_lld_test_start` is another concrete constructor that allocates 44 bytes through module-table slot `+288`, zeroes them, installs two controller callbacks at `+24/+32`, sets event fields, and inserts the object through the arbiter. The constructor also programs controller MMIO at `0x60031000` and `0x600310d0`, and configures indexed scheduler/baseband records before insertion. Its cancellation callback checks controller test state, updates object byte `+22`, and can reinsert the same object. These machine operations are CONFIRMED; protocol meanings of the fields and exact RF sequence are UNKNOWN.

Callsite comparison in `llm_hci.o` identifies a separate test-specific path into this constructor: classic RX and TX command handlers build a 5-byte stack parameter block and call the IP slot at byte offset `0x218`, whose relocation is `r_lld_test_start`. Both first enter the RF test-mode path. The RX command writes direction byte `0` at block `+0`, channel input at `+1`, and literal `1` at `+4`; the TX command writes direction byte `1`, channel at `+1`, length at `+2`, payload selector at `+3`, and PHY-like selector at `+4` (the classic handler supplies `1`). Enhanced RX validates a channel value up to 39 and a second input in 1..3, writes direction `0`, channel at `+1`, and that second input at `+4`; it separately validates a third input no greater than 1 but does not copy it into the block in the observed body. These are callsite-level data flows, not a declaration of the undocumented stack structure.

This establishes that the C3 has a test-mode path whose constructor accepts direction/channel and additional test parameters, and that a PHY parameter is forwarded by an enhanced test handler. The path is not the generic scheduler programming path: it writes controller MMIO/test state and builds its own arbiter activity; the inspected code does not demonstrate independent CIS access address/CRC programming, arbitrary packet buffers, repeated subevents, or channel hopping under a custom event.

The test constructor also writes fixed AA/CRC-like values into selector-1 per-activity records: halfwords `0x4129/0x7176` at `+12/+14` and `0x5555/0x0055` at `+16/+18`, forming test access address `0x71764129` and CRC init `0x555555`. This complements the scan constructor's advertising AA/CRC values at the same offsets. It shows multiple activity-specific constructors configure that portion of their records, while the observed HCI test argument has no AA/CRC fields. Do not infer the remaining selector-1 layout or repurpose either constructor.

The ACL constructor supplies stronger evidence: `r_lld_con_start_eco` forwards `(a0,a1)` to `r_lld_con_start`, and `r_lld_con_start` copies the pointer's input bytes `+0..+6` to the selected 90-byte-stride selector-1 record's `+12..+18`. Specifically, input halfwords `+0/+2/+4` and byte `+6` are copied without using fixed AA/CRC constants. Upstream `r_lld_adv_pkt_rx_connect_post` copies matching offsets `+12/+14/+16/+18` from its 34-byte received CONNECT_IND payload into an internal message, though the full message-to-LLD parameter flow has not yet been traced. Thus dynamic AA/CRC consumption by the normal ACL constructor is **CONFIRMED**; identity of its parameter source as the exact CONNECT_IND fields is **LIKELY** pending the intermediate LLM handler trace. This is still a connection-specific constructor and does not provide a safe generic event path.

This is not an inert scheduler test. The constructor is explicitly coupled to controller test activity and baseband state. Even its receive-shaped mode would intentionally configure radio reception, and reusing the path would enter test-specific controller state rather than insert a no-op event. Do not call it as the Phase 6 harmless event; it may be useful later as a reference for a controller-owned receive event, after scheduler and test-mode behavior are fully understood.

The sync activity is another controller-owned constructor with a 112-byte environment. It copies a pointer's input fields `+12/+14/+16/+18` to the same per-activity selector-1 record offsets. Its event-start callback puts environment byte `+85` into scheduler descriptor byte `+24` and calls `r_sch_prog_push`; that selector chooses the same 90-byte record when the packer writes time at `+8`. This confirms the sync event's schedule and variable AA/CRC-shaped fields use one selected record. See `notes/sync_activity.md` for raw evidence and unknowns. It may be the closest existing receive activity to a custom AA/CRC radio event, but its legal sync timing/state machine and event-counter behavior are controller-owned and not shown reusable for CIS.

## Scanner activity as a controlled-RX reference

`lld_scan.o:r_lld_scan_start` creates a 32-byte top-level scan environment and, for configured sub-activities, obtains 132-byte zeroed event objects through module-table slot `+288`. For each such event object it stores relocation-confirmed `r_lld_scan_evt_start_cbk` at `+24`, `r_lld_scan_evt_canceled_cbk` at `+32`, controller priority at `+22`, a computed occupancy at `+16`, and scan configuration in later bytes. `r_lld_scan_evt_start_cbk` builds a stack scheduler-programming record and calls `r_sch_prog_push`; the record and its offsets are compared with other activity producers earlier in this file.

The same scan constructor also translates selector `0x400`, computes a 90-byte-stride per-activity record, and writes halfwords `0xBED6`, `0x8E89`, `0x5555`, and `0x0055` at offsets `+12/+14/+16/+18`. These constants form the advertising access address and 24-bit advertising CRC init. This proves the existing scan path has AA/CRC data in its controller-owned mapped record, but the values are hardcoded there; neither this nor the generic scheduler descriptor proves an independent event can choose different AA/CRC values. See `notes/baseband_controls.md` for the raw control boundary.

There is also a direct index/data-flow match: the scan start callback writes its activity index at stack-descriptor byte `+24`; `r_sch_prog_ble_push_hack` multiplies that byte by 90, resolves selector `0x400`, and writes the time-derived halfword into that selected record at `+8`. This ties the scan descriptor’s selector to the same 90-byte-stride record where `r_lld_scan_start` writes AA/CRC at `+12..+18`. It proves these scan parameters and scheduler timing share a selected per-activity record; the undocumented hardware interpretation of the remaining record fields is still not asserted.

This confirms a controller-owned receive-activity path whose buffers, callback state, scheduling, and program records are specialized for scanning. It is not safe to copy as a generic event. The supported NimBLE passive-scan API has now been exercised during ACL; the live arbiter object identity and callback evidence are recorded below. This validates stock coexistence without direct arbiter calls, but does not satisfy Deliverable 3 or establish generic event programming.

### Live passive-scan arbiter object observed during ACL — 2026-09-28

The static task-side insertion histogram captured a third object while the two-second passive scan was active, in addition to the advertising and ACL objects. For this build/run the scan object pointer was `0x3fc9fa88`; the raw snapshot was duration `20000` HUS, flags `0x6001`, priority `5`, start callback `0x403864ac`, and second callback `0x40001260`. The linked ELF map resolves `0x403864ac` to `r_lld_scan_evt_start_cbk_eco` in `lld_scan.o` and `0x40001260` to the ROM veneer for `r_lld_scan_evt_canceled_cbk`. This independently matches the constructor and relocation evidence above. The 132-byte event-object size comes from the controller's zeroed allocation callsite; the histogram reads only fields already covered by static arbiter consumers.

The test requested interval `20 ms` and window `10 ms`; insertion summaries for the scan object were 8, 46, and 29 calls in the task windows overlapping scan start, full scan, and scan completion. Those are `r_sch_arb_insert` submissions, not a count of successful over-air scan events. NimBLE reported normal completion and seven advertisement reports. Debian remained connected for 60 seconds and completed nine GATT reads. This confirms ordinary scan events enter the same arbiter while ACL is active; it does not establish that the scanner's access-address/CRC configuration or scan callback can be repurposed for CIS.

The observer was intentionally expanded to report up to four object pointers per one-second summary. During this run its event/frame/HUS observer rings dropped `0/2/6` records respectively; the arbiter-insert ring had zero drops. Therefore object identity/counts and the successful ACL test are confirmed for this run, while per-event trace chronology is incomplete. No controller assert, reset, watchdog, or HCI corruption was observed. The custom-event gate remains closed because this is a controller-owned scan object with a scan-specific callback pair, not an inert app-owned event.

## `r_sch_prog_push` raw entry observations

Direct disassembly of archive member `sch_prog.o` shows `a0` is treated as an object pointer. The function reads object offsets `+0`, `+4` (including a halfword at `+6`), `+8`, `+12`, and `+16`; it then copies/derives values into a circular `sch_prog_env` record selected using bytes at environment offsets 256 and 257. It validates some fine values against 624 and some other values against 32768. It has no simple scalar parameter use visible before those dereferences.

These are raw observations only. The exact record boundaries, queue ownership, callback fields, `r_sch_prog_push` return contract, and relationship between its object and the connection object passed to `r_sch_arb_insert` remain UNKNOWN. Do not use this as a C layout.

`r_sch_prog_push` selects a circular record using `sch_prog_env` bytes `+256/+257`, copies/derives values from its input record, then calls `r_ip_funcs_p +1960`. `arch_main.o:ble_base_funcs_reset` writes `r_sch_prog_ble_push_hack` into that exact IP-table slot, and the call site places the original record pointer in `a0` and a derived register value in `a1`. It then increments a queue byte modulo 16. This establishes the dispatch path from `r_sch_prog_push` to the installed BLE descriptor packer; it does not establish queue ownership, the `a1` field, or caller safety.

## `r_sch_prog_push` full entry/queue flow

The function consumes one pointer in `a0`; no other incoming argument is read on its entry path. It loads producer byte `sch_prog_env +257` and consumer byte `+256`, computes their modular distance `(producer-consumer)&15`, and sets the second argument to the BLE packer to 1 when this distance is at least 14, otherwise 0. This is a CONFIRMED data flow; the meaning of the derived bit beyond that fullness threshold is not assigned.

Before publishing the queue item, it calls `r_plf_funcs_p +188` to get the base of a 16-byte-stride hardware record area and inspects the three-bit value `(record_halfword_at_slot+0 >>3)&7`. It reports selected raw states through a platform logging function. The queue producer also uses the input byte `+24` to choose a 90-byte-stride BLE backing record in the packer. There is no explicit range guard for that selector in the inspected packer path. These observed state and selector accesses make the entry unsuitable for application-crafted data without more validation/lifetime evidence.

The software queue write copies input `+4` to `sch_prog_env` record `+0`, input callback `+0` to queue `+4`, input `+16` to queue `+8`, and writes active byte `1` to queue `+12`. Software and hardware records are distinct. **Corrected 2026-10-02 from fresh ROM instruction evidence and native traces:** hardware halfword `+2` receives the low16 bits of input word `+4`; hardware `+4` receives input halfword `+6` masked to12bits (the upper12bits of coarse time); hardware `+6` receives `624-input word+8`. Hardware `+10` receives duration: below0x8000, `(value+1)>>1`; otherwise `(value+625)/625` OR0x8000, with bit15 always set on this branch. Hardware `+12` packs clamped input bytes+22/+21 into high/low bytes. The BLE packer separately writes hardware+14 from input+23 and optional+29. Earlier prose transposed these offsets and incorrectly made bit15 conditional on quotient parity. The native instructions and captured records supersede that prose; no hardware interpretation beyond established raw transformations is inferred. Evidence:20261002_reconstruction_common_push.dis and20261001_backing1_live_c3.log trace0..3.

After the descriptor packer returns, `r_sch_prog_push` increments producer index `+257` modulo 16 and increments outstanding-count byte `+258`. It then tail-dispatches through module-table offset `+692`, whose relocation resolves to `r_rwip_prevent_sleep_set`, with literal `a0=512`. The return value from this tail call is not given an API meaning. The complementary `r_sch_prog_skip_isr` path, when the outstanding count reaches zero, tail-dispatches through module-table `+688` (`r_rwip_prevent_sleep_clear`) with the same literal. This confirms the queue holds a controller sleep-prevention reason while work is outstanding; no application return status or public ABI is inferred.

**Entry boundary:** the machine code supplies a single pointer argument and reads the raw fields listed here; it has no explicit return setup after the sleep-prevention tail dispatch. Treat it as an internal producer with side effects on internal queues, descriptor slots, MMIO-backed program state, and sleep policy. Do not call it from application code.

## Hardware-record access and raw state bits

The scheduler programming handlers and `r_sch_prog_ble_push_hack` obtain a base pointer by calling the function pointer at `r_plf_funcs_p +188`. Relocation of that table entry in `plf_funcs.o` resolves it to `r_emi_get_mem_addr_by_offset` (`emi.o`, relocation `+0xbc`). The selected C3 rev3 ROM body is at `0x40006976` (map stub `0x40000ccc`); the archive body has the same core transformation. Its machine input is a byte offset in `a0`: it computes mapping index `a0 >> 10`, reads a 4-byte ROM LUT entry at `em_base_reg_lut + 4*index` (the body consumes byte `+0` as a hardware base-register selector and halfword `+2` as that mapping's offset), reads the selected base register, subtracts the LUT offset from `a0`, and returns `0x3fc00000 + ((base_register_word << 2) & 0x000ffffc) + adjusted_offset`. It checks mapping bounds/consistency through platform error callbacks. The rev3 ROM LUT is at `0x3ff1f518` and contains 51 entries for indices 0 through 50. Thus the values `0`, `0x400`, `0x1000`, and `0x1400` observed at scheduler/LLD callsites are exchange-memory byte offsets routed through the EMI mapping layer, not literal pointers. The exact translated address depends on the base-register contents. No C prototype is declared and no application call is justified.

The selected base-register contents are controller initialized. In archive `emi.o`, `r_emi_init` calls the platform-table slot at `+0xa8`, relocation-confirmed as `r_emi_em_base_init`, then the slot at `+0xac` (`r_emi_em_base_reg_show`). The initializer makes several zeroed allocations through the OS allocator, writes programmed values to EMI/baseband MMIO around `0x60031204..0x60031248`, and updates enable bits in `0x600314c4`; a later loop also writes a series of indexed EMI registers. This confirms that address translation depends on controller setup and heap-backed initialization. The allocations' structures, register meanings, exact region ownership, and whether the values are affected by runtime controller state remain UNKNOWN. Do not invoke this initialization/display path independently or treat the addresses it returns as application buffers.

Consequently, the 16-byte scheduler records, 14-byte TX records, 20-byte RX records, and 90-byte backing records described above are address calculations relative to EMI-mapped regions. Their raw strides and offsets are confirmed; ownership, hardware interpretation, mapping configuration at runtime, and safe access lifetime remain unresolved. The mapping function's presence confirms the indirection mechanism, not that every selected region is safe or intended for application access.

`r_sch_prog_init` loops over byte offsets `0, 16, ... 240` from the returned base. For each slot it reads the halfword at offset `+0`, clears bit mask `0x38`, ORs `0x18`, and stores the result. The handlers consistently extract a three-bit value as `(halfword >> 3) & 7` from slot offset `+0`. `r_sch_prog_end_isr_handler` accepts raw extracted values 3, 4, or 5 for callback dispatch; RX/TX mask the extracted value with `6`; skip compares it to `6`. These raw operations and values are CONFIRMED. Labels such as free, armed, complete, or error are not assigned because their meaning and transition order have not been verified.

The push path also reads the extracted state from the slot at the current producer index and contains separate branches for raw values 1 and 2. The initialization path sets the extracted value to 3. These observations show that producer and ISR code inspect the same indexed 16-byte-stride record area, but they do not prove the meaning of the state machine or that software may safely write it. In the BLE packer, stores occur at slot-relative halfword offsets including `+2`, `+4`, `+6`, `+8`, `+10`, and `+12`; the packed bit meanings remain UNKNOWN as documented above.

## Scheduler queue callback record and ISR dispatch

`r_sch_prog_push` also writes a 16-byte-stride software queue record selected by `sch_prog_env` index byte `+257` (modulo 16). The stores in its disassembly establish this raw record content:

| Software queue record offset | Exact source/value | Confidence |
|---:|---|---|
| `+0..+3` | Input descriptor word `+4`. | Raw copy CONFIRMED; callback later receives this word as `a0`. |
| `+4..+7` | Input descriptor word `+0` (producer-supplied function pointer). | Raw copy CONFIRMED; callback target when nonzero. |
| `+8..+11` | Input descriptor word `+16`. | Raw copy CONFIRMED; callback later receives this word as `a1`. |
| `+12` | Byte value `1`. | Active/queued marker behavior CONFIRMED by dispatch and clear paths; no C structure declared. |

`r_sch_prog_push` increments the producer index at `sch_prog_env +257` modulo 16 and increments the outstanding count at `+258`. The end, RX, TX, and skip ISR handlers consult the consumer index at `+256`, use the active marker at queue-record `+12`, and load the callback pointer at record `+4`. Their static callback invocations are:

| Dispatcher | Callback arguments observed | Additional raw behavior |
|---|---|---|
| `r_sch_prog_rx_isr` | `a0=word at record+0`, `a1=word at record+8`, `a2=2`. | Checks hardware-record status bits and the outstanding count; returns without callback for a clear active marker. |
| `r_sch_prog_tx_isr` | `a0=word at record+0`, `a1=word at record+8`, `a2=3`. | Same broad checks as RX, with its own status logging paths. |
| `r_sch_prog_skip_isr` | `a0=word at record+0`, `a1=word at record+8`, `a2=4`. | Iterates active queue entries, invokes their callback when present, clears the active marker, decrements the outstanding count, and updates the queue head. |
| `r_sch_prog_end_isr_handler` | `a0=word at record+0`, `a1=word at record+8`, `a2=0` or `1`. | Reads a 3-bit state from the current hardware record; invokes the callback for observed state values 3..5 and maps value 4 to callback `a2=1`, the other accepted values to `a2=0`; then clears the marker/count and advances the queue head. |

`ble_base_funcs_reset` installs `r_sch_prog_end_isr_hack` in `r_ip_funcs_p +0x6c0` (`r_sch_prog_end_isr`). That wrapper calls internal table slot `+0x8fc` (`r_sch_prog_hw_reset_try`), then `+0x904` (`r_sch_prog_end_isr_handler`), then `+0x900` (`r_sch_prog_et_state_reset`). This confirms controller reset wiring and call order in the wrapper. Numeric callback codes and observed status branches are documented without assigning success/failure meaning or a precise radio lifecycle order.

These dispatch paths show that the connection producer’s `+0` callback (`r_lld_con_frm_cbk`) is used by the scheduler ISR layer with the copied start-time word, copied producer `+16` value, and a numeric status. They do not establish when these callbacks occur relative to actual RF TX/RX in a running connection, and do not create an application hook contract.

## Baseband ISR to scheduler program callbacks

The archive’s `r_rwble_isr_hack` reads a controller interrupt/status register, extracts an internal pending-bit field, acknowledges selected conditions through a controller register write, and dispatches selected conditions through fixed `r_ip_funcs_p` offsets. The relevant dispatches are:

| Internal pending mask tested | IP-table offset loaded | Relocation-backed entry | Argument prepared |
|---:|---:|---|---|
| `0x2` | `+1748` (`0x6d4`) | `r_sch_prog_tx_isr` | `a0=255` |
| `0x4` | `+1740` (`0x6cc`) | `r_sch_prog_rx_isr` | `a0=255` |
| `0x40` | `+1744` (`0x6d0`) | `r_sch_prog_skip_isr` | `a0=255` |
| `0x20` | `+1728` (`0x6c0`) | `r_sch_prog_end_isr` | `a0=255` |

The relocation table in `ip_funcs.o` identifies the four entries. The dispatcher loads its pending status into a saved register before these calls; the literal `255` is the only argument explicitly prepared at each callsite. This value reaches the scheduler ISR entry in `a0`; its meaning is UNKNOWN. Each branch acknowledges a corresponding value through the controller register at base `0x60031000`, offset `+24`, before calling the table entry. This is raw register/control-flow evidence, not a decode of undocumented interrupt-bit semantics.

The end entry is replaced by `r_sch_prog_end_isr_hack` during `ble_base_funcs_reset`; that wrapper calls internal table slot `+0x8fc` (`r_sch_prog_hw_reset_try`), then `+0x904` (`r_sch_prog_end_isr_handler`), then `+0x900` (`r_sch_prog_et_state_reset`). RX, TX, and skip entries dispatch to their corresponding scheduler program handlers. Those handlers then consume the software queue head and hardware record state as described above.

The wrapper chain is statically visible: `r_rwbtdm_isr_wrapper_hack` invokes platform-table slot `+136`, then platform-table slot `+44` with `a0=0`; `ble_base_funcs_reset` installs `r_bt_bb_isr_hack` in an interrupt-table slot at base-relative `+132`, `r_rwble_isr_hack` in the IP table at `+300`, and `r_rwbtdm_isr_wrapper_hack` in a platform table at `+144`. These stores establish patch wiring in this archive image. They do not prove live interrupt timing or chronological ordering of RF, scheduler callbacks, and LLD callbacks.

**Confidence:** table offsets, literal argument, and branch/call sequence are CONFIRMED from disassembly and relocations. Pending-mask names, status meaning, exact interrupt source, callback timing relative to RF, and application hook safety remain UNKNOWN. No handler was called and no runtime state was read or written by this investigation.

The interrupt wrapper’s `a0=255` argument and the callback status values listed above are separate values: the wrapper passes `255` to the scheduler ISR entry, while the scheduler entry constructs the queued callback’s third argument from its own dispatch branch or hardware-record state. `r_sch_prog_ble_push_hack` is reached earlier by `r_sch_prog_push` to form/update the controller’s programming record; this static path does not pass the later callback status into that packer. The precise hardware-record producer/consumer relationship and its timing remain UNKNOWN.

## Live arbiter insertion observation, 2026-09-28

The opt-in trace build redirects the `ip_funcs.o` relocation for `r_sch_arb_insert` to `__wrap_r_sch_arb_insert`. The linked wrapper's call target is the stock ROM function at `0x40001500`, confirmed in the final ELF. Its machine-call boundary is one raw object pointer in `a0` and a raw status in `a0`; it snapshots documented raw offsets before/after calling the stock function and publishes one compact record to a fixed ring. It performs no writes to the object or scheduler state.

During `/root/debian_bt_logs/20260928T113422Z/`, stable ACL operation produced approximately 21 insertion calls per second for a consistent connection object pointer. Observed values: `+4/+8` coarse/fine time; `+16` duration `5372..5374`; `+20` halfword `0x2000`; `+22` byte `14`; `+24/+32` callback addresses `0x403879a0/0x4038546a`; raw return `0`. The sampled time/duration/option/priority fields did not change across the stock insertion call. After disconnect, advertising produced a separate object with `+16=5614`, `+20=0x6001`, and `+22=5`; its callback addresses also differed. These are direct observations for those builds and activities, not portable meanings for the option/priority fields or a custom-object recipe.

The associated 60-second Debian test completed nine GATT reads; handle/link ID remained `1`, event/time advanced, logger free-stack low-water was 1328 of 2048 words, and event/frame/TX/RX/HUS/arbiter-insert ring drops stayed zero. No reset or assert appeared in the captured run. This makes the raw insertion observer stable for the tested workload. It does not show `r_sch_arb_remove`, `r_sch_prog_push`/BLE packing, scheduler program ISR ordering, or an independently scheduled activity. Continue read-only removal/callback-lifecycle tracing before considering Phase 6.

## Connection event producer example

`r_lld_con_evt_start_cbk` is a concrete producer for this programming path. Its disassembly constructs a temporary record at `sp+16` and calls the `r_ip_funcs_p + 0x6c8` slot (`r_sch_prog_push`) with that pointer. From the stores in this callsite alone, the raw record sources are:

| Temporary record offset | Observed connection-event value | Confidence |
|---:|---|---|
| `+0` | Function pointer loaded from `r_ip_funcs_p + 856` (`ip_funcs.o` relocation `+0x358` is `r_lld_con_frm_cbk`). | Raw source CONFIRMED; its role in the BLE record UNKNOWN. |
| `+4` | 32-bit value copied from connection object `+4`. | Source CONFIRMED; meaning already recorded as coarse schedule time in the arbiter object, with record-consumer transformation still UNKNOWN. |
| `+8` | 32-bit value copied from connection object `+8`. | Source CONFIRMED; meaning already recorded as fine HUS schedule time in the arbiter object, with record-consumer transformation still UNKNOWN. |
| `+12` | 32-bit scheduled occupancy/duration copied from connection object `+16`. | Source and arbiter use CONFIRMED; BLE representation/rounding described above. |
| `+16` | Value held in `s4`, loaded earlier in this callback from the connection object’s byte `+142`. | Source CONFIRMED; semantic role UNKNOWN. |
| `+20` | Connection object byte `+22`, initialized from `rwip_priority + 10`. | Source CONFIRMED; LIKELY priority-class input, with five-bit clamp/packed output documented above. |
| `+21` | Explicit zero byte. | Store CONFIRMED; field meaning UNKNOWN. |
| `+22..+23` | Halfword constant `0x0f00` (little-endian bytes `00 0f`). | Store CONFIRMED; field meaning UNKNOWN. |
| `+24` | Same `s4` value as record `+16`. | Source CONFIRMED; consumed as the 90-byte-stride backing-record selector by the BLE packer. |
| `+25`, `+26` | Explicit zero bytes. | Stores CONFIRMED; `+25` gate and `+26` boolean-shaped input behavior documented above. |
| `+28` | Explicit zero byte. | Store CONFIRMED; optional-value gate behavior documented above. |

This proves the LLD builds scheduler programming records from connection state and calls the internal queue path. It does not define a general C layout: this is one caller-specific stack record; `+27`, `+29..+31` are not explicitly written in the observed sequence, and no assumptions about their values are made. Other producer callsites build related but not identical records, so their bytes must be analyzed independently before any shared layout is claimed.

## Comparison with advertising producer

`r_lld_adv_evt_start_cbk` also constructs a temporary stack record and calls `r_sch_prog_push` via IP slot `+0x6c8`, with the record at `sp+32`. Its explicit raw stores have this correspondence:

| Temporary record offset | Advertising-event source/store | Comparison with connection producer |
|---:|---|---|
| `+0` | Function pointer from `r_ip_funcs_p +436`; relocation `ip_funcs.o +0x1b4` is `r_lld_adv_frm_cbk`. | Both producers store a frame callback pointer, but choose activity-specific callback functions. |
| `+4` | 32-bit value copied from advertising object `+4`. | Same object-relative source offset as connection event; semantic value is not independently decoded here. |
| `+8` | 32-bit computed value held in `s3`. | Connection path copies object `+8`; both are passed in the candidate start-time position used by BLE push, but equivalence of epoch/units is not established solely from these stores. |
| `+12` | 32-bit value copied from advertising object `+16`. | Same source offset as the connection producer. |
| `+16` and `+24` | Both receive `s5`, which was loaded from advertising object byte `+135`. | Both connection fields receive a value loaded from object byte `+142`; duplicate source per activity type, semantic role UNKNOWN. |
| `+20` | Advertising object byte `+22`. | Same source offset as the connection producer. |
| `+21`, `+25`, `+26`, `+28` | Explicit zero bytes. | Explicit zero stores also appear at these offsets in connection producer. |
| `+22`, `+23` | Byte `+22` receives `rwip_priority[16]`; byte `+23` receives constant `15`. | Connection producer stores halfword `0x0f00` here; encoding differs by activity producer. |

Two independent event producers therefore share several raw source/store patterns, but differ in callback pointer, start-time candidate computation, identifier source, and the `+22/+23` bytes. Treat this as a **LIKELY shared internal record convention with activity-specific fields**, not a recovered public ABI or a complete structure. Bytes `+27` and `+29..+31` are not explicitly stored in the advertising sequence cited above either; no initialization assumptions are made. Init, scan, sync, and other producers remain to be compared.

## Init and scan producer comparison

The same 32-byte stack-area pattern is visible in `r_lld_init_evt_start_cbk` and `r_lld_scan_evt_start_cbk`; each passes `sp+16` to the `r_sch_prog_push` IP slot. The source-to-record stores below are confirmed from each callsite:

| Record offset | Init producer | Scan producer |
|---:|---|---|
| `+0` | Function pointer at `r_ip_funcs_p +1120`, relocation `+0x460` -> `r_lld_init_frm_cbk`. | Function pointer at `r_ip_funcs_p +1008`, relocation `+0x3f0` -> `r_lld_scan_frm_cbk`. |
| `+4`, `+8`, `+12` | Object `+4`, `+8`, and `+16`, respectively. | Object `+4`, `+8`, and `+16`, respectively. |
| `+16` | Object byte `+81`. | Object byte `+64`. |
| `+20`, `+21` | Object byte `+22`; explicit zero. | Object byte `+22`; explicit zero. |
| `+22`, `+23` | `rwip_priority[2]`; constant `15`. | `rwip_priority[2]`; constant `15`. |
| `+24` | Value held in `s4`, loaded earlier from object byte `+82`. | Value held in `s3`, loaded earlier from object byte `+56`. |
| `+25`, `+26` | `+25` is explicitly zeroed; `+26` receives a derived boolean from object byte `+61`. | `+25` is explicitly zeroed; `+26` receives a derived boolean from object byte `+62`. |
| `+28` | Explicit zero byte. | Explicit zero byte. |

These producers reinforce a repeated offset pattern for callback pointer, time-like words, the copied object `+16` word, object `+22`, and a priority/constant pair. The bytes at `+16`, `+24`, and `+26` vary by activity. As with the advertising case, offsets `+27` and `+29..+31` are not explicitly stored in the shown sequence. The output from a stack record is still not a documented API layout; untouched bytes and ownership remain unknown.

## Auxiliary advertising, periodic advertising, and sync producers

All three event-start callbacks also pass stack records to `r_sch_prog_push` through the same IP slot. The observed stores are:

| Producer | `+0` callback relocation | `+4` | `+8` | `+12` | `+16` and `+24` | Additional stores |
|---|---|---|---|---|---|---|
| Auxiliary advertising | `r_lld_adv_frm_cbk` via IP `+436` | Object `+4` | Explicit zero word | Object `+16` | Both receive object byte `+83` | `+20` object byte `+22`; `+21`, `+25`, `+26`, `+28` zero; `+22/+23` receive a computed halfword. |
| Periodic advertising | `r_lld_per_adv_frm_cbk` via IP `+748` | Object `+4` | Explicit zero word | Object `+16` | Both receive object byte `+82` | `+20` object byte `+22`; `+21`, `+25`, `+28` zero; `+22/+23` constant halfword `0x0f00`; `+26` is set to byte `1`. |
| Sync | `r_lld_sync_frm_cbk` via IP `+328` | Object `+4` | Object `+8` | Object `+16` | Both receive object byte `+85` | `+20` and `+22` both receive object byte `+22`; `+21` zero; `+23` constant `15`; `+25` zero; `+26` byte `1`; `+28` zero (corrected sp+16 base). |

The callback targets are verified by `ip_funcs.o` relocations at offsets `+0x1b4`, `+0x2ec`, and `+0x148` respectively. In all three shown callsites, bytes `+27` and `+29..+31` are not explicitly written; no fill behavior is assumed. These examples strengthen the evidence for a common producer mechanism, but also show activity-specific use of `+8`, `+22/+23`, and boolean-like bytes `+25/+26`. They still do not establish which values are consumed as PHY/baseband settings or provide an app-safe structure definition.

These gaps block any custom scheduler experiment. Do not construct a C structure from the offsets above.

## Arbiter insertion timing-policy refinement — 2026-09-28

Selected archive `sch_arb.o:r_sch_arb_insert` reads the upper two bits of object halfword +20 at function offsets +0x10c/+0x1b2/+0x276/+0x2b0. A past-time candidate with those bits zero takes the rejection branch; nonzero values allow moving coarse +4 to the earliest reference time. Modes greater than 1 additionally read word +12 and require its signed wrap-aware coarse difference from the moved start to be at least `duration(+16)/625`; the same bound is checked after conflict-induced movement. Thus +12 is a CONFIRMED coarse-time bound used by modes 2/3, and those modes constrain movement to leave duration before that bound. Whether it is a named deadline, how its fine component is treated, and meanings of lower flag bits remain UNKNOWN. Mode 0 is LIKELY fixed-time scheduling; no custom object or flags were written. This refines raw policy arithmetic, not an application scheduler contract.

## Programming submission observer prepared — 2026-09-28

`CONFIG_C3_CIS_RE_PROGRAM_TRACE` is a separate default-off gate under ACL tracing. The local wrapper forwards the one raw descriptor pointer to the original `r_sch_prog_push`, preserves raw a0, and publishes its pointer plus words +0/+4/+8/+12/+16 to a preallocated ring. Those reads are supported by the consumer and LLD producer disassembly above; the record is our trace format, not a controller struct declaration. The linker wrap targets the symbol referenced by the relocation at IP +0x6c8. No descriptor, queue, arbiter, or baseband state is written by the observer. Callback concurrency and chronological ordering remain to be established by connected testing; no new ISR logging or allocation.

### Connected programming observer result

The new observer passed 60 seconds/nine reads (`20260928T192028Z`), with zero reported ring drops. ELF IP table +0x6c8 resolves to the IRAM wrapper, which calls the stock ROM veneer. A live ACL sample's raw words +4/+8/+12/+16 equal the observed LLD event-start coarse/fine/duration/selector values; +0 resolves to the traced frame callback. This is CONFIRMED for that captured workload and strengthens producer-to-consumer dataflow evidence. It does not establish payload/PHY/AA/CRC configuration, programming ISR order, or an externally owned event contract. See the full record in findings and `evidence/20260928_program_trace/`.

## Packer second argument recovered — 2026-09-30

CONFIRMED raw producer computation (ROM r_sch_prog_push):40030e12 reads producer env+257,40030e16 reads consumer env+256;40030e28 subtracts;40030e2e masks to15;40030e32 compares unsigned result<14;40030e38 inverts the boolean.40031038 sets a0 to original descriptor;4003103a moves predicate s3 to a1 before calling IP+1960. Thus a1 is `(producer-consumer)&15 >=14`, not an arbitrary PHY value. Exact hardware meaning of its packed bit10 remains UNKNOWN. Ghidra output20260930_ghidra_c3_rom.c helped isolate this chain; original instructions were checked. No prototype or state write added from decompiler inference.

Default-off reservation experiment: confirmed arbiter occupancy object+16 is changed2500->18000HUS only for installed idle DTM object with noACL slots and original/expected duration. Stock start propagates it into program descriptor+12; guarded program wrapper accepts corresponding18000 input. Source-off live test20260930_reservation_idle_serial.log:65 changes,zero guard failures,65 starts/64 requests,clean TestEnd. This validates acceptance, not ACL coexistence or final-event occupancy after request quota.

## Live BIS program backing and fine-time correction — 2026-09-30
CONFIRMED four captured queue entries all reference EMoffset0x0400 via hardware halfword+8 multiplied by2. Archive packer computes (1024+90*activity)>>1. They all use activity0, while channels differ; queued entries therefore retain a reference to shared activity storage, not private channel snapshots. Independent90byte-record allocation/lifetime remains UNKNOWN. Native test callback uses global test environment and requeues it; copying callbacks three times is not an ownership solution.

Stock DTM producer zeros input descriptor+8; Sync producer forwards object+8. Shared programmer consumes fine0..624. Owned live-BIS wrapper now forwards validated testenv+8 to descriptor+8. Live trace changes fine0 to95/589/342/95. Evidence20260930_bis_program_fine.json and producer disassemblies20260930_rxend_r_lld_{test,sync}_evt_start_cbk.dis. This fixes observed fine-time loss; no claim of independently measured RF phase or safe generic descriptor ABI.

## 2026-10-01 — supported-path raw program image preparation

c3_radio_jobs_program_image builds32 raw bytes, not a controller C structure. Words0/4/8/12/16 are callback/coarse/fine/duration/context from programmer reads and connected traces. Bytes20/21/22/23 are priority/0/0/15; byte24 selects activity;25=0 selects normal BLE packing;26=1 matches qualified single-RX flag;28=0 disables optional27/29/30 input branches. Other bytes are initialized zero. DTM producer+134..16a stores the ordinary-path fields, except its fine/context/activity are zero; sync producer and programmer consumption support independent values. No function return ABI inferred from incidental registers.

CONFIRMED packer+9e..c4 consumes byte24 and writes(1024+90*activity)>>1 to hardware queue slot+8. Queue mapper input0/stride16 differs from radio backing0x400/stride90. Programmer time writes are queue fields, not evidence that radio-record+8 is time. Software queue stores contextword16 separately. Evidence20261001_c3_program_descriptor_audit.dis and20260930_rxend_r_lld_test_evt_start_cbk.dis.

Builder is task-side/no submission. Duration1..32767HUS selects directly stored halfword path; larger durations have separate encoding intentionally unsupported here. Backing reservation, submission synchronization, lead time and native release remain unqualified for custom radio jobs. Historical static-only blockers elsewhere describe earlier checkpoints; paired scheduler acceptance does not qualify independent radio backing.

## 2026-10-18 — Measured insertion reference and startup floor

CONFIRMED with the optional fixed eight-record insertion trace: live
`rwip_prog_delay=3`. ROM4002fcca..fcea adds that many625-HUS coarse slots
and1000HUS to the current timestamp before comparing the requested time.
The required reference is therefore2875HUS (1437.5us) ahead of current time.
This exceeds the old two-BIS planner floor2500HUS (1250us).

Corrected the initial two-BIS insertion floor to5000HUS (2500us); skip whole
10ms BIG events and advance the existing event/payload counters together.
The pure anchor helper validates28-bit coarse/fine inputs, wrap direction and
ambiguous half-wrap transactionally. Tests include threshold equality,
negative lead, full interval skips and both wrap directions.

Measured successful first insertion after the change: margin9478HUS. Next
seven insertions:2999..3018HUS, native returns0, duration18000HUS, flags2001,
no scheduler pending/active/secondary pointers at the sampled entry. Thus
recurring lead is only about62..72us beyond the native reference on these
samples. The recurring planner floor remains2500HUS to avoid silently changing
late-control cadence; tighter scheduling/shorter reservation still needs work.

LIKELY: the old startup floor could admit a timestamp that native insertion
rejects. UNKNOWN: the exact earlier step8 failure, which predated this trace;
this measurement proves a policy mismatch, not retrospective causation or
exhaustive startup stability. Trace is defaultOFF and logs only from tasks.
