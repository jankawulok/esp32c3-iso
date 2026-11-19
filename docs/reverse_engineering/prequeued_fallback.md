# Prequeued BIS fallback alongside ACL

2026-10-22; ESP32-C3v0.4, pinned IDF6.1/controller51d9dfd. This is a bounded
component experiment, not a global native scheduler replacement or an official
ISO backend change.

## Problem and evidence

The owner-driven stream requires2500us planning lead. This source's first and
third copies are2396us apart. Waiting for the1100us missed-RX deadline and then
asking a task to insert another native event cannot recover that same frame.
[Earlier admission traces](../validation.md) also identify periodic omissions
around protected300ms ACL appointments. These are separate constraints: solving
the handoff alone does not eliminate the ACL admission holes.

## Implemented bounded sequence

The controller task computes both opportunities from the same BIS plan and
payload counter. It admits both before the same observed ACL anchor, keeping
existing freshness, setup/tail guards and native publication lead checks.
Two raw132-byte arbiter nodes are inserted before the first requested start.
The native arbiter/programmer/hardware remain in use.

| Stage | Deliberate-loss case | First-copy success case |
| --- | --- | --- |
| Preparation | Configure first-copy radio parameters; prepare a checked channel-word transition for copy3 | Same |
| First window | Open RX, drain and deliberately discard its valid payload; wait for1100us deadline | Open RX, retain valid payload and request normal early end |
| Native completion | Require exact programmer pop, cleared stop bit, absent active object and empty queue | Same |
| Completion handoff | Disarm private alarm, apply precomputed channel transition and reset only component per-event scratch | Disarm alarm, retain immutable first payload/receipt, mark tail as no-radio |
| Third appointment | Its already queued native start callback programs RX and arms the same timer | Its callback removes its own reservation without touching the programmer queue |
| Owner task | Deliver one final packet, verify both nodes retired, restore backing and release lease | Same, using the first packet |

The loss handoff has no owner-task round trip, new arbiter insertion, channel
calculation or allocation. Channel retarget is a checked16-bit staged-record
write using the same channel field/mask as the existing controller delegate.
The expected staging image is updated with it, so task-side restoration still
validates the record. This is not a new RF/PHY register experiment. Because both
copies belong to one BIS, access address and CRC remain the same.

The prepared transition is component-owned data, not a recovered native ABI.
It is single-use, tied to the held staged record and its previous channel word.
It is applied only after exact native retirement; any mismatch latches failure
and retains ownership. `gptimer_set_alarm_action` is explicitly ISR-callable in
the pinned SDK header, and the tested build has GPTimer control functions in IRAM.
There is no logging in the ISR handoff; payload/receipt logging is owner/logger task work.

Skipping the successful tail does not immediately remove its pending node.
It retires through its scheduled native callback without RX, avoiding an
unqualified asynchronous pending-node cancellation path.

## Switches and limits

- `C3_CIS_RE_ACL_STREAM_PAIR_PROBE=ON`: exactly one first/third pair, then cleanup;
  requires the existing controller stream and recovery diagnostic prerequisites.
- `C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST=OFF`: first opportunity has no radio work;
  copy3 is configured before either node is submitted.
- `C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST=ON`: first opportunity really receives;
  tail behavior is selected after confirmed first retirement.
- `C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST=ON`: intentionally discard first RX
  payload to exercise the deadline/fallback path. DefaultOFF; only affects this probe.
- `C3_CIS_RE_ACL_STREAM_PAIR_BIS=1` or `2`: select one BIS. This does not receive
  both channels in one batch.

The first reservation is625HUS for no-radio omission or3000HUS for real RX;
the third is3000HUS. Both still need native3075HUS publication lead. The pair
validator restricts tokens, pending states, matching BIS/payload identity,
copy0/copy2, durations and forward spacing. No generic two-entry model is admitted.

CONFIRMED bounded hardware evidence includes omitted-first/copy3 reception and
real first-window payload-discard/copy3 reception for BIS1 and BIS2, plus
BIS2 first-copy success with a no-radio tail. The received100-byte payload
matches the external nRF source fixture; native queue retirement and ACL lifetime
are checked. See [validation](../validation.md) for per-mode results and hashes.

UNKNOWN: natural interference recovery rate, repeated groups, continuous stereo,
stack/WCET worst cases, arbitrary ACL load and admission after ACL. These tests
do not establish a reduction in the earlier playback dropout percentage.

## Next integration

Carry prepared successor metadata and immutable packet receipts in fixed
per-opportunity storage for both BISes. Preserve each exact queue retirement
before reusing its context. Extend successful-copy suppression and final SDU
deadlines across groups, then measure continuous stereo/ACL loss again. Admission
around ACL still needs its own measured improvement; do not shorten guards based
only on these bounded fallback successes.

## Source map

- [Controller preflight and pair admission](../../components/c3_cis_re/c3_acl_controller_preflight.c)
- [Native node lifetime and no-radio tail](../../components/c3_cis_re/c3_acl_controller_noop.c)
- [RX, intentional loss and exact-retirement handoff](../../components/c3_cis_re/c3_acl_controller_rx.c)
- [Checked staged channel transition](../../components/c3_cis_re/c3_coex_probe.c)
- [Pair policy validation](../../components/c3_cis_re/c3_acl_protection.c)
- [Capture checker](../../tools/check_controller_pair_capture.py)


## 2026-10-22 repeated groups and ACL clearance investigation

Repeated groups are experimental/default OFF (`ACL_STREAM_PAIR_REPEAT`). Both
nodes must retire and be absent from native ownership before reuse. Successful
first-copy RX suppresses tail RF; remaining-copy single jobs are allowed. A late
request may be retried only if no native insertion was called, neither node has
native references, and the owned programmer publication is absent. Partial
submission/faults still retain ownership.

CONFIRMED bounded baseline at5000HUS selection lead:3599selected jobs,
337pairs/3262singles; all3936native nodes retired; right PLC350/2001 (~17.5%).
This passed ownership/drain checks, failed the normal audio quality gate.
At3500HUS with never-published expiry handling:3281jobs,640pairs/2641singles,
639first-copy suppressions and1fallback recovery;3921starts=retirements,
75never-published expiries; good1933/1342, selected misses0/6. This is still
unsatisfactory stereo admission, not a packet-loss or dropout fix.

The current deadline still requires BOTH own programmer head and own active
arbiter object. A future ACL may become arbiter-active before its RF anchor.
The historical smaller-guard failure is consistent with refused BIS stop but
not proof of that exact chain. New sticky ISR records capture the first refused
stop's head ownership, arbiter pointer, expected object and packed queue positions;
task logging only. No global-stop ownership checks are relaxed.

A separate experimental `C3_CIS_RE_ACL_STREAM_SETUP_HUS` accepts2500(default)
or2000 (1ms, repeated-pair diagnostic only). It changes leading ACL admission
clearance, not native ACL duration, trailing2500HUS guard or3075HUS publication
lead. Historical single-probe reduced-guard switches remain rejected. Host
ASan/UBSan test verifies a pair in the additional250us strip is newly admitted
and a crossing pair is still rejected. Hardware qualification recorded below.

H4 archive rechecked with objdump: SHA256
`1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6`,57.o
`r_sym_ble_VliZtGKQHLuJN6iEJcxJ`+1c4..1f0 reads600c107c/600c1080 low20bits
and compares reconstructed40800000-based pointers to source record. Matching
path+232..26a copies92bytes into parity scratch and submits it; an already-used
scratch path returns-2. CONFIRMED distinct reference/lifetime handling; exact
hardware-current semantics and H4 abort ownership remain UNKNOWN. No H4 register
addresses or92byte layouts are applied to C3. Outputs in/tmp/c3-h4-guard-recheck,
not committed. No new vendor ABI declarations.


### Mixed-policy attempts (NOT an effective1ms clearance test)

Image6083e7d2033f5455db0a6d1cd2747ef810b1bc8b5666edcda2ec86d76abafb3c,
same pinned C3rev0.4/controller/IDF. At~23.06s uptime two accepted nodes became
state5;3011starts/3009retirements,2030completed deliveries,good1518/511,
selected misses1/0. Refused-deadline-stop counter0; no observed baseband assertion
or reset. Output stopped cleanly1583PCM frames,PLC65/1072,drops/errors0; native
ownership retained, so this is a FAILED lifecycle gate. Leading1ms is not
qualified. User heard fewer dropouts before the stop; this subjective observation
is retained but does not supersede stereo/ownership counters. No further margin
reduction. Old receipts did not distinguish cancel callbacks from start/retirement
failures. Next image records callback kind3 for cancellation and prints raw start/
queue/removal receipts after fault, using fixed existing records and task logs.
Host receiver gate and focused admission ASan/UBSan test passed; neither tests RF.
Build required a new canonical/private/tmp build directory after/tmp aliasing
caused duplicate picolibc specs in the old generated build; no SDK source changed.


### Correction: final-admission mismatch and500us test

Source audit found the first2000HUS setup experiment changed preflight but NOT
`c3_acl_controller_noop_try`'s final admission check (still2500HUS). Thus BOTH
reported1ms attempts used mixed policies, with native submissions still limited
by1.25ms clearance. Their sound changes/fault cannot be attributed to an effective
1ms native clearance. The second mixed-policy image
51b040dcbf826f7ae2a546ec3e18d70547016ae76fef83cf0973ea9f5fe28adb
completed20seconds:3998native starts=retirements,2262deliveries,good1927/334,
selected misses1/0,pairs1736/singles526,4fallback recoveries,stop_refused0.
PCM2000frames/PLC74/1666/output_drop1: failed audio quality despite clean native
retirement. User heard worse audio with roughly3dropouts/second. No reliable
improvement claimed.

Corrected final stream admission to use the SAME setup/tail constants as both
preflight attempts. User explicitly requested500us on each side. Separate stream
setup/tail settings now accept1000/2000/2500HUS with defaults2500; reduced values
require repeated-pair diagnostic. No native ACL duration, publication lead,
programmer stop or ownership rule changed. Host sanitizer boundary test proves a
pair in the newly opened strip is admitted while a crossing pair is rejected.

IMPORTANT scope: `before_anchor` uses the beginning of the protected block as
its cutoff; its end/trailing margin does not independently gate admission in
this path. Empty native queue/active/secondary checks remain. Setting both guards
to1000HUS therefore qualifies leading-clearance behavior only; it does NOT prove
500us actual hardware clearance after ACL. No previous ACL completion timestamp
is extrapolated or invented. Hardware results follow below.
