# Experimental source-level BAP sink state

The optional `C3_CIS_RE_BAP_RX_CONTRACT=ON` foundation now includes
`c3_bap_sink_state.h`. It uses actual SDK public BAP stream types and our parsed
BASE/BIGInfo/profile types. It is not an implementation of the official BAP sink
API: it does not create a stock sink, dispatch callbacks, start the radio, or
replace PA/controller ownership guards. All functions run serially on one normal
owner task. Failed calls leave model state unchanged.

## State and lifetime

```mermaid
stateDiagram-v2
    [*] --> EMPTY
    EMPTY --> PA: established source / open
    RETIRED --> PA: open with next generation
    PA --> READY: admitted BASE and BIGInfo
    READY --> PENDING: select stable streams
    PENDING --> ACTIVE: confirmed local PA handoff, then connection
    PA --> STOPPING: source loss or stop
    READY --> STOPPING: source loss or stop
    PENDING --> STOPPING: source loss or stop
    ACTIVE --> STOPPING: source loss / BIG end / stop
    STOPPING --> RETIRED: confirmed clean retirement
```

A planned handoff has two steps: arm while PENDING, then acknowledge the positively
identified completion of that local PA termination. Only this completion clears
physical PA ownership while preserving the logical source/selection. A real PA
loss requests STOPPING even when local handoff was armed. The adapter must not
classify events using only an HCI reason: that could hide genuine source loss.
After handoff, a BIG/source-loss event uses the stop transition.

Open records the public advertiser identity, Broadcast_ID, established PA handle
and a nonzero generation. The event producer must capture this generation when
it issues/queues work and preserve it through dispatch. Reusing a PA handle does
not make an old generation valid. Generations never wrap: exhaustion rejects
another open. Do not zero/reinitialize retained state to bypass that guard.

Offer copies parsed BASE/BIGInfo, validates supported profiles and derives
available BIS1/2 bits. The caller must verify advertiser/source provenance before
offering it; a handle alone does not authenticate the source. Updates before
selection must preserve transport identity and not move payload count backward.
No raw AD payload or temporary pointer is retained.

Select converts BAP masks through the existing helper and retains one/two distinct
application stream pointers. Objects must have receive callbacks and no existing
connection/endpoint/ISO/group association. Simultaneous selection uses existing
matched FL/FR48k100 paired admission; a selected single BIS uses ordinary profile
admission. Streams are borrowed and unmodified: no fake opaque endpoint/group is
fabricated, and no official started/recv/stopped callback is emitted by this layer.
This is necessary admission only; the backend still checks capacity/timing/ownership.
The connection transition requires a caller-confirmed connection after validated
reception, not merely successful scheduler submission.

Stop retains source/metadata/streams. Retire requires STOPPING plus the caller's
confirmed radio/ISO/output cleanup receipt after quiescing callbacks. A false
receipt returns failure and retains everything; another open is blocked. A later
true receipt must represent actual completed cleanup, not an override. The model
cannot independently prove a caller's hardware receipt. Successful retirement
clears pointers/metadata while retaining generation history.

## Build boundary

Stock Audio/ISO and the H4 archive remain disabled. The option exports actual SDK
audio common headers and supplies `CONFIG_BT_BAP_BASS_MAX_SUBGROUPS=1` only when
undefined, matching the pinned Kconfig default used by unconditional public
prototypes. This does not register BASS or implement Assistant control. No
undocumented layouts or new official API symbols were introduced.

## Remaining work

- Route actual acquisition BASE/BIGInfo and tagged PA events into this model.
- Build real BAP stream codec/QoS storage and stable ISO channel bindings.
- Connect model transitions to the existing owner/stream/retirement receipts.
- Implement compatible BAP application callbacks and sink API entry points.
- Verify source interruption, timeout, termination and restart ordering in a
  host fixture before an encoded-only live BAP experiment.

The model deliberately changes no running receiver behavior. The public ISO API
still covers8/21 functions; full BAP example compatibility is not claimed.
