# ACL duration and remaining BIS candidates — 2026-10-20

## Scope

Default-off single-ACL/BIS diagnostic only. Chip/controller/ROM/archive pins are
unchanged from [ownership investigation](acl_bis_ownership_investigation.md).
No new native ABI or structure is defined. Guards remain1.25ms,receive reservation
1.5ms,deadline1ms. Global-stop and verified-retirement rules remain unchanged.
Normal stereo and official ISO API coverage are unchanged.

## Read-only admission and ACL observations

The fixed geometry helper now reports component reason bits INVALID,LEADING and
TRAILING;its boolean admission result is unchanged. The diagnostic counts these
per candidate CHECK,not unique ISO event. Repeated retries can count a candidate
more than once;multiple reasons can apply. Publication-lead failures are counted
separately. Fully rejected POLLS and unattempted event-counter gaps are distinct.

Existing native start wrappers snapshot environment+4/+8/+16,previously evidenced
as scheduled coarse/fine and duration. Matching EOF-shaped callbacks(raw status0
or1) are paired by raw context and scheduled coarse value. The clock at native
handler return gives an upper bound on radio completion including interrupt and
handler delay. It is NOT a programmer-retirement or quiescence receipt.

The prepared observer binds the newly published queue slot to the expected
callback/context/coarse,reads the native mapped record,and checks hardware
coarse/fine against the captured anchor. It reads short-duration halfword+10
and converts microseconds to HUS. Long-format or unavailable records are marked
unavailable;no fabricated decode. Dataflow and offsets are documented in
[scheduler layouts](scheduler_layout.md). No mapper call is added to an ISR:
only the existing task-cached,range-checked base is used. All callback observers
are IRAM,allocation-free and log-free. Rollups are logged after radio shutdown.

## Observed duration is not a strict completion bound

**CONFIRMED bounded observations:**

- Initial20s capture:667 matching EOF samples,no unmatched or status1 callbacks.
  Pre-start duration3126..3404HUS,handler-return span475..5132HUS,per-event
  duration-minus-span -1998..2654HUS. Admission3010polls,1677fully rejected;
  invalid/leading/trailing/lead check counts0/3656/1375/0. Selected1333,valid1332,
  one packet miss+666unattempted events=667PLC. No decode errors/drops/stale;
  clean resources and connected ACL. This initial image did not verify ET anchor.
- Added prepared/programmed-duration observation:667matching records,unavailable0,
  prepared duration changes0. Nominal and programmed ranges3128..5204HUS;both
  slack ranges -1162..3208HUS. All2001 selected frames received. Mac29 GATT reads
  during28s,connected. This range agreement is not an event-by-event equality
  counter,and the final observer adds explicit hardware-anchor checking.

**UNKNOWN:** physical RF overrun versus interrupt/handler delay. Do not label the
negative slack as physical packet airtime or reclaim a uniform amount of nominal
reservation. A future earlier-gap policy requires an identity-bound native queue
retirement receipt and fresh admission evidence. No such policy was enabled.

## Planner issue and fix

**CONFIRMED source:** `c3_bis_plan_advance` advances until the FIRST subevent meets
its lead. If that first copy is too close,it advances the event counter even
when a later copy could still meet lead. This function remains unchanged in
behavior for existing callers.

New task-only `c3_bis_plan_advance_remaining` advances using the LAST subevent as
the limit,then recalculates channels and exact39-bit payload count for that event.
It rejects a stale previous-attempt reference and advances past an already
attempted event,including counter wrap. Output remains unchanged on failure.
The diagnostic filters EACH candidate by the original packet lead and receive
anchor lead plus the same ACL geometry. Thus a past or too-close earlier copy
cannot be programmed just because the event was retained. This selects one
opportunity per event;it does not retry a CRC-failed first copy in that event.

`remaining_event_selected` counts selected events older than the old first-only
planner would retain. It is coverage,not an automatic claim of reduced loss.
Normal20s initial recheck:2001selected,1996received,5PLC,resources clean,Mac132
reads and connected. Coverage0:it does not qualify the new branch on hardware.

Host tests cover a late-copy opportunity,old/new counter difference,prior-attempt
exclusion,stale reference rejection,clock/39-bit wrap,single-copy equivalence and
invalid subevent spacing. Existing first-anchor tests remain. UBSan and the
integrated host gate pass.

## Controlled late-planning test and logging

Default-OFF `C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE` requires the single-ACL/BIS
diagnostic. Before publishing an activity,it waits once in the task until the
first-copy lead is below the threshold while a later copy should remain viable.
It initially checks that the last copy fits the unchanged calendar,and refreshes
all snapshots after waiting. A bounded20iteration wait cannot spin indefinitely.
It does not delay controller callbacks or change RF timing/stop authority.

The first fixture logged immediately before replanning and obtained coverage0.
That log could consume the short planning window,so it was removed. Progress
logging was also moved out of the planning task into a fixed8-entry SPSC ring,
with the existing probe logger task as its sole consumer. A full ring drops a
record rather than blocking. Pause metadata and summary logs are emitted only
after the bounded radio run. This removes UART blocking from ongoing planning;
it does not prove historical loss was caused by logging.


## Controlled branch result

Final image `d8f491296e66a0b7bafb2940a81267b8232123da6b591fd3d4426d74159859f7`:
20s,2001selected,1994valid,7packet misses/PLC,no unattempted gaps. One-shot task
pause left first/last leads2593/7385HUS(1.2965/3.6925ms). Two earlier candidates
failed the unchanged per-copy lead;exactly1 event was selected that the old
first-only planner would skip. Received copies1/2/3=1993/0/1,misses7/0/0;the
unique later opportunity was the received third copy. It was not a retry after a
failed first transmission:the first copy was not attempted. No duplicates or
stale decoder input;clean radio/worker/backing/lease. Mac138 reads of255bytes/28s,
connected. Decoder errors/drops/stale0,I2S drops/errors0,underrun counter2.
Progress ring dropped0;owner free stack1768bytes,decoder worker2636bytes.

Budget667 matching samples,one unmatched callback(consistent with startup),raw status1=0.
Hardware anchors matched in all667 qualified records;unavailable0,preparation
changes0. Nominal/programmed range3126..3764HUS,handler-return span474..5131HUS,
slack-1997..2655HUS. Hence EOF notification/handler return can occur about999us
past the programmed duration even when queue/anchor binding succeeds. This does
not identify how much is RF execution versus interrupt/handler latency. It rules
out blindly treating the nominal duration as a hard completion receipt.

No broad loss-rate improvement is claimed:source/ACL phase differs among runs,
and this branch was deliberately exercised once. Long-run unattempted-event
behavior and actual ACL retirement admission still require work. New selection
is confined to the experimental backend;normal stereo continues using the old
first-anchor planner and official API capability is unchanged.

Builds and integrated host gatePASS,planner UBSanPASS. The first observer build
needed declaration ordering/IRAM attribute corrections,and a later build caught
misleading indentation;these were compile failures only,never flashed. The
initial forced fixture had coverage0 due time-path logging;only the final fixture
provides the positive later-copy result. No assert,WDT or native radio fault was
observed in these runs.

## Evidence outside Git

| Capture | Image SHA256 | Serial SHA256 | Central SHA256 |
|---|---|---|---|
| Initial budget |619fca46ff4caf82fc357810d42e6a6c40049aabd8ea1befd4faeb5d5165cf85|3830019b4b33b85751ce9bbfa8e3e6403836e234e94692d84aa0ea42487f717e|8f1b8d7ea633df139d718362efdd1c49372cc2303cc7676cef9d61b673fb8847|
| Prepared budget |62dfc4aedc194182ccf98399a1bec1d3b759d6bc218780ee74c6bc92e6093671|134b4334881f07478e9f469eb3681d4aa5a437cf6263e2a188f0dfa804f57de6|16f03400eeac8ba8caaac3773d086b5cd5d9f8729b1ceb3e2a7e0c871899caf5|
| Normal new planner |04dc8282037bb11746a57f00e45fdc92ba81d63779f40b05d9a600954367f08e|00d74a1e90a126185cb1ecbcd85fd177c67ddd641de9d0704e43056ae93a24a0|4d167b898abc133d8fac2de42a81ee55e9477941094302e6a3c72c858b191ebf|
| Final controlled case |d8f491296e66a0b7bafb2940a81267b8232123da6b591fd3d4426d74159859f7|3ccf4d7f909fbbdc507f7d3cc9bf38a8bf67c1587cf277cf89126919380531de|f89c0a68bad644fa74fea676a4d2e759be815168c2f09b8c032268312cc8f52f|


## Final state

Normal and diagnostic builds pass;the one-shot late-planning fixture isOFF in
both build caches. The saved normal stereo image
`13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211` was restored.
A short post-restore observation reached cumulative11610valid/BIS,loss0/0,
decode_errors0,scheduler fault0,I2S drops/errors0,underrun counter2. Serial closed.
This was not a new full-duration regression capture.

Next:bind actual ACL queue retirement to its scheduled anchor,and characterize
unique rejected events before changing admission. The nominal/programmed duration
cannot by itself authorize earlier reuse. Qualify the remaining-copy planner
across longer natural phase drift;the deliberately covered case establishes
one functional path,not production continuous stereo+ACL support.

## 2026-10-20 — Identity-bound ACL queue retirement

Added a read-only observer around the existing native programmer-end wrapper.
Before dispatch it requires the previously qualified ACL program slot, anchor,
callback and public-handle context. After native dispatch it requires exactly
one matching paired EOF observation, the old slot invalidated, consumer advanced
modulo16, unchanged producer and count decremented exactly once. A component-
format helper checks the queue geometry, including full/wrapped queues; it is
not a native ABI definition. No observer result changes admission, guard times,
radio writes or stop permissions.

Short20s hardware run:2001 selected,1996valid,5packet misses/PLC,zero unscheduled.
Selected received copies1331/665/0. Mac145255-byte GATT reads in28s,remained
connected. All667 qualified retirement transitions matched,changed0,no_EOF0;
EOF-handler-to-retirement observation21..24HUS=10.5..12us.668 paired EOFs included
one program-unavailable case;the stricter receipt correctly excludes it.
Decoder errors/drops/stale0,radio/backing/lease/worker clean. No controller
assert/WDT observed. This qualifies observation,not permission to reclaim native
ACL airtime early or production stereo coexistence.

Imageacdaaaedd1c0250087a80e5c3d963e1612e099b8d38f06eda1b435a6f10cba14.
Serial08e766f11a619e02317f1cc70bd863cab3df7c2e7920af3aa7923c5d250a1826.
Centraled36ce752a6dfda3431ce0482a37ad16cdccfcbee1b5fe50885eda104453dd5c.
Full host gate and focused retirement-helper UBSanPASS;normal and diagnostic
firmware buildsPASS. Live capture files remain outside Git under
`/tmp/c3-retirement-*`.


### Longer natural-phase qualification

Two-minute run, fixed guards and late-planning fixture OFF: 11,180 selected
opportunities, 11,131 valid, 49 selected packet misses, 820 unattempted events;
12,000 output frames including 869 PLC (7.2417%). Selected packet miss rate
49/11,180 = 0.4383%. The bad initial phase gave way to nearly loss-free reception;
this is not a constant RF loss rate. The later-event planner branch had coverage
0 in this natural run, so it adds no further positive qualification of that
branch beyond the prior deliberate fixture.

3,999 qualified ACL retirement transitions matched; changed=0, no_EOF=0.
EOF-to-retirement observation remained 21..24 HUS. 4,000 paired EOF observations
included one unavailable program; qualified anchors all matched. Programmed
range 3,126..3,854 HUS; handler-return span 475..5,914 HUS; minimum slack -2,780
HUS. That further rules out using nominal duration alone as completion.
Mac remained connected through 679 GATT reads in 130 seconds. Decoder errors,
drops and stale frames were zero; radio/backing/lease/worker cleanup clean.
I2S drops/errors zero, underrun counter 2; planner progress drops zero. Separate
sync-probe diagnostic counters ended dropped=0/106 and snapshot_dropped=6;
those diagnostic streams are incomplete, not packet-loss counters. The new
retirement observer uses bounded aggregate counters and does not rely on them.
No assert/WDT/FSMERR observed.

Image: f2f346940590a6e6ea9b22b77cea260b80bee108e5c2b40e37233ad821d574b0.
Serial: 0c5ad13b3a1fb4ad10af032ad9f37022d5eda35a778081a82785695a073a5077.
Central: 1bc6047c3f4aa3ffc891e12787032f5e65e0de618ac265f7db5d842ed5a4e163.
Diagnostic build returned to 20-second default. Next: read-only shadow
admission using identity-bound completed ACL anchors, retaining next-ACL
clearance and all radio ownership checks. No shorter guard was enabled.


Saved normal stereo image `13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211`
restored after the diagnostic. Short observation: cumulative 2,799 valid frames
per BIS, lost0/0, decode_errors0, scheduler fault0, I2S drops/errors0, underrun
counter1. PCM peak was zero in this capture (source silence); no audible-quality
claim. Serial closed. Build-acl duration returned to20s,late fixtureOFF.


## 2026-10-20 — Completed-ACL admission shadow

Added a task-side hypothetical admission comparison. The ISR observer publishes
anchor/fine, actual retirement time and ACL environment only after the verified
queue transition; the next native ACL start invalidates it. C3 task readers copy
under interrupt masking. Exact current-or-next scheduled anchor alignment is
required, with offsets confined to one ACL interval. The hypothetical test keeps
1.25ms after actual retirement, the existing 1.5ms BIS reservation and 1.25ms
before the next ACL anchor. Original publication lead remains required.

Only candidates rejected solely by the existing leading boundary are compared.
Counters distinguish repeated candidate checks, fully-rejected polls with a
hypothetical fit and distinct candidate payload events. A candidate event may
later receive under the original policy: this is not a count of recovered or
necessarily lost frames. No counter changes selection, guard, stop or ownership
policy. Geometry boundary/stale-interval host cases added.


### Shadow comparison live results

First20s:1,319valid,683PLC (667unattempted +16selected misses),152GATT reads,
ACL connected.667retirement matches,changed0,no_EOF0. Hypothetical candidates0.
Image d7859d095ab2f5fc6f285e936752e8325a2c3db979614228cc4683d40afdc92f;
serial3aaed6da7a2239f15d459ee14332363f9e558212275b3eb90048afbe36be54c7;
central68ea0b8d88b8da4765bd10e54e5bbae8bf0c6b820aa1c04f8c9ccf3321233bfd.

Second20s adds filter counters:1,888valid,114PLC (96unattempted +18selected
misses),150GATT reads,ACL connected.667retirement matches,changed0,no_EOF0,
21..24HUS EOF-to-retirement. Hypothetical candidate_checks1,rejected_polls1,
distinct_candidate_events1. Filter chain leading2045,lead_ok2019,receipt2010,
identity2010,exact anchor aligned221. The other1789 identity-matched comparisons
failed exact current-or-next anchor alignment. Their displacement was not yet
recorded; do not assume it is tiny drift or relax the equality test. The single
hypothetical candidate was NOT scheduled using this policy and was not proven
received. Different phase explains different run-level loss;no improvement is
attributed to the observer.

Both runs:radio/backing/lease/worker cleanup clean,decoder errors/drops/stale0,
no observed assert/WDT. Host gate,normal and diagnostic buildsPASS.
Second image14438a2c6db78c492d98e918e69cca151f24c2bbbd98500c273e710f0b92403b;
seriale759811688f97e1c4b7e3d29a9204a576ebbde923a56dc6609b847fe20370db8;
centralb87e3ab2bf8d7486a55a013624b62fb1be343d1ac5e02ae176f72dd50ec60bcf.

Next:measure exact anchor displacement/history before attempting any
receipt-based admission change. Fixed guards,lead and native ownership remain.


Normal saved stereo image13609d10e41cf042b0449db9992c94670527d66a5ec6be818b58d621ee90b211
restored. Short capture reached1,398valid/BIS,lost0/0,decode_errors0,radiofault0,
I2Sdrops/errors0,underrun counter1. Serial closed. Diagnostic remains20s and
late fixtureOFF. No continuous stereo+ACL capability enabled.
