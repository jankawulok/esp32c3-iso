# Experimental source-level BAP sink state

> [!NOTE]
> **Historical bring-up note (Oct 2026)**: This document captures the initial development contract of `c3_bap_sink_state`, `c3_bap_stream_binding`, and `c3_bap_receiver` when ISO API coverage stood at `8/21` and only `esp_ble_audio_bap_stream_cb_register()` existed. For the current component state (**21/21** official ISO APIs, **52** `esp_ble_audio_*` APIs, `32 kHz` LC3 support, reusable `C3_CIS_RE_LE_AUDIO_GATT=ON`, and bounded 30 s 2-BIS hardware results), see [`README.md`](../README.md), [`integration.md`](integration.md), and [`validation.md`](validation.md).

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

The model deliberately changes no running receiver behavior. At that October 2026 checkpoint, public ISO coverage was `8/21` (now `21/21` — see [`README.md`](../README.md)); full opaque SDK BAP sink object compatibility is still not claimed.

## Fixed BAP stream / ISO bridge

`c3_bap_stream_binding.h` adds the next opt-in layer. A zero-initialized,
address-stable `c3_bap_stream_binding_t` supplies up to two fixed ISO channels,
per-channel RX QoS, BAP QoS, codec configuration and19-byte LC3 LTV storage.
It uses real SDK structures and its own first-member callback container; it
reconstructs no vendor-private endpoint/group layout.

After sink selection, `c3_bap_stream_binding_prepare` validates all streams and
the native request before publishing pointers. It temporarily sets each public
stream's `codec_cfg`, `qos` and `iso`; original codec/QoS pointers are saved.
Opaque `ep`/`group` remain unset. Codec LTV reflects the admitted16/24/48kHz
profile,10ms duration, channel location, frame bytes and one frame block per SDU
(including a packed stereo block). BASE metadata/context is not preserved by
this initial codec view and remains future work. QoS records actual SDU/PDU,
BN/NSE/interval/presentation delay; unused broadcast latency/RTN fields stay zero.

The owner must already have a prepared native relay and the selected PA handle
published before `c3_bap_stream_binding_sync`. That method calls official BIG
sync; it neither starts discovery nor terminates PA. After positive local-handoff
completion is recorded in the sink, first validated ISO reception drives the
existing ISO connected callbacks through this bridge:

1. Transition the sink to ACTIVE.
2. Notify stream `connected`.
3. Configure its evidenced HCI/transparent output path.
4. Notify stream `started` only after setup succeeds.
5. Forward stream `recv` with borrowed payload/info unchanged. Sequence numbers,
   timestamps and duplicate rejection remain the native relay's responsibility.

Paths that fail or malformed SDUs latch `binding.error`, request normal receiver
retirement, and suppress further delivery. Normal task/owner checks apply;
callbacks are not an ISR path. Application callbacks must be bounded, must not
mutate/free binding/sink/streams/ops and must not reenter binding methods.

After backend cleanup, each ISO disconnected callback transitions the sink to
STOPPING and notifies stream `disconnected`, then `stopped`, exactly once. This
includes accepted streams cancelled before any data arrived; they get no started
notification. The ordering is supported by the inspected H4 sink callback
(section loads ops+44/disconnected before ops+28/stopped), crosschecked with the
actual SDK stream-ops declaration. The bridge does not emit other BAP callbacks
(configured/QoS/enabled/released/metadata) or implement opaque endpoint queries.

Release requires caller-confirmed cleanup, all accepted channels' disconnect
notifications, no native relay attachment, disconnected channel state and intact
stream pointer ownership. Even pending cancellation cannot release storage while
the relay still holds its channel array. Failed receipts retain everything;
there is no force-release path. Successful release restores original codec/QoS
pointers, clears stream ISO pointers and retires the sink model. Do not separately
retire/reset that model while the binding is live. Snapshot any terminal
`binding.error` before release, which resets reusable binding storage.

This bridge is compiled and host-tested but is not connected to live acquisition
or the player. The next integration step is generation-tagged PA/BASE/BIGInfo
routing and frontend sink creation/selection. Official BAP example compatibility
is still pending, as is live callback/load/stack qualification.

Native task ownership is checked through a dedicated relay-owner query, not by
interpreting a timeout value (the optional fallback silence policy may be zero).
Generations reject mismatched retained contexts; they do not make it safe to
reuse channel memory while an old callback can still run. Confirmed quiescence
and native detach remain mandatory before binding reuse. Callback metadata and
codec/QoS storage must remain retained after any failed release.

### Source-tagged owner events

`c3_bap_sink_dispatch()` admits parsed metadata and PA lifecycle events only
when generation, PA handle, Broadcast_ID and exact advertiser address/type/SID
match the open sink. Metadata dispatch reuses the existing profile/freshness
validation. Invalid events leave the model unchanged. This is a task-side
adapter; it does not introduce another GAP callback or queue consumer.

The producer must capture the generation and source when issuing/queuing work.
For queued metadata it must retain a candidate copy until dispatch; the event's
metadata pointer is borrowed, not an owning queue payload. A real PA-loss event
stops the model even if local handoff was armed. `HANDOFF_RELEASED` is admitted
only after arming and must originate from the successful owned acquisition
release receipt, never from an inferred HCI reason. Duplicate release is rejected.

This adds the event admission boundary, not live acquisition wiring. The
existing discovery handoff refreshes metadata after releasing PA; integration
must reconcile that final snapshot with the binding's selected profile before
starting radio jobs. Official BAP sink functions remain unimplemented.

### Owned acquisition handoff bridge

After source-matched open/offer/select, binding prepare and accepted official BIG
sync, `c3_bap_stream_binding_handoff()` reuses
`c3_bis_acquisition_handoff_run()`. It checks the actual selected PA handle,
arms local handoff, and dispatches release only after the owned acquisition
release succeeds. Optional caller `after_release` (for example queued PA event
drain), `after_refresh`, and ACL-idle callbacks retain their original context.
`before_release` must be NULL: BIG acceptance has already occurred.

The new optional acquisition `after_refresh` gate runs after the final snapshot
is drained/refreshed and before controller preparation/reset. The binding uses
it to call `c3_bap_sink_refresh_released()`. Transport must remain unchanged and
non-older, and every selected BASE configuration must match all semantic fields,
including presentation delay, location and subgroup. Timing offsets, payload
count and channel map may advance. No codec/QoS pointers are rebound during this
step. An incompatible refresh returns failure with the accepted BIG/storage
retained for normal explicit retirement; it cannot start radio jobs.

This callable bridge connects the BAP binding to the existing acquisition
implementation, but the player/discovery frontend does not yet invoke it. The
caller must first establish source identity and publish the PA handle; the bridge
cannot reconstruct that identity from a numeric PA handle. Success still needs
the existing native profile/start pipeline. Official sink creation, source event
marshalling, frontend selection and end-to-end live qualification remain pending.

### Opt-in encoded receiver integration

`examples/iso_receiver` now invokes this path with
`C3_ISO_RECEIVER_BAP_STREAMS=ON`. Its owner-task frontend caches four complete
periodic-capable announcements and matches the PA-established address/type/SID
to obtain Broadcast_ID. Before creating sink state, it checks the acquisition's
current established handle. Missing/evicted identity is a retained startup failure,
not a guessed source. Source identity and generation are captured on sink open
and retained for PA-loss translation; they are not copied from a newer sink at
loss delivery. Native public GAP events still rely on the existing ordered queue
and confirmed detach/quiescence before session reuse.

The generic stream config's optional `acquire` callback lets this frontend reuse
the existing stream's profile preparation, routing, RX loop and retirement.
NULL keeps the normal direct-ISO acquisition path. After discovery selection,
the frontend opens/offers/selects fixed BAP streams, publishes verified BIGInfo,
submits official BIG sync and invokes the owned binding handoff. Clean owner
completion releases the BAP binding only after native disconnect/detach. Failed
receipts keep all storage. A true PA-loss event before confirmed local release
stops the sink and blocks handoff; the local release's later queued loss event
does not stop the pending logical sink again.

This changes the encoded test application's opt-in path only. The audio speaker
is unchanged; this example has no decoder/I2S. Official BAP sink API functions,
full BASS/PACS integration and live RF/stack qualification remain pending.

### Reusable receiver frontend

`c3_bap_receiver.h` now owns the fixed discovery cache, logical sink, stream
binding and public BAP stream storage inside the component. The encoded example
is a thin delegate, so another project can use the same startup path:

- Forward the owner's registered ISO GAP events to `c3_bap_receiver_gap()`.
- Before attaching/discovery, call `c3_bap_receiver_prepare(count, bap_mask, timeout)`.
- Use `c3_bap_receiver_acquire` as `stream_config.acquire`.
- After native disconnect/detach, pass the clean receipt to
  `c3_bap_receiver_complete()`.
- Query per-channel ISO statistics through `c3_bap_receiver_channel(index)` on
  that same owner; receive encoded frames through the existing stream `frames`
  callback. The frontend's internal BAP streams do not expose application ops.

One fixed singleton follows the existing one-controller native backend. All
entry points check the persistent normal owner task, and prepare refuses a still
attached native session, even if source discovery failed before binding streams.
A failed receipt never clears that attachment or recycles stream storage. BIS
masks2/4/6 select BIS1/BIS2/both; count must agree. Timeout uses official10ms units
and controls startup/supervision, not SDU presentation or retransmission deadlines.
The encoded test uses1000 (10seconds) after a1second startup window ended early
in the bounded investigation; shorter supervision needs a separately
qualified cold-start budget. It is not an added ten-second audio buffer.

The earlier live result qualifies the pre-extraction frontend for one bounded
run; the extracted frontend's own hardware receipts are recorded separately in
validation. The player now optionally uses this factory through
`C3_SAMPLE_BAP_FRONTEND=ON`; bounded LC3/I2S teardown and a short continuous
nonzero-PCM check passed with the explicit 50 us early profile. Official opaque
BAP sink entry points remain pending. This factory does not create BASS/PACS
services or coexistence.


## First public BAP stream API, 2026-10-17

With `C3_CIS_RE_BAP_RX_CONTRACT=ON`, the component now defines
`esp_ble_audio_bap_stream_cb_register()` using the pinned official header.
The reusable receiver registers its fixed stream callbacks through this entry
point. Stream and ops storage are borrowed, must outlive reception and must not
be modified concurrently. Register on a normal task before attaching the stream.
Null arguments return INVALID_ARG; ISR/no-task calls and streams with an ISO or
group attachment return INVALID_STATE without changing the callback pointer.
An unattached stream can replace its table before use. These lifetime restrictions
are deliberate C3 subset restrictions, not claims about the stock host lock.

Evidence: the pinned SDK wrapper validates stream/ops, calls the safe host
wrapper and returns ESP_OK. H4 `bap_stream.c.o` section
`.text.bt_bap_stream_cb_register` contains `sw a1,16(a0); ret`. The public
`struct bt_bap_stream` identifies that field as ops; this implementation uses the
public field name and does not encode the H4 offset or link the archive.
No private endpoint/sink/group layout is introduced. Official opaque sink object creation,
sync, stop/delete, and callback registration remain separate work (at that October 2026 commit, ISO coverage stood at `8/21`; see [`README.md`](../README.md) for current `21/21` ISO and `52` `esp_ble_audio_*` coverage).
