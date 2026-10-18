# ACL and independent no-radio scheduler callbacks

## Scope and pins — 2026-10-18

ESP-IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`,
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Hardware C3v0.4, Mac CoreBluetooth central. No nRF/Debian/broadcast source used.
This exercises independent arbiter objects and read-only programmer observation.
It does NOT program a BIS radio entry, copy H4 structures or qualify shared
baseband preparation. Native ACL parameters/ownership remain controller-managed.

## Implementation

`CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE` requires scheduler pair/noop tests and
CMake `C3_CIS_RE_ACL_IDENTITY_PROBE=ON`. The latter advertises without launching
the BIS owner. Two existing static132-byte native arbiter fixtures are prepared
before insertion; there are24 attempts, with1628us pair spacing and312.5us
reservation per object. No packet references, activity descriptors or RF fields
are programmed. New observer reads only the qualified programmer head layout.

The start callback copies its own requested/actual time and queue head fields,
then invokes the existing qualified mode1 removal for ITS OWN object and appends
a compact static-ring record. Expected ACL callback/ID are bound from a coherent
task-side ACL capture before insertion. A valid matching callback AND context
identify an ACL head independently of the active arbiter pointer. Queue presence
is not an RF-active bit. Logging and snapshot mapping stay in normal tasks.

The old noop test no longer requires enabling ACL trace wrappers: it already
uses its own evidenced native shims. ACL_TRACE and remove/program trace hooks
were OFF in both successful runs. This avoids adding unrelated instrumentation.
Any deferred callback, nonzero release result, drop or missing receipt stops the
experiment and retains backing. Placement retries are bounded96; no projection
of future ACL anchors from a stale snapshot is used. Existing ACL/BIS admission,
RF and retirement guards are unchanged. No new public ISO API is exposed.

## Initial conflict and correction

Initial image `d5974dbdb22d4e6b0a89480e499dcba80481e9eac1f3042a78d8a84ad38bcb1a`
placed pairs25ms after a task clock sample, without ACL-phase placement.
Both insertions returned0, but slot1 received a deferred/canceled callback;
slot0 started and released0. Test stopped, retained objects, ACL stayed up.
This is legitimate scheduler arbitration, not evidence of hardware failure.
The original diagnostic error wording said callback missing even though a
deferral was recorded; wording now includes all stop conditions.

Corrected placement captures one concrete upcoming ACL anchor/duration and uses:

```text
first = ACL.scheduled_start + ACL.duration + 250us
second = first + 1628us
```

It checks room before the next public negotiated ACL interval and requires at
least5ms publication lead. Short lead retries with a fresh capture. The250us
separation is a scheduler-only fixture, NOT a measured safe RF retune allowance.
The native start callback runs about931us before the requested event, so it can
execute before the preceding ACL reservation ends without scheduling RF overlap.

## Live results

| Run | Image SHA256 | Pairs | Start/release0 | Deferred | Drops | ACL-head witnesses |
|---|---|---:|---:|---:|---:|---:|
| Quiet ACL |59a36f3f4eb590729b53bd917c35f1e61dc0102903717b01471d76970860c8e2|24|48|0|0|0|
| Large GATT reads |8867930c720d0eecffe5380b53511c615c63041ab6acfe954b1b9cfd88ad50f3|24|48|0|0|2|

Both images built/flashed with esptool hash verification. Each Mac connection
held45seconds and ended intentionally(C3reason531). Loaded run completed372
GATT reads, last value255bytes, using existing LARGE_GATT_READ diagnostic.
No observed assert, panic, watchdog/reset or unexpected disconnect. Callback
lead1862..1863HUS quiet and1861..1863HUS loaded, about930.5..931.5us.
Two loaded witnesses, attempt1/slot0 and22/slot0, report native queue count1,
valid1, callback400010cc and context1, matching the bound ACL frame callback/ID.
Both own-object removal results0; all48 starts completed in that run.

CONFIRMED: independent no-radio scheduler callbacks can dispatch/release while
an ACL entry remains at the native programmer head. Treating the entire931us
callback lead as inherently exclusive RF time is therefore not established.
UNKNOWN: whether the ACL was actually on air at those precise instants, and
whether BIS baseband preparation helpers can safely run there. The test performs
no such helper calls or register writes. This is a narrow positive ownership
observation, not simultaneous ACL/BIS playback qualification.

Full receiver host gate and diff checkPASS. Target buildsPASS with two unused
player-function warnings caused by disabling receiver startup in diagnostic
mode. Scheduler diagnostic stack high-water is not measured; existing probe
sampler/logger minimums1180/984bytes were observed during loaded run. Logs,
Mac scripts and binaries stay outside Git. Serial closed after bounded capture.

## Next experiment

Audit the BIS start helper write set: distinguish per-activity staging from
shared active-radio/MMIO writes. Preserve independent native programmer-head
ownership in the early callback path; do not use arbiter-active as packet owner.
Only then test selected non-radio staging operations with ACL. A queued ACL
witness does not authorize submitting a new radio job or resetting global state.
When a broadcaster is available, qualify actual mixed RF timing, packet loss,
ACL control traffic and cleanup before relaxing idle admission.
