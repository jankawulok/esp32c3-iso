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
