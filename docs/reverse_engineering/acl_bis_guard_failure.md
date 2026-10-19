# Longer ACL/audio run and failed guard reduction

## What changed

The mono diagnostic duration is now configurable with
`C3_CIS_RE_ACL_BIS_AUDIO_SECONDS` (default20, range1..120 seconds). Five-second
worker/PCM progress and final per-copy/missed-channel/gap summaries were added.
The latter summaries were added after the 120-second run; do not attribute
unrecorded per-channel results to that image.

The known nRF two-BIS source and Mac central were unchanged. Only BIS1 was decoded
as mono48k/100-byte/10ms; ACL negotiated30ms/latency0/timeout4s. Same pinned IDF
`fff9895c82d744c7237be8847347bdd1b07c6643`, controller compile `51d9dfd`, archive
hash in README, ESP32-C3rev0.4.

## 120-second run with the 1.25 ms guard

**CONFIRMED bounded link/resource stability, not satisfactory audio quality.**

Image SHA256 `f234d8d6eb4302314dc9b99523519db38d1a264e32a937b35abd7509f3037b39`:

- 9,538 selected opportunities; 9,508 valid packets, 30 selected misses.
- Worker delivered9,508 decoded frames plus2,493PLC frames; zero decoder errors,
  PCM drops or stale frames. From these counters,2,463PLC frames correspond to
  unscheduled event-counter gaps, distinct from the30selected misses.
- Thus this run concealed about20.8% of delivered frames. The earlier clean
  20-second result does not establish a phase-independent loss rate.
- Clock accepted9,508 observations, rejected0; correction-6,942HUS at end.
- Logged encoded backlog rose to21entries and then stayed there in the later
  samples; fixed capacity32. It drained at stop. This does not demonstrate
  unbounded playback-clock drift; its exact latency/jitter contribution remains
  unqualified.
- I2S silence-write count2, errors0; worker minimum free stack2,604bytes.
- Native retirement, backing restoration, timer teardown and lease release all
  passed. Mac completed635GATT reads of255bytes over130seconds, still connected
  at the final read. No observed assert/watchdog/unexpected reset in this run.

**LIKELY:** conservative guard geometry plus relative ACL/BIS phase accounts for
many scheduling skips. The valid/PLC ratio changed as controller clock correction
moved the BIS timing relative to ACL. This does not explain all30selected misses;
there is no per-channel evidence for those misses in this image.

## Failed 250 us guard experiment

A separate60-second diagnostic reduced only the geometric separation guard to
500HUS (250us), retaining the1.5ms reservation,1ms deadline and ownership checks.
Additional task-only statistics were also present. It was stopped after failure;
no further reduced-guard RF runs were attempted.

Image SHA256 `ed4b17a59098090aea3b0af5b6a0ee0386d401f0fd42b38fa4b17595f1ff7155`:

- Last complete radio progress receipt:1,100opportunities/1,100received/0misses.
  This is not a final count or successful completion receipt.
- Stream started at2582ms; failure printed immediately after19963ms, about17.4s
  into the session.
- `DIAG0~1:100007f7,10002000`
- `BB DIAG0~5:040b4e84,c100c812,00000000,f4c512f0,00000000,00000000`
- `FSMERR:00000002`
- `BLE assert rwble.c 513, param 00400020 00000000`
- Followed by interrupt watchdog panic/reset and Mac disconnect.

**CONFIRMED:** the reduced-guard configuration failed. It has been removed from
the implementation; stale build scripts explicitly requesting that setting are
rejected. The remaining geometry is fixed at the previously tested1.25ms guard.
No attempt was made to suppress the assertion or acknowledge unknown error bits.

**UNKNOWN:** exact triggering sequence, whether ACL exceeded the captured budget,
whether programming/state transitions collided, and the actual minimum safe
clearance. One failure does not establish a silicon minimum or prove that a
smaller guard is intrinsically impossible.

## Static attribution of the assertion

These are ordinary objdump/addr2line observations, not REA retained evidence.
REA tools were absent in the active session; the prior registration problem was
not repaired or reinstalled for this analysis. No new native ABI was declared.

The pinned controller's `r_rwble_isr_hack` contains:

1. At section+0x212..0x220: load an optional raw function word at
   `r_ip_funcs_p+1860`; load `a0` from `0x60031060`; branch if the function word
   is zero to section+0x2fa.
2. At+0x2fa..0x314: load the raw platform function word at `r_plf_funcs_p+12`,
   retain `a0`, set`a1=0`, point`a2` at the file string, set`a3=513`, and call.
3. In the failed linked image the fallback is at`4038f4b0..4038f4ca`; the recorded
   stack contains return address`4038f4ca`. Addr2line maps it to this ISR.
4. Additional recorded addresses map to the stock controller interrupt wrapper,
   the component's forwarding trace wrappers, and UART output.

**CONFIRMED:** this matches the controller's unhandled-error fallback and the
reported first/second parameters. **LIKELY:** the watchdog is secondary to the
assert/error-reporting path. The `FSMERR` word's semantics are **UNKNOWN**.
Installing an error callback would not by itself establish that continuing after
this hardware state is safe.

## Recovery and next experiment

Normal stereo player was restored (all ACL diagnosticsOFF), image
`9d9d72e3bf393385188e3ed0d0dde43dc2943a59010ea10c53caef20d8410fb3`.
Short regression:1,399valid/BIS,loss0/0,decode_errors0,scheduler fault0,
I2S drops/errors0,one startup silence write. Serial closed; playback continues.

Before another RF timing reduction: capture actual ACL completion and the owned
BIS programming/deadline/retirement boundaries into a compact fixed ring. Compare
actual hardware quiet time against predicted gaps. This is a timing/ownership
investigation; no mandatory ISO hardware blocker has been demonstrated.

## Follow-up investigation

A later REA-guided pass recovered the retained ACL-active/two-entry-queue snapshot
and identified a likely arbiter/programmer ownership-lifetime mismatch. Added
read-only, build-qualified error telemetry; no further radio experiment.
[Full evidence and limitations](acl_bis_ownership_investigation.md).
