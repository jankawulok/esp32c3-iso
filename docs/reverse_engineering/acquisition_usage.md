# Reusing acquisition in another application

Status: acquisition storage, callbacks, scan startup, parsing, drain task and
ownership adapters are component-owned. Full BIS receive-session orchestration
still depends on the baseline application. This guide is an acquisition API
sketch, not a standalone audio receiver example.

## Validated target

ESP32-C3 rev0.4, IDF commit
`fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Reverse-engineered controller interfaces remain version-specific. Do not infer
compatibility from chip name or public-header compatibility. Configuration still
uses the experimental gates in baseline/sdkconfig.bis_control4 and the build
options in tools/build_bis_triple.sh. Clean production configuration and automatic
version guards are pending.

## Storage and startup

```c
#include "c3_bis_acquisition.h"
#include "c3_bis_receiver.h"

static c3_bis_acquisition_t acquisition; /* zero-initialized, address-stable */

/* On app owner task, BEFORE starting NimBLE host/callbacks: */
if (!c3_bis_acquisition_init(&acquisition)) {
    /* Initialization failed: do not start acquisition. */
    return;
}
if (!c3_bis_receiver_select(0x123456, NULL)) {
    return;
}

/* Initialize/synchronize NimBLE and attach native receiver first, as in baseline.
 * Then start from one serialized acquisition owner. No diagnostic observers: */
int rc = c3_bis_acquisition_begin(&acquisition, NULL, NULL, NULL,
                                own_addr_type, false);
if (rc != 0) {
    /* Keep ownership state for investigation; no blind reset/restart. */
    return;
}
```

The fixed resident drain task continues while acquisition is disabled, servicing
reset/pause receipts. No delete API exists. Keep the entire object alive; do not
copy it, clear it, or move it after initialization. Measured static object size on
the validated C3 build:4808 bytes including2048-byte task stack and fixed queues.
Other receiver/controller/decoder pools are additional.

## Owner lifecycle

- `cancel_owned()`: existing stop procedure; false retains state for analysis.
- `release_owned()`: PA/scan release and host receipt before RX handoff.
- `recover_owned()`: lost-PA recovery with caller's ACL-idle and scan-start hooks.
- `rearm_owned()`: post-RX rearm with caller's confirmed ACL-idle snapshot/hook.
- `prepare_rescan()`: only clears the scan-start cache after checking host
  synchronization, inactive scan, released PA activity and false established
  receipt. No controller command. Call within existing confirmed rearm/recovery.
- `disable()`: disables discovery publication; it is NOT cancellation or release.

Receiver owner must serialize cancel/handoff/recovery and exclude new ACL
ownership when using idle snapshots. Existing helpers can wait for receipts;
never invoke from ISR/controller/GAP callbacks. Native callback attachment must
precede resumed discovery so PA events have an observer.

## Optional diagnostics

Pass a fixed observer vector/context and optional metrics tick at first begin.
They are copied/bound on first static task creation and cannot be rebound during
operation. Report/candidate pointers are borrowed until observer return. Keep
callbacks short and do not reenter lifecycle/drain/reset. Acquisition works
without logging observers; the hardware qualification so far uses the baseline's
logging observers, so the NULL-observer deployment still needs a focused device
check when a minimal example is ready.

## Remaining work

Extract whole RX session/radio/decode wiring; create/build a minimal receiver
application; simplify configuration/dependencies; add controller/version guards;
then verify cross-project integration and sustained playback. Native
esp_ble_iso_common_api.h coverage remains the final compatibility goal. Tight
200-byte spacing and decoder optimization are deferred; I2S is outside current
work. Observed packet loss is documented separately in loss_long_test.md.


## Native client session attachment
On the receiver owner task, use `c3_native_receiver_client_attach(&client)` after
cold client initialization and before discovery. After confirmed radio retirement,
use `c3_native_receiver_client_retire(&client, true, reason)`. False clean receipt
or a stored data-path error refuses retirement and retains attachment for analysis.
Do not treat this helper as stopping the radio; radio cleanup remains caller-owned.


## Bounded discovery readiness
`c3_bis_acquisition_begin_ready()` accepts the same fixed observer/context/tick
arguments as begin, plus a host wait budget of0..3000ms. Call on the receiver task
after native client attach. It waits for NimBLE synchronization using FreeRTOS
ticks (unsigned wrap-safe elapsed subtraction), invokes begin, and confirms host
synchronization and active discovery. Invalid arguments/context fail before any
wait. A zero budget checks readiness immediately. Time budget covers host wait,
not scheduler latency or scan-command execution. A failure preserves existing
attachment/acquisition state; this function does not cancel activity or detach.
Do not call from the NimBLE host task that must itself finish synchronization.


## Selected stream snapshot
`c3_bis_acquisition_selected(state, info, plan, candidate)` is a nonblocking
receiver-task operation. It requires established PA sync, copies the existing
controller transport/plan snapshot, optionally gets and refreshes accepted BASE,
then rechecks established state and sync epoch before committing outputs. Passing
NULL candidate admits transport-only diagnostics, not a qualified audio profile.
False leaves outputs unchanged; caller continues its cancellation/recovery loop.
This epoch check prevents committing across an observed reset/reacquire boundary;
it does not lock out future host state changes after return.

`c3_bis_acquisition_wait_progress(state, selected_info, wait_ms)` offers up to
250ms for a subsequent announcement, using task ticks. True means different
transport or advancing payload count was observed, not that it is acceptable.
False includes timeout/invalid state. Neither replaces the selected snapshot nor
releases PA, requests BIG sync, cancels or recovers acquisition. Caller must still
perform the existing post-release transport/BASE revalidation before radio setup.
Zero budget checks once without delay. This operation does not service native
mailboxes; the existing owner loop handles those before/after the bounded wait.


## Blocking owner selection loop
`c3_bis_acquisition_wait_selected()` runs on the serialized receiver owner task.
Before each snapshot attempt it invokes the service callback, which must return
WAITING, CANCELLED or FAILED. The callback services native PA delivery and lost
sync recovery in the baseline. Cancellation exits before selecting a candidate;
caller must then run receipt-based cancellation, not merely mark the session clean.
Other callback results are rejected. Never reenter this wait from its callback.

Zero timeout waits continuously;1..10000ms bounds selection wait in FreeRTOS ticks.
A callback's own bounded blocking operations can extend elapsed wall time. Timeout
is checked after a selection attempt, so a ready snapshot wins that iteration.
No automatic cancellation, radio programming or cleanup is performed on return.
Outputs commit only through selected(); failure/timeout/cancellation leaves them
unchanged unless the application itself changes them in its service callback.
The resident acquisition drain task must remain running separately. Synthetic nRF
fixture does not use this BASE/PA selection loop.
