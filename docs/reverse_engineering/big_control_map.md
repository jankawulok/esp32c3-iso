## Exact-instant live BIG map application — 2026-10-04

Implemented a fixed one-entry SPSC mailbox: task validates control payload and
publishes decoded map/CSSN with release ordering; the controller callback consumes
with acquire ordering. Callback alone owns pending state and active map. Repeated
control copies are suppressed by the single task producer. Apply runs before
both audio and control channel calculations. Known missed instant or pending
conflict latches a fault, blocks new RX starts, and requests owned shutdown from
the task. A completely unheard control procedure is not yet detected/reacquired.
Sixteen preallocated apply receipts are logged after shutdown; no callback logs.

ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd,
C3 rev0.4. Full target build/flash PASS; image SHA256
acace20737382fc901deb5ff7d5126379ac14ca732cd7e30ff3b93e56c945b03.
Host map tests PASS under ASan/UBSan, including wrap and missed instant. Target
disassembly confirms consume/apply in IRAM, byte/halfword member copies, and no
allocator/log/helper calls from consume except IRAM apply. Live30s bounded test:
CONFIRMED eleven receipts have counter==instant, CSSN7→0 wrap, pending0/fault0.
2927valid/74lost of3001 (2.47%), zero codec errors, zero worker drops/pending,
9003 queue releases, retire_bad0, assertFalse, owned shutdown receipt confirmed.
All74 losses joined:71 no exposed descriptor,3 raw errors. nRF299 CRC-valid
fixture matches, STOP1. Source stopped and ports closed.

LIKELY stale maps contributed to earlier loss; preceding same-layout no-apply
run lost5.30%, but different BIG/RF conditions prevent a controlled causal rate
claim. UNKNOWN residual RF/timing cause and production stability. This fixture
still has TWO audio copies plus control. Native fourth activity is not enabled.
Next: qualify five logical activities, fourth backing and four-job ownership,
then restore third audio copy while retaining the control opportunity. Pool token
encoding already has two index bits (0..3), but capacity/validation is currently
three and completion join assumes three; update explicitly, never bypass guards.
Evidence: notes/evidence/20261004_big_map_apply_*.

## BIG control RF reception confirmed — 2026-10-04

Implemented default-off `C3_CIS_RE_BIG_CONTROL_RX_PROBE`: first/middle audio
plus logical slot2 control, using qualified activity3 ownership and AA/CRC
halfwords. Task computes control offset; IRAM prepares control CSA2/time. Control
payloads bypass LC3 and phase tracking. No live channel-map mutation yet.

ESP-IDF fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd,
C3 rev0.4. Full target build and flash PASS. Installed image SHA256
3102bc7de9271a1cdf1b091eb461a44f4274d29dba354abef8d1c68ec70b4ab6.
CSA2 and backing helper linked in IRAM. Bounded30s real-source test completed,
assertFalse, owned shutdown confirmed, queues drained, worker drops0/pending0.
2843valid/159lost SDUs (5.30%), codec errors0. This uses TWO audio opportunities;
do not compare as an equivalent three-copy test or count slot2 control as audio.
Independent nRF278CRC-valid fixture frames, STOP receipt1. Source stopped and
serial ports closed.

CONFIRMED: on-air BIG_CHANNEL_MAP_IND received and validated, with repeated
copies before instant. See maps JSON for all copies/procedures. Source changes
map during the same BIG; C3 still uses acquisition map. LIKELY: stale map causes
part of recurring loss. UNKNOWN: residual loss after exact-instant application.
No crashes/asserts observed. Next: fixed mailbox for task-decoded map to callback
owner, exact-instant application before channel planning, missed-instant stop.
Evidence: notes/evidence/20261004_big_control_probe_*.

# Live BIG channel-map update investigation — 2026-10-04

## Environment and evidence

IDF fff9895c82d744c7237be8847347bdd1b07c6643, C3 revision0.4,
controller51d9dfd. Installed image SHA256
1efa7a0a148f6ff784e89b90c6a7d457d825a57943969b03baa366c80408df52.
Three native slots,994us spacing,780us occupancy/750us deadline,
experimental12us trim,30s receive runs, completion trace enabled.
Source unique155-byte LC3 frames,48kHz/10ms,150s systemd bound.
Task-only BIGInfo map/payload-count logging added. No new hardware writes.

Local evidence: evidence/20261004_map_early_live.log,
evidence/20261004_map_late_live.log and corresponding *_analysis.json.
Source retained intentionally between captures; C3 reset and reacquired.
Late capture successfully stopped source. Subsequent SSH recovered and showed
no isotest process; task source service inactive. Serial closed.

## Confirmed observations

| Acquisition | BIGInfo payload counters | Map bytes | First accepted header/CSSN | Valid/lost |
|---|---|---|---|---|
| Early |251,259|e7ffffff1f|0x0c /3|2636/365|
| Late |9001,9008|ffffffff1f|0x10 /4|2811/190|

Both use AA54acb8ef/CRCbfeb01, same continuously active source BIG.
Early map excludes channels3/4; late map includes all37. CSTF=0 in the
sampled data headers. CONFIRMED map change. LIKELY CSSN transition corresponds
to its control procedure. No control PDU or exact instant captured: UNKNOWN.
Receiver freezes acquisition map; this is a confirmed missing implementation,
not proof that map mismatch explains all loss. Fresh late map still loses6.33%.

Early join:349losses without exposed descriptor,15with raw error,1copied-before-
loss(counter389,masks5,error0). This occurs early, not at shutdown. Late join:
185without exposed descriptor,5raw-error,0copied-before-loss; all190 counters
match burst trace. Early burst256records overflow62, so not exhaustive. Early
join complete3005/no_sdu5; late3001/no_sdu0. No codec errors or assertions.
No exposed descriptor does not establish RF absence. Timing/phase differ
between acquisitions, so loss-rate comparison is not a controlled causal test.

## Public wire parser

Added c3_big_control.c/include/c3_big_control.h. Parses unencrypted opcode0,
exact8-byte payload: opcode1, ChM5, Instant2 little-endian. Rejects reserved
map bits, fewer than two channels, unsupported opcode, malformed lengths and
modular instant distance>=32767. Allows late retransmission with <6events
remaining; transmitter six-event rule is not a receiver acceptance rule.
Transactional output; no heap, callbacks, controller access or runtime routing.

Source: Bluetooth Core6.1 Vol6PartB2.6.3.1/Figure2.84 and5.5.2/5.6.1:
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/link-layer-specification.html
Figures inspected directly. Host tests cover truncation, invalid maps,
unsupported opcode, wrap, current/past instant and32766/32767boundary.

Host tests PASS with AddressSanitizer/UndefinedBehaviorSanitizer using Xcode
clang and explicit MacOSX26.5 SDK. Initial default SDK/linker incompatibility
resolved without source changes. IDF full target build PASS via existing build
helper (initial environment-free CMake regeneration failed). Parser object
compiled; unused parser is link-discarded, so firmware SHA remains identical
to installed image. No pointless reflash or runtime-parser claim.

## Next experiment

Recover exact control offset, AA/CRC/channel derivation and ownership for a
control job from public specification plus H4 call sites. Current three-slot
pool cannot simply accept a fourth job. Receive and trace control PDUs before
applying pending maps at their instant, before any corresponding jobs are
preprogrammed. Do not mutate map from an unrelated later BIGInfo snapshot;
it lacks the precise activation instant. Then repeat bounded live source run.
Remaining early copied-before-loss requires task latency investigation too.
No claim that stable playback or BIG control reception is implemented.

## Control planner and pending state implemented

Core6.1 PartB4.4.6.4/7 spacing relations determine arrangement: sequential
uses Num_BIS*BIS_Spacing; interleaved uses NSE*Sub_Interval. Invalid relations
and offsets at/after next anchor rejected; receive occupancy still needs an
adapter check. BIS0 AA diversifier0x02a40000 and CRC lowoctet0 reuse qualified
public helper. Control uses CSA2 event channel (PartB4.5.8.3.1/2), not another
BIS subevent PRN step. No private H4 structure or numeric offsets imported.

Fixed pending state stores one validated update and CSSN. Duplicates preserve
it, differing pending updates conflict, map applies only at exact instant before
programming corresponding jobs. If caller misses instant, reports MISSED and
retains pending state/oldmap for explicit fail-closed handling; it does not
silently change a preprogrammed event. Single-owner API, no thread-safety claim.
Not yet integrated into real controller callbacks or live map.

Host ASan/UBSan tests PASS: sequential/interleaved/invalid timing, modulo clock
wrap, AA/CRC, malformed/wrap/boundary instants, late retransmission, duplicate,
conflict, activation and skipped-instant behavior. Full C3 build PASS; flashed
SHA3f4664001da62abe3dd38f9424c1baa1f449e4c0c860feef9639567111186511.
Task-only log calls planner at acquisition. Live log
`evidence/20261004_big_control_plan_live.log` reports offset2982us,
bis_spacing2982us, controlAAc7713279/CRC766800, channels34 and8 for distinct
sampled counters. These are calculations, not an independent RF capture.

30s target:2781valid/220lost/3001(7.33%),codecerrors0,9003native retirements,
retire_bad0, ownershipblocked0, completiondrops0. Counter join complete3001,
no_sdu0/conflict0/outside0; all220loss counters match burst trace:
200no exposeddescriptor/20rawerror/0copiedloss. Periodic diagnostic ring dropped39
(explicit acquisition trace limitation), while completion evidence is intact.
Source stop returned0, no assert, serial closed. No reliability improvement claim.

### Adapter path reviewed

Current c3_radio_jobs capacity3 and c3_radio_group ordered3-slot masks cannot
accept a fourth job by changing just one constant. Activities1/2/3 have qualified
backing; activity0 remains the root. Native third-backing clone uses the same
qualified AA/CRC halfwords12/14/16/18 as first/second (see c3_rx_param_probe.c).
A reversible first/middle/control diagnostic could reuse activity3, preserving
its native ownership and metadata slot identity, while moving scheduled time,
channel and AA/CRC to the control plan. It must route slot3 payload separately,
exclude it from audio timestamp tracking and label completion evidence as a
control probe, not three-copy recovery. No such hardware change made yet.
Three audio copies plus control remain the production target. H4 existing
reconstruction provides per-job preparation inspiration but no recovered BIG
control ABI used here; unsupported decompiler inference remains UNKNOWN.
