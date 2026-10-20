# ACL/BIS ownership handover investigation — 2026-10-19

## Conclusion and scope

**LIKELY software-lifecycle defect to investigate:** `head_owned()` in the
experimental BIS path conflates programmer-head ownership with arbiter-active
ownership. Native start callbacks run before nominal anchors. A future ACL can
therefore become arbiter-active before an earlier BIS descriptor has completed.
The original combined check could then refuse the BIS deadline or EOF processing.
Completion has since been separated (see follow-up below);the global deadline
stop still requires arbiter identity.

The failed reduced-guard run's retained snapshot is consistent with this chain.
It does **not** prove which descriptor was the hardware's current event, whether
the last deadline was refused, or that this is the sole cause of FSMERR2.
The initial investigation changed observations only. The follow-up below separates
queue-dispatched completion from global-stop ownership; abort gates and timing
guards remain unchanged. The failed-guard cause is still unproven.

### Questions answered

| Question | Result |
|---|---|
| Can REA's current native adapter analyze the C3 artifact? | No: verified adapter rejects this soft-float RISC-V profile. Installed Ghidra can analyze it directly; see tooling limits below. |
| Is the native BLE programming dispatch bypassed by direct push? | No. The real push still calls the native BLE programmer table entry. |
| Are programming/setup times the same as radio anchor times? | No. Scheduler callback lead is explicit in native instructions. |
| Is arbiter-active identity a radio-retirement receipt? | No. It tracks a different lifecycle. |
| Does the old crash log contain more evidence? | Yes: retained arbiter identity and two queued descriptors. |
| Was the exact refused-deadline chain observed? | No. Old snapshot lacked this path's last decision/head identity. Retained error fields remain build-qualified; ordered transition tracing passed bounded conservative live runs. |
| Does H4 suggest useful design directions? | Yes: distinct timing stages, referenced-record ownership and ISO-associated coexistence controls; no layout/address transplant justified. |

## Artifact/evidence identity

Local evidence labels below are **not REA Evidence IDs**. No successful REA native
Evidence record was produced for this ABI.

- **C3 archive:** pinned `libbtdm_app.a`, SHA256
  `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
- **ROM:** `esp32c3_rev3_rom.elf`, SHA256
  `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
- **Failed-run log:** `/tmp/c3-acl-guard-live.log`, SHA256
  `8034d1ea3054ebf84b231736dba484d1ba4cc50f410ab545cd146e55e3971012`.
  Failed firmware hash and profile are in [the failure report](acl_bis_guard_failure.md).
- **Extracted archive members:** `rwble.o`
  `01ef593f378002f4a25dfbd4ba8ad184bbe454a2653b2dfa92e1bee195a2b850`;
  `sch_prog.o` `f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c`;
  `lld_con.o` `258b50e0f6e7e0a2a98ce7d47cbfb0e0fa58f99c8c1905359fb45aa90bf66388`.
- **H4 archive:** `libble_app.a`, SHA256
  `1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6`.

Outputs remain outside Git: focused Ghidra project/exports at
`/tmp/c3-rea-guided`, analysis log `/tmp/c3-ghidra-focus.log`, existing whole ROM
and archive objdump files. No binaries, full decompilations or crash logs committed.
IDF/controller/chip pins are unchanged from the failure report.

## 1. Native timing and programming

**CONFIRMED instructions:**

- `sch_arb_prog_timer+0x44..0x58` subtracts `rwip_prog_delay` coarse units from
  the event's scheduled time; +0x18..0x30 supplies a now+400HUS lower bound.
  ROM counterpart begins at4002fb70. One coarse unit is625HUS (312.5us).
- Prior measured/pinned value was `rwip_prog_delay=3`; previous callback traces
  measured approximately931.5us lead. This is not a fresh measurement of the
  failed event. See [scheduler evidence](scheduler_layout.md).
- `r_sch_prog_push+0x22e..0x244` invokes `r_ip_funcs_p+1960` before updating
  producer/count at+0x246..0x260. Direct `__real_r_sch_prog_push` retains dispatch.
- `r_sch_prog_ble_push_hack` writes ET fields at+0x9a/+0xc4/+0x16e, checks
  anchor >= now+350HUS at+0x17a..0x1b8, then the timely path writes shared
  `0x60031100 = 0x80000000 | slot` at+0x2a8..0x2b4. Programming has an immediate
  shared-hardware effect even though execution is time-tagged.
- The descriptor's duration+12 is converted to microseconds as `(HUS+1)>>1` for
  short durations (`r_sch_prog_push+0x1a6..0x1dc`). Our descriptor2000HUS is1000us;
  its separate arbiter reservation3000HUS is1500us. These are different budgets.
- ACL's ECO start wrapper performs substantial preparation before calling the
  ROM start body at+0x3a8. ROM4001b0f6..4001b13a copies environment+4/+8 to
  descriptor+4/+8 and environment+16 to descriptor+12. Native ACL uses the same
  environment duration for its arbiter reservation and descriptor duration.

**Timing hypothesis:** let BIS anchor beT, reservation1.5ms, next ACL anchor near
T+1.5ms+guard, and callback lead approximately0.93ms:

| Guard | Approximate earliest next ACL preparation | BIS deadline |
|---|---|---|
|1.25ms|T+1.82ms|T+1.00ms|
|250us|T+0.82ms|T+1.00ms|

The smaller guard admits a case in which ACL preparation advances the arbiter
before the BIS's stop request. This is an example envelope, not a reconstruction
of the failed event's exact timestamps or a hardware minimum.

## 2. Recovered crash evidence

The old log contains a checksum-validated reset-surviving record:

`irq=00000100 status=00400020 mode=0010070f indication=0004003e`

`active=3fcb728c queue=020503 object=00000000`

**CONFIRMED:** previous live identity records map `3fcb728c` to ACL1. Packed queue
fields decode to consumer3, producer5, count2. Mode bit26 was clear at capture.
Thus the arbiter pointed to ACL while two programmer entries remained queued.
This does not identify the hardware-current descriptor or those entries' callbacks.

`object=0`, state/cursor`ffffffff` and unavailable generic RX observations are
expected limitations of the old recorder: it primarily queried `lld_test_env`,
which this replacement path does not publish. They are **not evidence of a
corrupted RX cursor or missing replacement object**.

The native error fallback, its optional callback and raw status sources are
confirmed in [the preceding report](acl_bis_guard_failure.md). Focused Ghidra
output corroborates them, but extra inferred parameters and overlapping global
aliases in relocatable-object decompilation are not adopted as ABI/layout facts.

A further limit: `r_sch_prog_hw_reset_try` masks error status with`0x20001`.
`0x00400020 & 0x20001 == 0`, so that observed generic recovery branch is not a
justification for safe recovery from this error. Installing the missing error
callback would not itself fix the cause.

## 3. Ownership checks and native stop/remove behavior

**CONFIRMED source,initial version before2bc8c0c:** experimental `head_owned()` required both a matching queue
head callback/token and `sch_arb_env+8 == object`. `frame()`, `deadline()` and
end-wrapper entry use it. A false result makes deadline refuse the global abort;
frame processing returns with a fault rather than draining/removing the job.

**CONFIRMED ROM:** `r_sch_arb_remove`4002ff54..4002ff64 clears the active pointer
only if it matches the object. With mode1 and a foreign active object, it returns
zero without clearing that foreign pointer. Archive equivalent+0x3e..0x4a agrees.
Therefore successful mode1 removal alone is not proof the object was active or
that its programmer entry retired.

Native `r_lld_test_stop` branches on its own environment state+42:
state0 removes pending work; state1 ORs bit26 at4002a968..4002a970 and advances
state at4002a972..4002a974. It does not consult arbiter active. This is native
single-test lifecycle evidence, **not authorization to use the same abort rule
while sharing hardware with ACL**. No native ACL bit26 writer was established
in this bounded search.

The direction is to distinguish queue identity, arbiter identity, hardware
current-event identity and retirement. Removing the arbiter check blindly can
abort a foreign event; retaining a combined predicate blindly can strand our
own event. The missing hardware attribution/order must be measured first.

## 4. H4 comparison

An independent instruction recheck of H4 member58.o,
`r_sym_ble_KufRRLcH0grts5OsqfbT`, found the ISO-associated threshold getter at+a0,
a >=5000 clamp at+a8..b2, conversion at+b8, and low24-bit writes/enabling bit31
at600c1214. A converted literal1000 is similarly written to600c1234. Units are
UNKNOWN; this is not evidence for a5ms C3 guard or corresponding C3 addresses.

H4 also separately stages transaction timing/receive windows and checks two
hardware-exposed record references before copying/reusing records (57.o:Vli
+0x1c4..0x1f0). This suggests auditing hardware references independently of
software queue consumption. See [H4 ISO preparation](h4_iso_preparation.md) and
[radio controls](h4_radio_aux_controls.md). No mandatory ISO-only engine or
transplantable ABI was established.

## 5. Read-only recorder added

The error-IRQ recorder now stores24 replacement-path words in RTC no-init RAM:
expected object/callback/token; publication/EOF/retirement/fault flags;
actual arbiter pointer and queue head; deadline calls/writes; last deadline
clock and separate queue/arbiter ownership flags; last frame status/token/clock;
current requested anchor, removal status and packet counts.

Deadline ownership flags: bit0 queue matches, bit1 arbiter matches, bit2 EOF,
bit3 published. These are component recording fields, not native bit meanings.
The capture is a last-state observation, not a complete ordered history.

Snapshot version advances from`c3be0007` to`c3be0008`; checksum includes the new
words. Older records are rejected. Added RTC storage is96bytes. No allocation,
logging, IRQ acknowledgement, assertion suppression or controller-state change
was added in callbacks. Deadline/frame recording adds clock reads and compact
DRAM stores only. Existing abort/retirement predicates remain unchanged.

**Build-qualified only:** experimental and default-off builds and the existing
host gate pass. The new observer and error capture are IRAM-resident. No firmware
was flashed, no radio experiment was run, and the new error fields were not
runtime-qualified by provoking another fault. The existing working player is
unchanged on the device.

## Tooling limitation and reproducibility

REA CLI6.7.0 was run with Hopper, then with the installed Ghidra12.1.4 selected via
process-local `GHIDRA_INSTALL_DIR`. Both native attempts returned
`capability_unavailable`: Hopper does not admit RISC-V; REA's verified Ghidra
RISC-V lane requires `EF_RISCV_FLOAT_ABI_DOUBLE`, while this ELF declares soft-float.
No ELF flags or ABI were altered, and no Codex/REA registration was changed.

The direct installed Ghidra headless fallback imported exact archive members into
an owned temporary project and exported selected functions. Its automatic language
was`RISCV:LE:32:AndeStar_v5`, compiler`gcc`. Relocatable-symbol aliasing and inferred
signatures remain limitations; all promoted conclusions were checked against
original instructions/relocations or recorded runtime evidence. This is ordinary
Ghidra/objdump evidence, not a successful REA Evidence ledger.

## Next steps

1. Keep1.25ms guards. Capture actual ACL preparation/EOF and BIS push/deadline/EOF
   in one controller-clock ring; the new error snapshot closes only part of this gap.
2. Determine whether queue-owned BIS can outlive its arbiter-active identity and
   correlate that handover with our current refusal flags.
3. Establish hardware current-event attribution before changing the global abort
   predicate. Audit native error/transition handling without masking errors.
4. Consider end-on-valid-packet to shorten the common receive case, while still
   bounding the missed-packet case safely; it is not by itself a guard fix.
5. Only then reconsider compact reservations or other guard values.


## Follow-up — ordered transition recorder

Added a fixed 64-record DRAM first-window trace (2304 bytes). Each record stores
kind, controller coarse/fine time, arbiter active pointer, packed queue indices,
head callback/token and two raw arguments. Producers briefly mask interrupts on
unicore C3; no allocation, logging, controller writes or ownership-policy change.
It freezes at capacity and is not reset between sessions until reboot. It is
not RTC-retained: a reset loses this ring; the versioned fault snapshot remains
available separately. No complete-history claim is possible after capacity.

Kinds: 1/2 before/after native ACL start; 3/4 before/after native ACL frame;
5 before BIS programmer push; 6 BIS frame entry; 7 deadline entry;
8/9 before/after native programmer-end wrapper. ACL frame arguments remain raw;
the recorder does not relabel every callback as EOF. Queue contents are sampled,
not proof of hardware-current identity.

The existing ACL trace configuration conflicts with parts of the receive test.
Therefore the single/BIS diagnostic installs only the two established ACL
machine-call wrappers when full ACL tracing is off; when full tracing is on,
its existing wrappers supply the same observations. There are no new inferred
native prototypes. The observations are drained from the calling task after the
bounded run returns, including a failed return. On a retained-ownership failure,
producers can still append until capacity; readers consume only already
published entries on this single-core implementation.

Next experiment: retain conservative 1.25ms guards, run a short bounded test,
and verify whether arbiter advancement precedes programmer retirement. Do not
repeat the failed reduced guard merely to obtain a crash. If no transition is
observed, report that bounded negative result and extend the observation window
before changing ownership permission. Hardware-current attribution remains open.


## 2026-10-19 — conservative live qualification

**CONFIRMED, bounded runtime:** C3 rev0.4, same pinned IDF/controller,
20-second mono48k/100-byte BIS1 diagnostic, Mac central with 30ms requested ACL,
1.25ms guards unchanged. Image SHA256
`fb4deebc94fe2f849461051e2948fbc9082cca227f68cbe8deff7c6d1b1e27fb`.
Received1998/1998 selected opportunities;3 unscheduled counter gaps (max gap2),
1998 valid decoder frames+3 PLC, errors/drops/stale0. Clock1998accepted/0rejected,
correction-1165HUS. Clean radio/worker/lease return; central performed156 reads
of255bytes over28seconds and stayed connected. I2S drops/errors0; underrun
counter2 was already2 at the first five-second progress line and did not grow.
This does not establish where within the opening five seconds they occurred.

All64 ordered records were captured. The sampled first window contains8 BIS
pushes (7 completed before capacity),2 ACL preparation pairs and9 programmer-end
pairs. BIS object3fc9d804 and ACL object3fcb7fac are distinct. For all7 complete
BIS samples: preparation lead931us, deadline+1006us, wrapper-return retirement
+1032us relative to the recorded BIS anchor. The two ACL preparation wrappers
took26us and24.5us. Controller time conversion uses coarse625HUS+fine,2HUS/us.
No matching queued BIS/foreign-active mismatch occurred in this sampled window.
It does not exclude a mismatch after the ring filled or under different phase.

Example observed order: BIS retirement clears arbiter-active and decreases queue
count; subsequent ACL preparation sets its own arbiter identity and publishes its
entry; ACL frame completion clears that identity before programmer retirement.
In this run the empty queue still contained stale callback/token bytes: only
nonzero queue count/valid entry permits treating those bytes as queued ownership.
The opening trace therefore supports the conservative lifecycle but neither
proves nor disproves the failed250us experiment's proposed overlap mechanism.

Source logs remain outside Git. Serial log SHA256
`752c94cec3785c38fb748d899a652a79804f40337a8f5ea85db102fd23e23979`;
central log SHA256
`72c6ddf7f46d1affda4a9f98e79d5e41c9fbf98cf32fb5d63d93852eab299c84`.
Next: observe a later bounded window or freeze-on-ownership-disagreement history
at conservative guards, and recover hardware-current attribution before changing
abort permission. Do not interpret successful wrappers as proof of a safe250us
guard. Normal playback image is restored after the bounded diagnostic.

Normal player restored and verified after diagnostic: image SHA256
`13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`.
Short observation reached2601valid frames per BIS,loss0/0,decode_errors0,
input/output drops0,scheduler fault0,I2S drops/errors0,one underrun counter.
Serial capture closed. This is a short regression only.


## Follow-up — rolling history and disagreement freeze

The diagnostic recorder now overwrites its oldest entry after64 observations,
retaining recent transitions through the entire bounded run. It freezes if a
nonempty, bounded queue has a valid head matching our published callback/token,
EOF is not observed, and arbiter-active differs from our object. This is an
observation trigger, not proof of a bug or hardware ownership and not permission
to abort. Existing deadline/frame/retirement predicates remain unchanged.

Each record adds component flags: bit0 queue head valid with bounded/nonempty
count; bit1 our state published; bit2 EOF observed. Buffer storage is2560bytes.
Total count and chronological sequence numbers distinguish overwrite from a
complete trace. Logging first stops producers under interrupt masking, making
task draining safe even if failed retirement keeps the experiment marked used.
The buffer and stop state remain one-session-per-boot diagnostic state. A reset
still loses the rolling history; the RTC last-state fault snapshot is separate.
The prior first-window description applies to commit8dd3e10 only.

Diagnostic firmware build passes; transition recorder and ACL wrappers remain
IRAM-resident. Radio qualification of the rolling version is recorded below.


### Rolling-recorder live check

20s conservative run with image
`19e9b84df52eb3fb6a1678d27b6da75bedd8b6fb85128769af290e85d924e25d`:
2001 selected opportunities,1993 receptions,8 selected misses/PLC,no unscheduled
gaps; clock1993accepted/0rejected,correction-1174HUS. Radio/worker clean;
decode errors/drops/stale0; I2S drops/errors0,underruns2. Mac147 reads of255bytes
and stayed connected. Recorder sampled18708 transitions,retained64,disagreement0.
This exercises overwrite/drain through the run; the freeze branch itself was
not triggered or hardware-qualified. No ownership-disagreement event observed
at sampled boundaries; no claim of continuous hardware attribution.
Serial SHA256 `6de619669fd9d1d0007412349d08256da4144e9cb850d5682442a2624f03e810`;
central SHA256 `5c73452fb6b1efdec2638e9baa3b9a4580035c21c9739470f03fad75fa87f073`.

## Queue completion separated from global stop permission

Further exact instruction check of pinned `sch_prog.o`:
`r_sch_prog_end_isr_handler+0x1e` reads consumer at sch_prog_env+256;
+0x28..0x42 maps exchange memory via PLF+188 and reads consumer-indexed16-byte
record state bits3..5; +0x36/+0x62 validate nonempty count and queue-entry+12;
+0x8e..0xa2 load callback/token from this queue entry and invoke callback;
+0xa4..0xcc clear validity,decrement count and advance consumer. No arbiter
active identity test occurs in this handler. Evidence is original instructions
and relocations, not inferred decompiler signatures. Input member remains the
hash-pinned `sch_prog.o` listed above. This correlates software head with its
indexed exchange-memory record; it does not identify a separate hardware-current
register usable for arbitrary global abort.

Accordingly, experimental BIS frame dispatch and native-end wrapper admission
now validate queue ownership alone (published,bounded/nonempty queue,valid head,
matching callback/token). Global bit26 deadline writes still require BOTH queue
and arbiter identity. A foreign callback/token cannot authorize our completion.
Frame EOF removal remains mode1,which cannot clear a foreign active pointer;
existing removal-result,EOF,producer/count/validity and bit26 retirement checks
remain. No force reuse or controller error suppression. A refused deadline still
sets fault and prevents reuse: this is not a claimed fix for the reduced-guard
crash. It removes an unsupported requirement from queue-dispatched completion,
while retaining conservative global-stop permission.

Native hardware state semantics and the failing250us ordering remain unresolved.
The change stays confined to the default-off ACL/BIS diagnostic; normal official
ISO backend capability is unchanged. Conservative live recheck follows.


### Queue-completion conservative live recheck

Image `6cd5848c9f7d73135cac79e5485c75015993840fa6e892ff8f52cc52a99effbe`:
20s,2000selected/2000received,PLC0,unscheduled0,clock2000/0,correction-1111HUS.
Selected opportunities1/3=1334/666 (not duplicate recovery across both copies
within one event). Radio/worker/backing/lease clean; decoder errors/drops/stale0.
Mac149 reads of255bytes,connected at end. I2S drops/errors0,underruns2;PCM queue
2000pushed/2000consumed. Recorder18694 transitions,retained64,disagreement0.
No claim that the new completion rule was exercised under foreign-arbiter
handover: that condition did not occur in the sampled run. Diagnostic build and
host gatePASS. Normal global-stop permission is unchanged.
Serial SHA256 `40c050864d4887995fdff8e731fd67ebbdd7dffbc1c6d5dc6c6ddd7b04e3ae0f`;
central SHA256 `01fa17b170948dfd77b8f1b35e84ad1a596a29608adceb72478934b51bc69f26`.

Normal stereo image `13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`
restored after both tests. Short observation reached1398valid/BIS,loss0/0,
decode_errors0,scheduler fault0,I2S drops/errors0,underrun counter2. Serial closed.


## Read-only exchange-memory state attribution probe

The next diagnostic adds native-indexed16-byte exchange-memory observations to
each rolling transition. Mapping uses the existing evidence-backed PLF+188
machine shim with offset0, cached in task setup and validated as a256-byte RAM
range. It never changes the mapping or slot words. Recorded packed words contain
head/next halfword+0 in low16 and backing-reference halfword+8 in high16; a
separate word contains masks of raw state2 (low16) and raw state1 (high16) across
all16 slots. Component flagbit3 marks available mapped observations. This is
ordinary sequential sampling: hardware may change between reads, so neither the
masks nor queue sample are an atomic hardware ownership receipt.

Static basis: pinned sch_prog.o RX handler+16..34 indexes the consumer slot and
reads `(halfword0>>3)&6`; end handler uses `(halfword0>>3)&7` as already recorded.
ET reset+80..9c reads the same three bits; raw2 at+12e..15c is rewritten to raw4,
then invokes the end handler viaIP+0x904 at+160..170. Other paths rewrite raw0/1
to raw6 and invoke skip. This supports measuring state transitions, not naming
raw2 as current/running or authorizing a global stop. The observed reset helper
is conditional on its native reset flag, not a normal-event state specification.

Backing references are independently established by packer writes: expected
activity2 reference `(1024+90*2)/2 = 0x025a`; activity1 reference0x022d. A reference
identifies storage used by a slot, not proof that the hardware is executing it.
No stop/retirement policy changes in this step. Ring storage grows to3328bytes;
new work is bounded RAM reads/stores only, with task logging after stop.


### Hardware-state live result

20s conservative run,image SHA256
`f177ffdae6e37ce60350b88104dd61c4a28435e863f10f142b75f53c6399a557`:
1979selected/1977received,2selected misses+22unscheduled gaps=24PLC;
clock1977accepted/0rejected,correction-1167HUS. Selected copies1/2/3=
1317/150/510. Decoder errors/drops/stale0,radio/worker/backing/lease clean.
Mac155 reads of255bytes/28s,connected at end. I2S drops/errors0,underruns2.
Recorder18584 transitions,retained64,disagreement0. Added observer cost and
phase-dependent skips are not isolated by this one run; do not claim a latency
or loss-rate improvement. Callback code remains IRAM-resident; host gatePASS.

All64 retained records paired with mapped hardware observations. Sampled ACL
post-programming(kind2):2 records,head raw1,reference022d,exactly one raw1 slot.
Sampled ACL RX/TX frame boundaries:raw2 with reference022d,singleton raw2 mask
matching consumer. BIS RX callbacks:6 records at raw2,reference025a,singleton
raw2 matching consumer. BIS deadlines:6 raw2 records with same singleton match.
All8 programmer-end entry records show raw3,with022d for2ACL and025a for6BIS.
No other raw2 slot was sampled at those points. Completion return includes one
additional BIS event whose entry preceded the retained window.

**LIKELY:** raw1 represents staged/pre-anchor work and raw2 represents active
execution,while raw3 is compatible with idle/completed records. **CONFIRMED:**
these raw values and backing-reference correlations occurred at those callback
boundaries. **UNKNOWN:** whether raw2 is a sufficient/exclusive hardware-current
receipt with multiple entries outstanding,or during the failed transition.
Every nonempty retained queue count was1. Sequential reads and a tiny retained
window cannot prove uniqueness for the full run. No new abort permission given.

Serial SHA256 `dcfbc8027332e99496908d860c9e7d79a47b9029a17d013d8cdb504e64a940cc`;
central SHA256 `e2705a253740ddfdd6ccfc7080f5a9f9e7fbf80238ed4b1fde48c7ed931390a0`.
Next useful evidence is a native two-entry queue observation showing staged and
executing slots simultaneously,without first relaxing abort permission or blindly
changing guard values. Include baseband error-transition correlation if naturally
observed; do not suppress asserts or deliberately reuse unretired storage.


A useful non-destructive follow-up source is the normal stereo player's existing
multi-subevent programmer queue. Observe that already-qualified queue read-only
rather than creating a new overlapping ACL/BIS activity. It can test whether
raw1 staged slots coexist with a unique raw2 slot,including near EOF/next-anchor
boundaries. Even a positive result does not alone authorize global bit26 while
sharing ACL; correlate record references,consumer advancement and fault cases.

Restored normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211;
short observation998valid/BIS,loss0/0,decode_errors0,scheduler fault0,I2S drops/
errors0,underrun counter1. Serial closed; no full-duration regression claimed.


## Native multi-entry queue task observer

`C3_CIS_RE_ET_QUEUE_OBSERVE` is a default-OFF diagnostic requiring periodic sync
trace. It samples at most32 snapshots with a minimum137ms separation,from the
existing task drain only and only while queue count2..16. No new callback,ISR,
radio event or controller-state write is installed. PLF+188 maps offset0 through
the existing machine shim; mapped256-byte region is range-checked. Interrupt
masking keeps software queue fields coherent while sampling,not hardware state.

Each line records consumer/producer/count,software valid-entry mask,all16 raw
three-bit states packed as nibbles(slot0 in low nibble),raw1/raw2 masks,head
halfword0 and backing reference+8,head callback/token,and the last raw2 slot's
reference. `ref2` identifies a unique slot only if raw2 mask has exactly one bit.
Timestamp is ESP timer task-entry time,not an ISO timestamp or RF anchor.
The scanner reads words sequentially,so transitions can occur during a snapshot.
It does not call a mask a hardware-current receipt or grant stop permission.

Purpose: inspect already-qualified normal stereo subevents queued in advance,
without creating new overlapping ACL/BIS events or reducing guard values. This
isolates a hardware-state question from the experimental ACL admission geometry.


### Multi-entry live result (analyzed 2026-10-20)

Normal stereo image with task observer enabled:
`b711f7f211402a06dce29948e0a59b77f346d2a82edb795c5cd3b9d06092cbed`.
45s capture produced15 qualifying snapshots over11,879,760us. Every snapshot
had count2,exactly2 valid entries,one raw1 slot and one raw2 slot. Raw2 always
matched consumer;raw1 was the next valid queued slot. Head reference and unique
raw2 reference were both030e (activity6 under the confirmed packer transform).
This is a different backing activity from the ACL/BIS diagnostic's activity2.

Example:consumer0,producer2,count2,valid0003,states33333312/33333333,
raw1=0002,raw2=0001,head=030e2912,ref2=030e. Wrap examples included consumer14,
producer0,count2,validc000. No sampled raw2 outside valid entries,extra raw2,
reference mismatch or queue-mask overlap was observed. This establishes that
raw1 and raw2 coexist for staged and executing-shaped work in the same native
multi-entry programmer queue. It strengthens the executing-slot interpretation;
it does not validate global abort after arbiter advance,transient/error states,
or all16-entry workloads. Reads remain sequential and samples task-phase biased.

Playback reached4200valid/BIS,loss1/1,decode_errors0,scheduler fault0,I2S drops/
errors0,underrun counter1. Loss is not attributed to the observer by this single
run. Host gatePASS. No ACL was active in this test. Capture SHA256
`88095efe30c260ab5bf67e6b3c49e38c5049816dba251ef0a49f6eb6cee3e0c1`.
Logs remain outside Git. Restoring the original normal image and disabling the
build option follows; no production ownership permission changed.

Next: qualify a read-only hardware-identity verdict combining valid queue head,
callback/token,unique raw2 slot,backing reference and stable repeated reads.
Record disagreements against arbiter identity before considering a new global
stop predicate. A matching verdict is evidence for attribution,not permission
by itself. The failed250us path has still not been reconstructed or rerun.

Both ON and OFF firmware builds pass; the observer symbol is absent from the OFF
image. Restored saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211.
Short post-restore observation1799valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,underrun counter1. Serial closed;build option leftOFF.


## Observation-only hardware identity classifier — 2026-10-20

Added `c3_et_identity.h`,a component observation format,not a native structure or
ABI. A match requires available mapped observations,matching repeated sampled
values,a bounded/nonempty valid queue head,published/not-EOF lifecycle,expected
callback/token,expected backing reference,head raw2 and exactly one raw2 bit at
the consumer. Each failed condition has a separate reason bit. A match is not
stop permission;changed samples are uncertainty,not controller errors.

The experimental rolling recorder reads head word/reference before and after
its slot scan and repeats the raw2-mask scan. Equal readings set the stability
input;sequential reads can still miss transitions or ABA. It records classifier
reason flags and counts matching observations and reason frequencies for its own
published queue head. EOF-shaped raw3 observations normally reject as STATE and
MULTIPLE(no raw2);this is expected,not a fault. No runtime verdict changes the
global bit26 check,retirement policy,admission guard or controller assertion path.

Host tests include single/multi-entry and consumer15 matches,missing/changed
observations,empty/oversize/invalid queue,unpublished/EOF state,foreign callback,
wrong token/reference,raw3,zero/multiple/foreign raw2 masks,and invalid shift
indices. Focused UBSan test passes;classifier does no allocation/logging/MMIO.
The header is inlined in controller callbacks,with no inferred native prototype.
Ring adds64 words(256bytes),total3584bytes;fixed reason counters add44bytes.


### Identity classifier live qualification

Conservative20s BIS+Mac ACL,image SHA256
`22eea5a8e9c61821900987f11654b4f601f06c431952d827b349271eb1634f32`:
1994selected,1991received,3selected misses+6unscheduled gaps=9PLC;
clock1991accepted/0rejected,correction-1154HUS. Radio/worker/backing/lease clean;
decoder errors/drops/stale0,I2S drops/errors0,underrun counter2. Mac144 reads of
255bytes,connected at end. Rolling trace18628 transitions,retained64,no sampled
queue/arbiter disagreement. Existing unrelated sync observer reported54 dropped
records;do not describe the whole controller trace as lossless.

Of7974 own published/not-EOF valid-queue observations,3986 matched all classifier
conditions;3988 had STATE and MULTIPLE reason bits only. No available/stability/
queue/lifetime/callback/token/reference reason was counted in that filtered set.
The STATE/MULTIPLE pair is consistent with sampled completion raw3/no-raw2
boundaries;aggregate reason counts alone do not retain every rejected raw value.
These are observation outcomes,not packet errors or changes to abort authority.
The special foreign-arbiter case was not exercised;therefore this run does not
qualify a new stop rule or establish the reduced-guard failure's cause.

Diagnostic build,integrated host gate,and focused UBSan testPASS. No out-of-line
classifier symbol is emitted;callback caller remains IRAM-resident. Source logs
outside Git,serial SHA256
`3759086341a06dbedca985b87f61302aa4bc9cbe8d3c92830e6b6b804106a351`;
central SHA256 `37f77d12578197ea9634fab0ef5835ab90ce33d3916cb0871f76cae073e38b26`.

Saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored after diagnostic. Short check1798valid/BIS,loss0/0,decode_errors0,
scheduler fault0,I2S drops/errors0,underrun counter1. Serial closed.


## Intermediate asymmetric guard experiment — 2026-10-20

The leading guard is deliberately kept2500HUS(1.25ms). Native preparation lead
is about931us,so reducing that side to1ms would leave only about69us after the
previous nominal ACL duration before BIS preparation;actual cleanup margin is
not established for that change. Instead only next-ACL clearance is optionally
2000HUS(1ms),default2500HUS. This moves the earliest next ACL preparation estimate
to BIS anchor+1.5ms+1ms-0.931ms=+1.569ms,versus sampled BIS retirement+1.032ms:
about0.537ms estimated margin. Timing observations are bounded,not worst-case
proof. No global-stop or retirement policy is changed.

The temporary default2500 `C3_CIS_RE_ACL_BIS_NEXT_GUARD_HUS` accepted only2500/2000 and required
the default-off single BIS/ACL diagnostic for2000. Legacy GUARD_HUS continues to
reject every value except2500;the failed symmetric250us experiment is not enabled.
Geometry helper tests preserve the leading boundary and verify the new strict
trailing boundary,previous-interval projection and rejection of unsupported guards.
The ordinary helper still uses symmetric1.25ms geometry. The reclaimed250us is
admission clearance,not a change to1.5ms reservation or1ms receive deadline.


### Initial20s intermediate result

Image `52795b167003336154a484b72edfb8d6b388f7b909a5754c94e1bc4baddcff40`:
1995selected/1992received,3selected misses+5unscheduled gaps=8PLC;
clock1992accepted/0rejected,correction-1102HUS. Decoder errors/drops/stale0;
radio/worker/backing/lease clean;Mac144 reads of255bytes/28s,connected at end.
Identity3990matches/7980own-queue observations;remaining3990 have STATE/MULTIPLE
reasons only,no queue/arbiter disagreement observed across18730 trace samples.
This first image did not count admissions exclusive to the new trailing region,
so it cannot establish that the smaller boundary was exercised. A following
120s image adds `new_trailing_region_selected`,counting selected opportunities
which the ordinary symmetric helper rejects. A clean run confirms retirement of
those selections;after failure the selection counter alone is not publication
or retirement proof. Longer duration addresses previously observed phase drift.
Serial SHA256 `fe2ff5be81f47be2b6583552aba06b4fcfe5424dc21ed8e3869adf1e222fa195`;
central SHA256 `37f77d12578197ea9634fab0ef5835ab90ce33d3916cb0871f76cae073e38b26`.


###120s result — reduced boundary not exercised;option removed

Image `8fdc7ae112d9f7c41daf06edae73729800eac5fecfeec5b1bf6693d5f0e53316`:
10331selected/10327received,4selected misses+1671unscheduled gaps=1675PLC.
The coverage counter was0:every selected opportunity also fit the ordinary
symmetric1.25ms geometry. Therefore this run does NOT qualify the smaller guard,
show that it improved admission,or reproduce the failed250us overlap. The
experimental option/helper/counter changes were reverted before commit;current
code still rejects reduced guard settings. Temporary images/logs stay outside Git.

Valid fraction10327/12002=86.044%;PLC1675/12002=13.956%;unscheduled1671/12002=
13.923%. Selected-packet misses4/10331=0.0387%. These counters distinguish radio
reception from opportunities never admitted. Run-start phase differs from the
previous120s baseline,so its lower PLC count cannot be attributed to a guard
that admitted no additional events.

Clock10327accepted/0rejected,correction-6766HUS;selected copies1/2/3=
8148/1085/1094,no duplicate-copy recovery claim. Radio/worker/backing/lease clean,
decoder errors/drops/stale0. Mac659 reads of255bytes/130s,connected at end.
Recorder101949 transitions,no sampled arbiter disagreement;identity20659matches/
41407 own-queue observations,other20748 state/multiple only. Existing sync
observer trace loss remains distinct from packet loss. No assert,WDT or native
error was observed. Normal and diagnostic builds and host gate passed before
experiment;the timing capability is deliberately not retained without coverage.

Next direction: measure actual ACL completion against its nominal reservation
and the cause of rejected BIS anchors. Do not assume all admission skips require
smaller guards or relaxing global stop. An actual native completion receipt may
expose a usable gap earlier than the conservative nominal-duration model,but
that identity/lifetime binding must be recovered and observed before use.

I2S12002pushed/12002consumed,drops/errors0,underrun counter2. Source logs stay
outside Git:serial SHA256
`4dc9eeb41cff5b4b0f2a898ff9f8fd1f8ef351948d3ea98650e26c5a08754ee2`;
central SHA256 `0ce2bfdf31830769d349433b0270a82b7603503612d38085a6f70325d75aa3c3`.
Stale NEXT_GUARD_HUS values other than2500 are explicitly rejected,not ignored.

After rollback,diagnostic2500HUS buildPASS. Focused native-CMake execution of the
new rejection clause accepts2500 and rejects2000/500;the timing capability was
not retained. Saved normal image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored;short observation2999valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,underrun counter1. Serial closed.


## Follow-up:actual ACL budget and candidate selection

The next investigation measured native programmed duration versus bound EOF
handler return and found a first-anchor-only planner issue. A controlled task
pause qualified reception of a previously skipped event through its third copy,
with guards unchanged. See [budget and candidate evidence](acl_budget_and_candidates.md)
for exact scope,loss accounting,resource receipts and remaining limitations.
