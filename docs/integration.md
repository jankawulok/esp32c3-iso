# API and integration

## Current Integration Summary (2026-12-01)

- **Official ISO coverage (`esp_ble_iso_common_api.h`)**: **21 of 21 functions** defined and functional at the host/API boundary (BIG sync/source, CIS central/peripheral, data paths, TX/RX sync). Live on-air RF qualification covers the unencrypted, unframed 2M/10 ms BIS receiver profiles (16/24/32/48 kHz; mono, packed 1-BIS stereo, or paired 2-BIS `FL`/`FR`); CIS, BIG broadcaster, and encrypted RF (`bcode`) remain host/API-verified only.
- **Reusable LE Audio GATT (`C3_CIS_RE_LE_AUDIO_GATT=ON`)**: Promotes NimBLE GAP peripheral + SC bonding + `DIS`, `CAS`, `TMAS`, `PACS`, 2-slot `BASS` (with metadata echo), and `VCS` into `components/c3_cis_re`, used by [`examples/auracast_speaker`](../examples/auracast_speaker/README.md).
- **Official LE Audio APIs (`C3_CIS_RE_BAP_RX_CONTRACT=ON`)**: Adds **52 `esp_ble_audio_*` entry points** (14 `esp_ble_audio_bap_base_*`, 6 BAP stream/adv TX, 7 `esp_ble_audio_bap_scan_delegator_*`, 12 `esp_ble_audio_vcp_vol_rend_*`, 10 `esp_ble_audio_pacs_*`, and 3 `esp_ble_audio_tmap_*`) alongside BAP stream binding and sink state.
- **Scheduler status**: Qualified speaker examples use the stock-arbiter BIS overlay (`receiver_defaults.cmake`, `acl_idle` required). The replacement scheduler (`c3_sched_*`, live ACL+GATT takeover verified in `examples/scheduler_baseline`) remains default-OFF.

---

## Frozen route-publication mechanism — 2026-11-16

Implemented a full-image handoff transaction and default-OFF native task pointer
publisher. New-table readback precedes explicit frozen activation (timer-owner
completion and entry binding), resolving the bootstrap ordering dependency.
Every post-store failure retains ownership/storage and stops; no rollback or
producer resume. Logical idle staging does not relax existing INIT/runtime owner
checks. Actual lifecycle/activation providers, reset/wake and hardware qualification
remain open; no player caller or flash. See [implementation and limits](reverse_engineering/scheduler_route_handoff.md).


## Full-table route staging and fail-stop integration — 2026-11-15

Added complete read-only table capture (default OFF), original-address catalog
decode, and full38-route candidate staging/verification preserving595 other
words. Core-only whitelist stays unchanged. Fixed silent ownership-failure
returns in native slice/runtime thunks; they now stop instead of letting
controller callers continue. Focused sanitizers and host gate pass; no flash
or native execution. Pointer takeover, proof providers and hardware qualification
remain open. See [contracts and remaining work](reverse_engineering/scheduler_route_bundle.md).


## All-entry adapter batch — 2026-11-15

Implemented targets for all34 pinned core slots plus four programmer
prerequisites, with explicit bounded profiles and default-OFF native switches.
Full host gate and normal/diagnostic/enabled builds pass; forced retained relink
and selected direct placement audit pass. Native binding/proof providers,
atomic takeover, reset/wake and hardware qualification remain open. Hook860 is
separately gated pending baseline proof; catalog completeness is address coverage
only. No flash or native execution. See [batch evidence and limits](reverse_engineering/scheduler_all_entries.md).


## Insertion/conflict/retry native composition — 2026-11-15

Implemented disabled ROM-profile IP+6b0 insertion and IP+6a0 conflict entries,
refusal-time coarse writeback, publication/head-timer/retry/SW-request service.
Corrected duplicate-cookie preflight and start-callback timer-rearm restriction;
known start/alarm/frame retries now retain existing physical leases. Focused
sanitizers, full host gate and normal/diagnostic/enabled builds pass. Direct code
placement passes;22 indirect sites and full runtime qualification remain open.
No routes installed, native calls/traps executed or firmware flashed.
See [scope, evidence and remaining gates](reverse_engineering/scheduler_insert_entry.md).


## Arbiter removal native composition — 2026-11-15

Implemented disabled IP+6b8 removal thunk, model/publication/confirmed timer
service and separate opt-in task-excluded clock/timer support. Focused sanitizer
fixtures pass, including removal inside the start callback with programmer lease
retained. Full host gate and normal/diagnostic/ISR-enabled/task-enabled builds
pass. Direct placement passes (17 indirect sites remain unqualified).
Native failures trap instead of returning a fabricated0/2. No trap,
native route installation, hardware execution or flash performed.
See [scope, evidence and remaining work](reverse_engineering/scheduler_remove_entry.md).


## Slice native entry/service composition — 2026-11-15

Implemented seven default-OFF native slice wrappers, staged model/publication/
restart service, and separately opt-in saved-MIE task publication support.
Full host gate, focused sanitizers and normal/diagnostic/enabled builds pass.
Selected direct code placement passes;16 indirect sites and aggregate ISR/task
execution remain unqualified. No routes installed, native execution or flash.
See [implementation and exact limits](reverse_engineering/scheduler_slice_entry.md).


## Backend/runtime integration — 2026-11-15

Added owned end/skip retirement, kick service, arbiter and alarm/planner/slice
publication, ISR callback composition, runtime orchestration and a pre-packer
backing guard. All new native paths remain default OFF and uninstalled; no flash
or native execution. Focused ASan/UBSan tests, full host gate and all three firmware builds pass.
Direct runtime placement passes;27 indirect sites remain unqualified.
Raw API adapters, atomic full
route takeover and native reset/wake integration remain programming work.
See [implementation, evidence and exact remaining scope](reverse_engineering/scheduler_backend_runtime.md).


Public application API: `esp_ble_iso_common_api.h` from ESP-IDF. `c3_native_receiver.h` and related attachment/profile/session helpers supply the current backend integration; they are component extensions, not Espressif APIs. Internal `c3_*` headers contain recovered controller ABI and must remain version-pinned.

Current common/BIG API subset covers receiver initialization, callback registration, one selected receive channel or the admitted experimental BIS1/BIS2 pair, sync/termination, receive data-path operations, plus host/API-boundary BIG broadcaster, CIG central, CIS peripheral, and TX SDU paths (21/21 official symbols). Note that on-air RF qualification remains restricted to the admitted BIS receiver profiles; broader RF modes still return unsupported errors during admission. See `c3_native_iso_common.c`, `c3_native_big_callbacks.c`, `c3_native_iso_cig.c`, `c3_native_iso_cis.c`, `c3_native_iso_broadcaster.c` and `docs/reverse_engineering/native_iso_api_plan.md` for exact contracts.

Channel/QoS/callback storage must outlive attachment. Receive payloads are borrowed for callback duration only. Controller callbacks write compact records to preallocated storage; normal tasks perform parsing and application delivery. Do not close/reuse state after an unconfirmed radio retirement.

Use `examples/bis_player/main/native_bis_app.c` for official-header application calls; The component now owns normal discovery startup, selection waiting, lost-PA recovery and the native PA-to-BIS handoff. The existing player invokes these stages; the new `examples/iso_receiver` uses the component stream-run adapter for acquisition/profile/routing/delivery. Codec and playback policy remain application-owned. Copying only the public API calls is insufficient to start reception; use the backend service calls described in [receiver startup](receiver_startup.md).

The receiver currently releases stock scanning/periodic activities and requires ACL idle before taking radio ownership. ISO receive timestamps now report the SDU synchronization reference in controller-clock microseconds modulo2^32, with `ESP_BLE_ISO_FLAGS_TS` when the anchor is admissible. Accuracy inherits the estimated radio anchor; multi-speaker playback accuracy has not been qualified. See `docs/iso_timestamps.md`.

## Project build setup

Copy `components/c3_cis_re` to the importing project's `components/`
directory. For a shared checkout, add its absolute path to
`EXTRA_COMPONENT_DIRS` before loading IDF's `project.cmake`.

For an SDU-only application, use this order in the top-level
`CMakeLists.txt`. Keep your existing project name and component path.

```cmake
set(C3_CIS_RE_NATIVE_PAYLOAD_ONLY ON CACHE BOOL "Receive encoded ISO SDUs")
include("${CMAKE_CURRENT_LIST_DIR}/components/c3_cis_re/cmake/receiver_defaults.cmake")
include("$ENV{IDF_PATH}/tools/cmake/project.cmake")
# Make encoded-only mode visible during IDF dependency discovery.
idf_build_set_property(C3_CIS_RE_PAYLOAD_ONLY_BUILD ON)
project(my_receiver)
```

In the application component, add `c3_cis_re` to `PRIV_REQUIRES`
(or `REQUIRES` if your public headers expose ISO types), and include
`esp_ble_iso_common_api.h`. Keep stock `CONFIG_BT_ISO` disabled so only
one implementation defines the official functions. Start with the
[encoded example's SDK defaults](../examples/iso_receiver/sdkconfig.defaults)
for a new app. When integrating into an existing app, merge the required
Bluetooth, controller, and receiver settings into its own sdkconfig.
The example also contains application-specific settings for reducing
the build footprint.

Follow the [encoded receiver's initialization](../examples/iso_receiver/main/main.c)
to start NimBLE, register the official callbacks, and launch the
component's receiver owner. Consume the encoded payload during the receive
callback or copy it into application-owned storage. Playback apps can
decode and feed I2S from their own tasks.

### Experimental two-BIS stereo profile

Enable `C3_CIS_RE_DUAL_BIS_BACKEND=ON`, `C3_CIS_RE_DUAL_BIS_RECOVERY=ON`, and `C3_CIS_RE_RX_DUAL_BIS_FIRST_COPY=ON`. The last flag supplies BIS2 parameter derivation; recovery overrides its first-copy-only job selection. Set `CONFIG_BT_CTRL_BLE_MAX_ACT=8` (effective count must also be8), `C3_CIS_RE_BIG_CONTROL_FOUR_JOBS=OFF`, `C3_CIS_RE_RX_COMPLETION_TRACE=OFF`, `C3_CIS_RE_RX_LONG_PDU_PROBE=OFF`, `C3_CIS_RE_RX_PAIR_WINDOW_US=780`, `C3_CIS_RE_RX_DEADLINE_US=750`. Keep the9ms reservation. For continuous playback set run seconds and sessions to0.

The player admits matching left/right BASE entries and requests two channels through the official BIG API. Both channels need independent data paths; identity comes from scheduled job metadata, not packet arrival order. This profile is bounded-test qualified, not general Auracast qualification. See status for admitted radio/codec parameters. Default builds retain the qualified single selected BIS profile.

Encoded-only projects may also use the experimental two-BIS profile without linking a codec. See `examples/iso_receiver/README.md` for the two-channel stream adapter configuration and isolated sdkconfig build. Radio/profile admission remains unchanged.

For common reception, configure `c3_native_owner_config_t.stream` and `stream_config` instead of writing run/reason wrappers. Leave its discovery pointer NULL so the owner supplies the verified binding. See receiver startup documentation for preflight, context/lifetime and retained-failure contracts.

### Optional receive statistics

`c3_native_receiver_stats.h` exposes `c3_native_receiver_get_rx_stats(channel, &stats)`
as a component extension. The official Espressif ISO signatures remain unchanged.
Call it from the receiver owner task (including `recv` or `disconnected` callbacks),
after transport configuration and before detach. To display statistics in another
task, publish a fixed snapshot from the owner; foreign tasks and ISRs are rejected.

Each selected channel has independent fixed counters for sequence-admitted valid
and lost SDUs, recovery from a later copy, duplicate/stale sequence rejection,
actual callback SDUs/bytes, and the last delivered official ISO metadata. Counters
reset on successful attachment and wrap modulo 2^32. Valid/lost counts include
SDUs admitted while the output path is disabled; callback counts do not. They
are SDU observations, not counts of RF packets or CRC failures. The first lost
SDUs before connection establishment are not included. Queries do not allocate
or read controller state; errors leave the output unchanged.


### Official BAP broadcast sink

Public ISO compatibility alone is not sufficient to run the SDK's BAP sink
unchanged. The inspected audio archive calls internal `bt_iso_*` entry points and
uses stock PA objects/listeners; its H4 build also has a demonstrated float-ABI
mismatch with the C3 build. See the [BAP integration audit](reverse_engineering/bap_sink_integration.md)
for the call chain, source/archive evidence, mask/task/lifetime/data-path gaps,
and proposed implementation order. This is a host integration issue, not new
evidence against C3 BIS radio feasibility. No BAP adapter is implemented yet.

### Experimental source-level BAP admission helpers

`-DC3_CIS_RE_BAP_RX_CONTRACT=ON` builds `c3_bap_rx_contract.c` and exports the
pinned SDK's audio header include directories. It does not enable stock
`CONFIG_BT_AUDIO`/`CONFIG_BT_ISO`, link the H4 archive or provide BAP sink symbols.
The option requires the component native receiver backend; default is OFF.

`c3_bap_rx_select(requested, available, capacity, &selection)` translates BAP
BIS-index masks to ISO masks and ascending stream order for BIS1/2. For example,
BAP6 -> ISO3, BIS order1/2. Explicit requests never silently drop a requested
channel. `UINT32_MAX` requests no preference: choose the lowest supported BIS
for capacity1, or available BIS1/2 for capacity2. `available` must be a concrete
nonzero BASE mask with bit0 clear; a zero request means stop at the BAP layer
and is not a sync selection. Unsupported BIS indexes are rejected. This is a
storage/selection check, not hardware/profile admission.

`c3_bap_rx_path(&codec, &path)` uses actual `esp_ble_audio_codec_cfg_t` and
`esp_ble_iso_chan_path_t`. HCI with controller transcoding disabled maps to a
zero-initialized transparent ISO path. LC3 codec configuration bytes stay in the
host and are not passed as controller codec configuration. Vendor paths and
controller transcoding are rejected. BASE/LC3/radio compatibility still needs
the existing profile validators. Both helpers leave outputs unchanged on error,
allocate nothing and do not mutate caller codec data or controller state.

These helpers form part of the source-compatible BAP/LE Audio receiver layer; see the top summary and [README](../README.md) for the current 21/21 ISO and 52 `esp_ble_audio_*` function coverage.

The same experimental option now builds fixed source-level sink state using real
public BAP stream types. See [state/lifetime contract](bap_source_adapter.md) for
parsed metadata admission, stable stream selection, tagged asynchronous receipts,
physical PA handoff versus source loss, and retained cleanup. This model is not
yet connected to the live backend and does not export official BAP sink functions.

`c3_bap_stream_binding.h` now supplies fixed codec/QoS/ISO channel storage and
forwards real native ISO events to public BAP stream connected/started/recv/
disconnected/stopped callbacks. It is part of the same experimental option,
requires owner-task use and confirmed detach before release, and does not create
opaque BAP sinks/endpoints. See the [stream binding contract](bap_source_adapter.md#fixed-bap-stream--iso-bridge).
It remains separate from live acquisition; no official BAP sink API is exported.

The optional binding now also exposes `c3_bap_stream_binding_handoff()` for an
already accepted BIG. It reuses acquisition release/drain/reset guards and admits
the final snapshot before controller preparation, rejecting a changed selected
profile. See the source adapter guide for retained failure state and required
caller source provenance. The normal discovery/player frontend is unchanged.

The encoded example now has an opt-in end-to-end frontend using those helpers:
`-DC3_ISO_RECEIVER_BAP_STREAMS=ON`. It matches announcement identity to PA sync,
creates fixed public BAP streams and invokes the binding handoff through the
stream config's optional owner-side `acquire` hook. The default NULL hook uses
the unchanged ISO-only acquisition. See the [example](../examples/iso_receiver/README.md)
for single/two-BIS build options and retained failure behavior. This is not yet
an implementation of the official opaque BAP sink API or the speaker's audio path.

`c3_bap_receiver.h` now provides that frontend in the component itself. Prepare
one/two internal BAP streams, forward registered owner GAP events, set the stream
acquisition hook, and complete only after native detach. See the [reusable frontend
contract](bap_source_adapter.md#reusable-receiver-frontend). Its singleton follows
the existing native owner; this is not a new official BAP API coverage claim.


### Opt-in early acquisition and BAP player

`C3_CIS_RE_RX_EARLY_ADJACENT_PROBE=ON` permits exactly
`C3_CIS_RE_RX_EARLY_US=50` with dual recovery and adjacent jobs. Keep the dual
profile's existing 9 ms reservation, 780 us occupancy and 750 us deadline.
Matched original/extracted frontend tests support an acquisition-margin issue;
this is an experimental correction, not a recovered hardware timing constant.
Logical ISO anchor metadata remains unchanged. See validation for bounded results.

The player uses component acquisition with `C3_SAMPLE_STREAM_ADAPTER=ON`,
`C3_SAMPLE_BAP_FRONTEND=ON` and `C3_CIS_RE_BAP_RX_CONTRACT=ON`. Its existing
LC3/I2S hooks remain application-owned. The BAP frontend uses fixed component
storage, a 10-second startup/supervision timeout and confirmed retirement before
completion. This timeout is not playback buffering. Official BAP sink API entry
points are still unimplemented. See the player README for configuration.


### No-reset handoff research policy

`C3_CIS_RE_HANDOFF_NO_RESET=ON` disables handoff preparation's non-idle fallback
controller reset. It refuses instead after the existing bounded idle wait. This
option remains OFF by default and does not enable concurrent ACL/BIS. The ACL-idle
check, activity-release and native retirement guards remain required. The separate
diagnostic reset helper still exists. See the ACL/BIS coexistence audit before
using this profile; a non-idle refusal is expected with unreleased activity state.


### Bounded controller-poll observer

`C3_CIS_RE_CONTROLLER_POLL_PROBE=ON` (default OFF) adds eight read-only snapshots
at the native controller scheduler entry, requiring periodic trace/drain support.
It preserves native dispatch, never uses vendor-offload signals and publishes no
activity ownership. Check the linked table target with
`tools/check_controller_poll_link.py` using IDF Python; a wrapper symbol alone
is insufficient. The host observer check is part of the receiver gate. See the
ACL/BIS audit for bounded hardware evidence, quota/context/cache guards and limits.

### Retained stopped-scan configuration experiment

`C3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG=ON` requires
`C3_CIS_RE_HANDOFF_NO_RESET=ON`; both remain OFF by default. This research path
permits only logical slot0 state6 with all other states zero, no scan/link/test
environment, released PA, empty scheduler lists/active pointer and empty program
queue. It checks twice10ms apart while retaining the ACL-idle admission guard.
It neither allocates native activity records nor enables ACL/BIS coexistence.
Host and target build checks passed; hardware qualification is pending.

The poll observer now requests eight distinct lifecycle tags once per boot.
Capture happens after a subsequent native scheduler dispatch; request-to-capture
ticks are logged. Tags are observations, not serialized ownership receipts.

### Scoped stopped-scan RX admission (experimental)

`C3_CIS_RE_RX_SCAN_ADMISSION=ON` requires retained-scan/no-reset handoff and
static RX ownership. Default OFF. It wraps the pinned IP+1292 admission entry,
calls stock first, and may replace only a false result on the exact enhanced
RX-test call site, on btController, with an owner-armed single-use token no older
than100ms and a fresh retained-scan quiescence check. Arming verifies final
handler instruction bytes; the caller must serialize startup and must not issue
other receive-test commands during this window. This is an internal experimental
bootstrap, not general HCI admission or ACL coexistence support. No logical
activity state is overwritten.

Run `tools/check_rx_admission_link.py` with IDF Python on every linked experimental
ELF to verify the actual table slot and caller fingerprint. The host receiver
gate includes token/caller/context/expiry checks. Bounded C3 hardware reception
and clean retirement passed; longer coexistence qualification is still pending.

### Conservative allocation exclusion experiment

`C3_CIS_RE_ACTIVITY_ALLOC_GUARD=ON` requires scoped scan admission and dual
recovery. Default OFF. It temporarily denies NEW allocations through native
IP+1196 while BIS backing is owned, returning native capacity-exhausted status.
It does not set native activity state or support new connections during playback.
Acquire verifies the actual runtime IP-table entry and refuses in-flight native
allocation or ambiguous quiescence; failed
radio cleanup retains the guard. Only the acquiring task can release it after
confirmed radio retirement. Verify installation with
`tools/check_activity_guard_link.py` using IDF Python. Alternate allocation
paths and concurrent ACL operation remain unqualified.

The NO_RESET profile now also covers receiver rearm: its stopped advertising
instance0 is removed via NimBLE before reusing retained scan configuration. Other
non-idle states fail closed. Two consecutive receive/cleanup sessions passed
without controller reset; reset-enabled defaults retain their existing policy.

### Shifted receive backing experiment

Set SDK `CONFIG_BT_CTRL_BLE_MAX_ACT=9` (BLE Max Instances), then enable
`C3_CIS_RE_DUAL_RECORD_BASE=2` and `C3_CIS_RE_RX_ACTIVITY_ID_VALUE=2`. This
requires dual recovery and the allocation/no-reset admission research profile.
It maps six audio jobs/control to2,3,8,4,5,6,7, leaving record1 unchanged.
Base1 is the default. Record8 intentionally carries an audio copy so it is
qualified for receive data rather than only event completion.

The component snapshots record1 in the owner task and compares it after clean
radio retirement. Mismatch retains ownership and stops reuse. A task-side
record8 payload count is included in that receipt. These checks passed with
two-BIS48kHz/100byte/2M/10ms source. This does NOT permit active ACL admission
or new connections during playback; shared global/RF ownership remains work.

### Experimental normal-mode constructor

`-D C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE=ON` additionally requires the
replacement constructor, normal-format probe, DTM-control clearing and activity
allocation guard. Default is OFF. It removes transient constructor writes to
mode bit14/control bit27, retaining the existing RF indirect call and stop path.
Two consecutive bounded stereo sessions passed; see validation for final
shutdown missing-frame counts. This option does not enable concurrent ACL.

### Experimental global-control preservation and retired stop

After qualifying normal-mode startup, opt in to
`-D C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL=ON` and
`-D C3_CIS_RE_RX_REPLACE_RETIRED_STOP=ON`. The first requires owned job
callbacks and the normal constructor; the second additionally requires owned
stop and replacement cleanup. Both default OFF. Completion checks arbiter
ownership before control access, observes without clearing, and retains ownership
on mismatch. The stop replacement handles only independently retired RX and
retains native HCI completion transport. It never implements active stop by
clearing another activity's global bits. First normal-mode event setup requires
bit27 clear and leaves mode/control unchanged. Packet end additionally requires
the exact native queue-head token, callback, event and dispatched object.

Run `tools/check_retired_stop_link.py` with IDF Python against the linked ELF
alongside the existing poll/admission/allocation link checks. Runtime completed
stop and retirement receipts are required separately. These options do not
change ACL admission. Native control-message allocation remains outside ISR,
RX callbacks and packet paths. Diagnostic logging occurs after SDU worker stop.

### ACL identity and allocator-only diagnostic

`-D C3_CIS_RE_ACL_IDENTITY_PROBE=ON` enables fixed-ring, read-only ACL identity/
scheduler snapshots, using the pinned periodic-sync trace manager helper. For
the player, use a bounded session first; the probe removes the stopped owned
advertising set on connection and suppresses automatic PA restart so the ACL
can be observed alone. `-D C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE=ON` additionally
requires the allocation guard; it tests a separate3s new-allocation freeze
without admitting RX alongside the ACL. Both default OFF. These are research
controls, not public ISO API or a concurrent playback mode.

The pure backing proposal is component data, never a reservation. Current fixed
map2,3,8,4,5,6,7 collides with the observed ACL2; the proposed1,3,4,5,6,7,8
map has since passed ACL-idle hardware qualification as map3 below. See
[identity evidence and limitations](reverse_engineering/coexistence_identity.md).


Experimental map3 (`C3_CIS_RE_DUAL_RECORD_BASE=3`) requires first RX activity1,
nine controller activities, dual recovery and allocation guard. It preserves
record2 with a 90-byte witness and uses records1,3,4,5,6,7,8. Two bounded
ACL-idle sessions passed; this option does not enable ACL/BIS coexistence.


`C3_CIS_RE_RX_OWNED_END=ON` (research option, default OFF) replaces only the
end-request ACL-idle test with exact active-arbiter and queue-head ownership.
It requires normal-mode global-control preservation, job callbacks, hardware
end requests and the owned deadline path. The final owner check, fresh mode
read and bit26 end request are serialized under the existing local ISR lock.
This does not relax HCI admission, backing initialization, start/program gates,
allocation-guard acquisition or final retirement. It does not enable live ACL/BIS.
A compact counter is logged after session radio/timer/SDU shutdown.


`C3_CIS_RE_ACL_ADMISSION_SHADOW=ON` additionally requires the ACL identity and
allocation-freeze probes, scoped admission and map3. After a bounded BIS
session, the player advertises; on an ACL connection the probe holds its separate
allocator scope and submits one enhanced RX command through the real HCI path.
The wrapper compares fresh manager/ACL/backing identity and proposed IDs at the
pinned command-handler call. It ALWAYS returns busy for this shadow command,
even if stock unexpectedly reports idle. Expected outcome:verdict3, submit0,
confirmed1, result810c0000, started0, followed by normal scope release.
Unexpected receipt retains the scope and stops the probe. This is a diagnostic,
not coexistence admission. Its fixed sampler stack is3072bytes; normal builds
retain their existing budget. Disable it for ordinary continuous playback.

`C3_CIS_RE_RX_OWNED_RETIREMENT=ON` requires owned end, grouped jobs and the
retired-only stop reconstruction. Stop completion requires full group EOF/native
retirement masks, exact token generations, no remaining RX claims, observed BIS
dispatch clear and explicit no-requeue receipt. A nonzero active slot is accepted
only if it points to a native ACL table entry with the matching recovered self ID.
It does not clear or cancel that unrelated owner. Actual concurrent-ACL use
still requires qualification; this option does not enable startup overlap.


`C3_CIS_RE_RX_PINNED_HELPERS=ON` requires the normal reconstructed constructor
and replacement start. It validates the audited live RF/RMA/RTP target closure
before constructor/start work, and retains native helper calls. Rejects are
reported in the normal-task owner summary. Owner logs also inventory twelve
runtime helper targets; no callbacks log. See the constructor reconstruction
notes for the runtime-patched RTP distinction and the scope of the finding.

`C3_CIS_RE_ACL_RADIO_SCOPE=ON` adds an internal identity-bound radio lease;
normal receiver startup still requires ACL idle. Acquisition freezes the pinned
native allocator, completes a public HCI RSSI roundtrip, then rechecks the ACL
identity and the seven-record map. The roundtrip drains controller command
publication after an allocator return; it does not prove unrelated allocator
routes are covered. Binding includes manager/link/record addresses, native ID,
access address and CRC init. Event counters, PHY and window may advance.

An unstarted lease can be aborted by its owner. Once claimed for admission it
requires the next RX owner generation, idle RX owner and a real retired-stop
receipt to release; a previous playback receipt is insufficient. The one-use
admission path rechecks the binding in controller task context. It is not an
ISR validator and does not bypass the remaining start/program idle guards.

`C3_CIS_RE_ACL_RADIO_SCOPE_PROBE=ON` is diagnostic only and requires the
reject-only admission shadow. With one live ACL it attempts non-connectable
advertising configuration (never starts it), requires controller memory-capacity
rejection, runs the reject-only RX shadow, then aborts the unstarted lease.
Unexpected receipts stop the probe and retain ownership. Disable this, identity,
allocator-freeze and shadow diagnostics for ordinary playback.

`C3_CIS_RE_RX_RING_PROBE=ON` enables passive check/free observations, requiring
periodic-sync tracing and wrapped job retirement. It uses a fixed64-record
ring, read-only descriptor snapshots and task-side summaries. Overflow drops
observations without changing controller behavior. Disable it for playback;
it is a diagnostic rather than a packet/loss counter. It adds no public ISO API.

`C3_CIS_RE_RX_RING_RECHECK=ON` additionally runs a bounded native foreign-ID
check after an eligible positive native check. It requires the ring probe,
qualified fixed-pool helper targets and ISR context. This may execute normal
native buffer-refill logic; it is not read-only controller observation. Dedicated
fixed result slots avoid losing these trial receipts to passive ring overflow.
Disable both options for ordinary playback.

`C3_CIS_RE_RX_INSERT_PROBE=ON` captures the first eight native insertion
receipts, actual lead time, raw status, scheduler pointers and programming delay.
It requires the reconstructed constructor/RX parameter path. Logging occurs in
the task-side owner summary after stop or refusal. Normal startup now requires
2.5ms lead for the first two-BIS anchor; recurring timing is unchanged.

## Experimental split reservations

`C3_CIS_RE_SPLIT_RESERVATIONS=ON` splits recurring two-BIS recovery reservations
into seven native objects while retaining all receive copies and BIG control.
It defaults OFF and requires owned end/retirement and preserved global control.
Do not combine it with `C3_CIS_RE_SPLIT_RESERVATION_PROBE`, the separate bounded
no-radio preflight. ACL must remain idle. See
[implementation evidence](reverse_engineering/split_reservations.md).

`C3_CIS_RE_SPLIT_DEFERRED_PUBLISH=ON` additionally publishes each recurring
radio tail from its own native start callback. It defaults OFF and requires
split reservations. All copies remain enabled; it does not yet enable duplicate
cancellation or ACL coexistence.

`C3_CIS_RE_SPLIT_CANCEL_COPIES=ON` permits normal-task cancellation after an
accepted unencrypted audio packet, only while the later same-BIS/payload copy
is pending and has never been programmed. Requires deferred publication; defaults
OFF. BIG control and every still-needed/already-published copy remain. Failed
ownership proof never authorizes reuse. Cancellation is opportunistic, not a
fixed reservation reduction or ACL coexistence guarantee.

### Optional player decoder worker

`C3_SAMPLE_DECODE_WORKER=ON` in `examples/bis_player` copies borrowed frame views
into a fixed four-slot queue and decodes at priority4. Receiver owner remains5.
It requires the LC3 stream adapter and defaultsOFF. This is player code, not part
of the ISO API. It adds roughly6.0KiB static storage; decode/I2S work no longer
blocks packet-ring draining. Queue overflow or unconfirmed drain fails cleanup;
never close the codec before a successful worker finish. Hardware qualification
of this option is pending; host ownership/copy tests pass.

### Offline coexistence calendar

`c3_coex_calendar.h` provides component-owned read-only geometry helpers.
`c3_split_radio_calendar_snapshot` (split backend only) copies one current group
without native pointers or scheduler mutations. Query FIT is not ACL permission;
guards, publication lead and exact snapshot identity are explicit inputs. No
runtime caller or guard relaxation is enabled. See
[model and limits](reverse_engineering/coexistence_calendar.md).

`c3_coex_acl_timing_capture` adds task-only ACL scheduling observations alongside
the existing coex identity capture (requires the coex probe implementation).
`c3_acl_timing_classify` reports independent arbiter-pointer and radio-head
matches. These internal helpers add no official ISO functions and grant no
radio/retirement permission. See [audit](reverse_engineering/acl_start_ownership.md).

`CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE` is a bounded diagnostic requiring the
pair/noop options and CMake ACL identity probe. It observes programmer ownership
while scheduling no-radio callbacks; no official ISO functionality is added.
It deliberately does not launch playback. See
[qualification and limits](reverse_engineering/acl_no_radio_preparation.md).

`c3_start_values_query` is an internal pinned-helper scratch query, restricted
to template0/format29. It never publishes a radio event; production start is
unchanged. Optional scheduler START_VALUES probe is diagnostic-only and stays
off for playback. See [write-set audit](reverse_engineering/bis_start_write_set.md).

`c3_coex_backing_ordered` validates a proposed job ordering against an observed
ACL/free-state snapshot. It grants no reservation or radio permission. Known
layout logging is diagnostic only; map2 live scope remains gated. See
[backing order](reverse_engineering/acl_backing_order.md).

`C3_CIS_RE_ACL_BACKING_OBSERVER` adds two task-side, read-only backing observations
during the existing allocator-only freeze. It requires ACL_ALLOC_FREEZE_PROBE
and refuses shadow/radio-scope probe combinations. A successful observation
provides no record-write or radio authority. Disable it for speaker builds.
[Live qualification and limits](reverse_engineering/acl_backing_observation.md).

`C3_CIS_RE_RX_SPARSE_BACKING_PLAN` is an experimental, default-off dual-recovery
backend option. It builds sparse record values in RAM before native stores;
it adds no ISO API or ACL coexistence permission. The bounded hardware comparison passed; it remains experimental and defaultOFF. [Resource/validation limits](reverse_engineering/sparse_bis_backing_plan.md).

`C3_CIS_RE_ACL_BACKING_STAGE_PROBE` is a default-off no-radio diagnostic requiring
the observer/plain allocator probe. It stages/restores seven nonoverlapping free
records while ACL runs; errors retain the allocation guard. It exposes no ISO
API and grants no radio admission. Disable it for playback. See
[qualified experiment and remaining boundary](reverse_engineering/acl_backing_staging.md).

`C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE` optionally extends backing staging to FREE
activity0. It requires BACKING_STAGE_PROBE, never schedules RF, preserves raw28,
and retains the allocation guard on failed verification. Disable for playback.
With ACL_IDENTITY_PROBE the ACL logger is the sole RX-ring diagnostic consumer;
otherwise the playback logger retains that role. See
[template and ring qualification](reverse_engineering/acl_template_and_ring.md).

`C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE` is a default-off map2 diagnostic combining
an identity-bound constructor-only lease, unpublished RAM environment, template
staging and competing-allocation rejection. It requires the identity/freeze/
template options and excludes radio-scope/shadow probes. Its lease cannot claim
RF admission. Restore map3/activity1 and disable all diagnostics for playback.
See [constructor lease qualification](reverse_engineering/acl_constructor_lease.md).

For repeated diagnostics, use a separate ignored `build-acl/` directory with its
own `SDKCONFIG` path and a copy of the known configuration. Toggling shared
sdkconfig headers otherwise recompiles the entire SDK. Keep playback's `build/`
configuration separate; never flash until the selected build has completed.

`C3_CIS_RE_ACL_BIS_SINGLE_PROBE` is a default-off, bounded hardware experiment
requiring constructor-scope diagnostics and periodic acquisition. It publishes
one owned receive opportunity at a time after a central connects, using
map2/activity2. The diagnostic player currently requests16 spaced attempts,
stopping on the first failure or packet miss. Reuse requires verified queue
retirement, successful timer teardown, restoration and lease release.
It does not enable continuous coexistence or change the official API coverage.
Keep it disabled for playback. [Ownership and hardware-test status](reverse_engineering/acl_bis_single.md).

### Bounded audio with ACL diagnostic

`C3_CIS_RE_ACL_BIS_AUDIO_PROBE` (defaultOFF) requires ACL_BIS_SINGLE_PROBE,
I2S and LC3. It uses the known nRF mono BIS1 profile, requests a30ms ACL interval,
and plays for `C3_CIS_RE_ACL_BIS_AUDIO_SECONDS` (default20, range1..120) with
persistent timer/lease, clock tracking and a static
encoded worker ring. A bounded hardware test passed; the normal ISO API/BAP
receiver still requires ACL idle. This is not a new official API capability or
production stereo coexistence. [Result, failures fixed and remaining work](reverse_engineering/acl_bis_audio.md).

Longer testing exposed phase-dependent skips; the reduced250us guard test caused
a controller assert and was removed. The geometry retains1.25ms guards. A stale
`C3_CIS_RE_ACL_BIS_GUARD_HUS` value other than2500 is rejected; this is not an
available tuning option. [Longer run, failed experiment and trace boundary](reverse_engineering/acl_bis_guard_failure.md).


`C3_CIS_RE_ET_QUEUE_OBSERVE` is a default-OFF read-only task diagnostic under
periodic sync trace. It samples up to32 native multi-entry programmer queue
snapshots while the existing player runs. It does not enable ACL coexistence or
change official ISO API coverage. Disable it for normal builds; see
[hardware ownership evidence](reverse_engineering/acl_bis_ownership_investigation.md).


An intermediate1ms trailing-only guard was investigated offline and in a bounded
run,then removed:the newly available region was never selected,so its safety or
benefit was not established. Keep the fixed1.25ms geometry. The long-run blocker
is dominated by unattempted scheduling opportunities;see the ownership report.


The experimental ACL/BIS backend can now retain an event for a later eligible
copy,while keeping per-copy lead,guards and prior-attempt exclusion. Normal
playback uses its existing planner. `C3_CIS_RE_ACL_BIS_LATE_PLAN_PROBE` is a
separate default-OFF audio-diagnostic fixture;it pauses the planning task once
before publication to exercise that branch. Leave itOFF for ordinary builds.
[ACL duration,admission counters and later-copy qualification](reverse_engineering/acl_budget_and_candidates.md).


The default-OFF mono ACL/BIS audio diagnostic can request either30ms(default,
`C3_CIS_RE_ACL_BIS_INTERVAL_UNITS=24`) or60ms(`=48`) through normal GAP.
Other values fail configuration. This is an example diagnostic preference;
the central may reject it. It changes neither the fixed radio guards nor normal
stereo's ACL-idle requirement. Actual accepted interval is logged.


The internal `c3_iso_scheduler` core has an opt-in live adapter,
`C3_CIS_RE_ISO_SCHED_DISPATCH`. It selects and admits actual split ISO
reservations, including bootstrap from copy2 or3. Native global arbiter,
timer and programmer remain in use; applications continue to use official ISO
headers. This does not enable production ACL coexistence. The experimental
adapter can retry a locally abandoned batch with zero native submission calls,
or one independently verified ROM fixed-time late refusal, and no unresolved
model ownership. Both use one retry through the normal BIG planner. Optional
`C3_CIS_RE_NATIVE_REJECT_AUDIT` defaultsOFF and verifies pinned ROM code,
clock identity and unchanged empty native ownership state. Unclassified raw
refusals and partial acceptance remain fail-closed. The deliberate lateness
fixture `C3_CIS_RE_NATIVE_REJECT_EVERY` must remain0 for normal playback. `C3_CIS_RE_SPLIT_INSERT_TRACE` defaultsOFF and only captures one
native split insertion failure for task logging;its timing overhead must be
considered. See [custom scheduler contracts](reverse_engineering/custom_scheduler.md).

Custom admission now uses a component-owned fixed workspace, saving ISR stack
while preserving transactional validation. Optional `C3_CIS_RE_ISO_SCHED_METRICS`
(defaultOFF) records diagnostic cycle/SP extrema and changes callback overhead;
it must not be treated as a hard timing or ownership proof. See scheduler report
for the corrected counter helper and observed stack margin.


Custom split dispatch supports non-prefix never-submitted omissions. Internal
`c3_iso_scheduler_split_selection` requires one remaining opportunity per BIS
and control; exact group binding accounts omitted jobs without native removal.
`C3_CIS_RE_ISO_SCHED_BLOCK_MIDDLE` defaultsOFF and is only a synthetic protected
window test. Keep it OFF for normal playback. This does not enable the normal
player's ACL coexistence or relax partial-acceptance ownership guards.


Internal task-only `c3_acl_protection_build` converts two matching fresh native
ACL timing observations into one guarded scheduler interval. This is geometry,
not an allocator lease or admission permission. It is not connected to normal
split dispatch; callers must independently provide controller serialization,
lifecycle invalidation and coverage of later ACL events before live use.


`C3_CIS_RE_ACL_EPOCH_OBSERVE` defaultsOFF. It adds lifecycle observation tickets
and lightweight ACL callback wrappers, or reuses the full trace wrappers when
configured. The single-ACL non-trace callback probe is incompatible. An epoch
is NOT a scheduler lock: direct/ROM-internal calls can bypass observation.
`c3_acl_protection_build_tracked` only adds diagnostic freshness checks; it
must not bypass normal ACL-idle or native ownership admission guards. Counter
exhaustion permanently invalidates tickets until reboot. No public ISO API change.


The split backend now explicitly invalidates the opt-in epoch around its direct
native arbiter insert/remove calls, including redundant-copy cancellation.
The separate no-radio split-reservation fixture and ROM-internal calls remain
outside that coverage. Observation tickets still grant no native admission.
A bounded test image stops after its configured run duration; it may remain
installed between experiments, as requested.


Combining `C3_CIS_RE_ACL_IDENTITY_PROBE=ON` and the epoch observer selects a
read-only ACL diagnostic. It suppresses playback startup, advertises, and samples
two snapshots plus tracked window geometry; it does not schedule BIS alongside
ACL. Scratch is static, output uses the existing task-drained ring. Test firmware
may remain installed between experiments; identity mode will not play audio.


`c3_acl_protection_before_anchor` is an internal read-only whole-batch preflight:
selected jobs must finish before the guarded next concrete ACL anchor and within
one10ms horizon. It rejects active/queued observations and stale tickets. Caller
serialization is a prerequisite, not supplied by the function. The diagnostic
uses synthetic plans only; it does not authorize normal BIS+ACL scheduling.


Optional `C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT` sends a copied synthetic plan through
one fixed mailbox to the existing controller poll wrapper. Its critical-section
recheck is diagnostic only and never inserts an arbiter node. It requires the
identity/epoch/poll observers. Optional `C3_CIS_RE_ACL_PREFLIGHT_WAKE` prompts
processing via a supported read-only HCI RSSI roundtrip from the normal sampler;
it does not claim the coexistence offload slot. Both defaultOFF. Passive polling
was too slow in the tested profile; prompted checks passed a bounded real-ACL
run. No normal BIS+ACL permission or continuous timing guarantee follows.


`C3_CIS_RE_ACL_CONTROLLER_NOOP` defaultsOFF and requires prompted controller
preflight plus the qualified clock helper. It submits up to three distinct
no-radio native arbiter nodes per boot, each once, only after a fresh check.
Later slots require earlier clean retirement; any ambiguous result latches
failure with nodes retained. It never programs BLE packets/PHY. This opt-in
experiment changes native arbiter state and must not be described as read-only.
No normal two-BIS+ACL RF admission is enabled. After its quota, the installed
identity diagnostic continues advertising without audio playback.


`C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH` (default OFF, requires controller no-op)
changes that diagnostic to one seven-node batch per boot. All selected static
nodes are prepared before insertion; each has a fresh minimum-lead check.
Seven-node clean admission/callback/retirement alongside ACL passed a bounded
hardware test; it still programs no radio packets. Uncertain/partial acceptance
stops submission and retains nodes, with no recycling. The preflight permits
publication lead plus a 10 ms modeled event envelope, bounded by the concrete
guarded ACL anchor. See the 2026-10-22 validation entry for evidence and limits.


Controller preflight also performs a read-only seven-record backing preview.
`backing_preview=1 backing_mask=1fc` reports mapped, nonoverlapping candidate
records with matching observed ACL lifecycle. `writes=0 lease=0` is literal:
no allocator ownership or programming permission follows. The scoped observer
continues to require its existing allocator probe/constructor lease. See the
controller-boundary backing preview validation entry for measured overhead.


`C3_CIS_RE_ACL_CONTROLLER_LEASE` defaults OFF and requires controller no-radio
batch plus ACL radio scope. It holds an explicit free-record map across the
batch, with sampler-owned acquisition/release and controller authorization.
The bounded hardware test passed acquisition, seven clean retirements and
release while ACL stayed connected. It does not stage records or program RX.
A failed/uncertain receipt retains the guard; no automatic timeout cleanup.
The playback record map and normal BIS+ACL admission rules remain unchanged.


`C3_CIS_RE_ACL_CONTROLLER_STAGE` (default OFF) requires controller lease and
pinned helpers, with other backing/template staging diagnostics OFF. It stages
and restores free map2 records around the no-radio batch. Failure retains the
guard; no guessed cleanup or native state marks. It writes qualified backing
fields but never template0, programmer entries or MMIO. This diagnostic is not
a receiver backend and does not make the records proven radio-ready.


`C3_CIS_RE_ACL_CONTROLLER_RX` (default OFF) requires controller staging and the
other single-RX diagnostic OFF. It replaces the no-radio batch with one slot0
programmer event on activity2, synthetic packet parameters and a900us deadline.
Exact queue retirement precedes timer teardown, backing restoration and lease
release. Hardware lifecycle passed with ACL connected; no valid payload receive
or continuous playback was demonstrated. Unexpected RX/error callbacks retain
ownership; this test intentionally has no payload drain or event reuse.


`C3_CIS_RE_ACL_CONTROLLER_BIS` defaults OFF, requires controller RX plus periodic
acquisition/handoff, and adds diagnostic startup glue to the player. It caches
BIGInfo before ACL, starts advertising only after discovery is quiesced, selects
one guarded real subevent, and copies at most200bytes from tagged activity2.
A known100-byte nRF LC3 tone packet was received exactly with ACL connected and
clean retirement. This mode is one-shot, uses a15s cache age limit and does not
feed normal ISO callbacks or prove continuous/two-BIS coexistence. No reset with
ACL active is permitted. Use `tools/check_controller_bis_capture.py CAPTURE FRAMES`
for its offline integrity/cleanup check; raw source frames remain external.


`C3_CIS_RE_ACL_CONTROLLER_REPEAT` defaults OFF and requires controller BIS. It
runs at most seven real events with separate native nodes and one retained lease.
Programmer/timer storage rearms after retirement/report acknowledgment, without
per-event timer allocation. Sparse packet-timestamp feedback recentres the RX
window; normal playback tracking is unchanged. Seven matching packets passed
with ACL connected and clean final release. Planning remains task-paced and the
source cache15s; this is not continuous/two-BIS playback or a normal ISO backend.
Capture check: `--min-events 7 --min-packets 7` with external source frames.

`C3_CIS_RE_ACL_CONTROLLER_STEREO` defaults OFF and requires controller repeat.
It alternates BIS1/BIS2 across the seven diagnostic opportunities, requires a
two-BIS source, reselects all radio parameters using `c3_bis_plan_reselect`, and
keeps separate previous-payload counters. It does not enable audible stereo or
pair both BISes in one ISO interval. The capture checker accepts
`--bis2-frames FILE` to require and independently validate both BIS identities;
use different source payloads for the two channels. No official API change.

`C3_CIS_RE_ACL_CONTROLLER_BUFFERED` (OFF by default, requires repeat) archives
RX and preflight results in fixed SPSC storage from the sampler owner task.
The logger consumes immutable copies; rearm no longer waits for payload UART
output. Full storage keeps ownership/evidence and delays progression. Sampling
is still100ms, so this is a bounded diagnostic rather than a streaming backend.

`C3_CIS_RE_ACL_CONTROLLER_RECYCLE` (OFF, requires buffered) performs exactly eight
receives using seven nodes: node0 is reused once. It additionally waits for the
old raw node receipt to be logged and verifies absent native references before
reusing storage. Failure retains ownership. Capture check requires
`--allow-single-recycle --min-events 8 --min-packets 8` and, for distinct stereo
source validation, `--bis2-frames FILE`. Defaults still prohibit node reuse.

### Experimental controller-paced stereo loop

See [how the scheduler works](scheduler_explained.md) for the stock/custom
responsibility split, execution sequence and current audio-gap hypothesis.

`C3_CIS_RE_ACL_CONTROLLER_STREAM` (OFF) requires stereo+recycle and therefore the
existing identity/epoch/controller preflight/leased RX staging/BIS diagnostic
profile. It is a bounded20second, one-session-per-boot integration experiment,
not a replacement for the normal official ISO backend. It adds no public ISO
header functions or compatibility claims.

The original sampler owns acquisition/rearm/release at priority8. Exact EOF/queue
retirement wakes it with a FreeRTOS notification. It then reuses one of seven
nodes only after confirmed retirement and absent native references. Ready is
published after backing rearm; the controller's normal poll builds a fresh model
with a new generation, checks concrete ACL timing/backing, and performs native
publication. A recovered event0 semaphore wake prompts that poll without an HCI
message, payload allocation or offload-slot patch. Full ABI evidence:
[controller wake](reverse_engineering/controller_stream_wake.md).

`C3_CIS_RE_ACL_STREAM_EARLY_END` (OFF, requires stream) requests the existing owned
bit26 stop when a valid packet has been drained. If none arrives, the1100us
scheduled deadline remains. Rearm accepts zero timer alarms only with one recorded
packet-end request AND exact EOF/pop/absent references; it does not treat the
request alone as completion. Publication lead remains3075HUS; selected planning
lead is5000HUS (6000 without this option). These are software admission bounds,
not physical minimum RX window claims.

Source freshness starts with15s cache age. In this bounded stream, confirmed
100byte packet delivery refreshes a one-second health allowance; no PA/BIG update
tracking is implied. Source changes, encryption, arbitrary profiles, reconnect
recovery, all-copy retransmission recovery and unlimited runtime remain unqualified.
Idle timeout cleanup closes software admission first and requires every custom
node absent plus no module programmer callback before tearing down an unarmed
private timer. It never removes an unconfirmed native object to make cleanup fit.

Example `C3_SAMPLE_CONTROLLER_AUDIO` (OFF) connects this task-only experimental
sink to static stereo pairing/LC3/I2S buffers. It requests the configurable
`C3_SAMPLE_STREAM_ACL_INTERVAL` (default240=300ms) through GAP. Paired playback
uses counter identity, not arrival order; each missing channel gets its own PLC.
The40ms local startup delay is not a public ISO presentation-time guarantee.
Radio/decoder callbacks do not log or allocate per packet. Vendor decoder-internal
allocation behavior remains separately unqualified. Normal ISO/BAP playback and
its timestamps/three-copy backend are unchanged.

### Experimental stream recovery and admission trace

`C3_CIS_RE_ACL_STREAM_RECOVERY` defaults OFF and requires controller stream.
It selects the earliest eligible copy across both shifted BIS plans instead of
strictly alternating channels. Only a successfully copied100-byte frame marks
its payload counter delivered; a miss leaves later copies eligible. Successful
counters suppress remaining copies. This does not guarantee a later copy fits:
the existing5000/6000HUS setup lead and concrete ACL guard still apply.

The first hardware trial did not establish improved playback: worst-channel
PLC3.85%, three PCM output drops, with clean native retirement. Keep this policy
experimental. Do not infer that zero selected RX misses means zero audio loss.

Stream diagnostics include per-copy good/missing totals. Fixed32-entry prefixes
record distinct per-BIS payload admission refusals and delivered-counter gaps;
overflow is counted without overwriting records. They are printed from the
normal logger only after stream completion. Refusals contain proposed RX time,
capture time and scheduled ACL anchor/event. They show protection-check failure,
not necessarily an actual RF overlap: state/freshness checks can also reject.
The trace does not measure actual ACL event-end time or capture an audible click.

### Bounded prequeued fallback probe

The default-off `C3_CIS_RE_ACL_STREAM_PAIR_PROBE` queues exactly one first/third
pair under the existing controller-stream prerequisites, then restores/releases
its lease. It is not continuous playback. Optional
`C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST` enables real first-copy RX;
`C3_CIS_RE_ACL_STREAM_PAIR_DISCARD_FIRST=ON` deliberately drops that payload to
exercise deadline recovery. With discardOFF, a valid first copy causes the
prequeued tail callback to retire without RF. `C3_CIS_RE_ACL_STREAM_PAIR_BIS`
selects1 or2. Both reservations retain the existing ACL admission guards.
See [design and ownership sequence](reverse_engineering/prequeued_fallback.md).

`tools/check_controller_pair_capture.py CAPTURE --frames EXTERNAL_FRAMES` checks
native receipts and100-byte source identity. Add `--first-rx` for intentional
loss, or `--success-first` for first delivery with no-radio tail, and `--bis 2`
when selecting BIS2. A passing probe is not a continuous-stereo quality gate.


## 2026-10-22 — Repeated fallback and leading ACL margin diagnostic

Repeated first/third groups and remaining-copy single jobs are default OFF.
Both native nodes require exact retirement/absence before reuse; never-published
late requests can retry only with no native calls/references/publication.
Baseline repeated groups passed bounded ownership checks but failed stereo
quality (rightPLC350/2001 at5000HUS lead).3500HUS lead also worsened channel
admission. No dropout fix claimed.

Experimental `C3_CIS_RE_ACL_STREAM_SETUP_HUS=2000` reduces only the leading ACL
margin to1ms (default2500HUS=1.25ms; trailing margin/native duration unchanged).
First hardware run FAILED native lifetime after~16s audio:3011started/3009retired,
two accepted nodes uncertain; stop_refused0,no observed baseband assert/reset.
User heard fewer dropouts before stop. Do not use reduced margin for normal
playback or reduce the other side yet. Native ownership retained after failure.
Added cancellation/start/retirement fault receipts; no stop-permission relaxation.
H4 instructions rechecked: independent hardware-reference checks and conditional
record copying confirmed; H4 abort semantics remain unknown. Host receiver gate
and focused admission sanitizer test PASS. Details and hashes:
[prequeued fallback investigation](reverse_engineering/prequeued_fallback.md).


Correction to preceding margin report: the2000HUS preflight still encountered a
2500HUS final submission check. Those were mixed-policy tests, NOT effective1ms
clearance tests. Their failure/listening changes cannot be attributed to1ms.
Final stream admission now shares the configured setup/tail guards. User-requested
1000/1000HUS (500us each) bounded test is separate. `before_anchor` only consumes
the protected start as cutoff; trailing clearance is not independently qualified.
Second mixed-policy run retired3998/3998nodes but failed audio quality (PLC74/1666,
output_drop1). Defaults remain2500/2500HUS. See detailed investigation.


## 2026-10-22 — Working500us baseline and queue-attributed handoff

User selected500us per side as the controller-stream working baseline (defaults
`ACL_STREAM_SETUP_HUS=1000`, `ACL_STREAM_TAIL_HUS=1000`). Native ACL duration,
3075HUS publication guard and global-stop ownership unchanged. Before-anchor
admission only directly exercises leading clearance, not a post-ACL guard.

Read-only Ghidra/objdump recovered native completion by queue callback/token,
followed by exact validity/count/consumer pop. A next own tail may prepare before
the previous reservation ends. Added default-off `ACL_STREAM_PAIR_DEFER`: hold
that own tail without RF until exact first retirement; skip without RF after a
good first, resume only with checked lead after a miss, or retire an unprogrammed
late tail with a missing receipt. Foreign ownership still faults. Atomic RX faults
now reach owner so the diagnostic cannot silently stall. Fixed a native-return
register lifetime bug in the new held-tail release helper; checked emitted code.

Non-injected20s:3941/3941native starts/retirements,2595deliveries,good1959/632,
clean restoration; audio quality FAIL (PLC42/1368 of2000frames,output_drop1).
Forced-first-loss20s:4002/4002native starts/retirements,1994fallback recoveries,
4failed pairs,clean restoration; second BIS starvation remains. Neither corrected
run exercised a held tail, so that branch still needs a successful live receipt.
User reports longer undistorted periods. No long-run/stereo-quality pass claimed.
REA tools now connected but reject C3 ET_REL/soft-float ET_EXEC; direct read-only
Ghidra used with explicit provenance. [Evidence/design](reverse_engineering/deferred_bis_handoff.md).

Listening duration `ACL_STREAM_SECONDS` is1..120(default20); intentional loss OFF.
Normal public ISO/BAP backend remains ACL-idle; controller-stream is experimental.


## Experimental C3 I2S clock discipline

The optional BIS player clock path is independent of ISO-header compatibility.
Build flags (defaultOFF): C3_CIS_RE_I2S_FRACTIONAL requires I2S_AUTO_RATE;
C3_CIS_RE_I2S_RATE_CENTER additionally requires fractional mode. Automatic mode
requires the existing presentation-start/observer/twoDMA/one-prebuffer profile
and zero fixed READY-state ppm calibration. C3 source/ownership audit must pass;
there is no automatic fallback to live public-divider writes on an invariant
failure. Only the sole output task writes the C3 fractional word; DMA callbacks
remain record-only. Private register definitions are pinned to the SDK/C3.

The qualified short listening profile has16ms SDU recovery and30ms BASE delay,
48kHz stereo100B/channel, existing two240sample DMA descriptors, +12dB/unity.
Timestamped startup waits for one complete consecutive lookahead PCM frame,
without shifting that frame's presentation target. After each complete write,
a bounded producer wait avoids inserting silence merely because the software
queue is momentarily empty. This does not add a permanent10ms delay or alter
the official ISO API. It may skip stale initial frames to start a fresh epoch.
Genuine output chronology faults still freeze correction and require controlled
owner recovery; do not force reuse. Electrical edge/acoustic synchronization
and extended stability remain unqualified. Details: i2s_fractional_actuator.md.

### Scheduler route diagnostics (development only)

`C3_CIS_RE_SCHED_ROUTE_SNAPSHOT=ON` enables advisory task-only capture. The
existing controller-RX diagnostic logger emits it once per boot; this flag alone
does not enable that experimental lane. Keep it OFF in normal player builds.
Capture records table identities, timer setter and46 IP offset/target rows.
It performs no calls through captured pointers and no native table writes.

Compare a complete serial capture offline with the original-artifact audit JSON:

```sh
python3 tools/check_scheduler_routes.py --capture SERIAL_LOG --routes ROUTES_JSON \
  --elf LINKED_PLAYER_ELF --nm PATH_TO_RISCV_NM
```

Generate `ROUTES_JSON` with `tools/audit_scheduler_routes.py` using the pinned
original IP object and ROM ELF. Keep artifacts outside the repository. The
comparison labels installed overrides; MATCH is not authorization to intercept
or replace a route. Actual native callback serialization/timer handover remains
unimplemented and the replacement remains inactive.

### Private scheduler producer adapter (not active controller routing)

`c3_sched_bridge_admit_native` accepts a caller-stabilized native common-prefix
snapshot with independently established family/cookie and controller time. Keep
its returned requested metadata and effective timing in a separate fixed record
for each event key; never overwrite a predecessor record when its cancellation
callback reinserts the same source node. The explicit predecessor key is accepted
only for the current cancellation callback's same-cookie/family successor.

`c3_sched_bridge_callback_select` checks exact callback ownership before returning
its raw target/cookie. It neither calls that target nor writes native state.
Null targets still require modeled callback completion. Bridge/private headers
are implementation APIs, not additions to the official public ISO header.
Native producer routes, timestamp/list writeback, retry and actual dispatch
execution are not installed. Do not enable runtime interception on build success.

### Private scheduler writeback seam (not installed)

`c3_sched_writeback_plan/commit` can apply the admitted coarse timestamp to an
exclusively caller-owned ordinary RAM node. Commit verifies the entire original
36-byte prefix, exact identity, pending ownership, revision/epoch and future
preparation phase. Only+4..7 can change. A plan is not permission to touch a live
native node: verified serialization, node lifetime and actual timer handover are
external prerequisites. The software owner state cannot prove them. This code
is disconnected from controller hooks; do not wire it into an ISR on build
success. It performs no list/timer changes or callback execution.

`c3_sched_owned_remove` gates removal from the component calendar, returning
pending-head timer intent without writing native lists/timers. Refused writeback
retains existing component admission; never automatically fall back to native
insertion or recycle an uncertain programmer record.

### Private timer readback adapter

`c3_sched_timer_readback_matches` compares supplied raw observations with a
recovered setter target, including rwip_env+4 sleep coupling. The new transfer
begin/complete readback wrappers derive disabled status from that observation;
other quiescence and route checks remain mandatory. These routines perform no
hardware reads/writes. Do not construct complete/stable samples or quiescence
flags as a substitute for native capture, serialization and IRQ evidence.
Actual native timer handover remains unimplemented and inactive.

### Private timer command service (no native backend)

`c3_sched_timer_service_apply` accepts internal now/set/read service callbacks
and one preallocated command record unique to its timer owner. It validates
fresh time/calendar/epoch before set and confirms raw readback plus fresh state
afterward. Any unconfirmed post-set outcome latches uncertainty in command and
owner; do not reset those records to retry. Serialize the entire call and driver
callbacks against producer/IRQ changes. These component service signatures do
not declare native ABIs; the native driver and live route handover are absent.

### Default-off native timer backend

`C3_CIS_RE_SCHED_NATIVE_TIMER` defaults OFF and is not used by the player. Its
experimental task-only binding requires C3 ECO3+, route capture, actual externally
verified component ownership and a separately qualified readback service. It
calls the SDK setter symbol with the recovered raw register convention and
refuses a different installed setter. It neither installs routes nor establishes
serialization/ownership. There is no MMIO readback implementation or automatic
activation. Do not enable native timer calls merely because this code compiles.

### Read-only timer operand experiment

`C3_CIS_RE_SCHED_TIMER_MMIO_READBACK` independently enables a task-only readback
experiment; default OFF. It reads the pinned timer operands and sleep mirror
twice, accepts equal complete observations, and writes no device register. No
player call is installed. Keep controller-awake and exclusive access externally
proven before a hardware experiment. Read semantics remain unqualified; equal
samples do not establish IRQ quiescence, ownership or valid handover. Supplying
this callback to the native service context does not make takeover qualified.

### Private alarm core

`c3_sched_alarm` is a separate fixed-storage task/offline core for native coarse
alarms. It does not use the HUS preparation setter. Keep popped callback records
until exact completion, including when that callback inserts a same-cookie
successor. Clear-last does not imply a timer-disable command; explicit empty
program does. These are private implementation APIs; native node/HS timer/IRQ
routing remains unbound. See reverse_engineering/alarm_scheduler.md for evidence
and supported subset. No new official ISO application API is required.

### Private planner registry

`c3_sched_plan` provides fixed registration/phase metadata, bounded interval/offset
search and raw callback/tag selection. These are component operations; they do
not publish native planner state or establish radio admission. Planner callbacks
receive raw tag+20, unlike node-pointer event/alarm callbacks. Preserve that
convention in any future native dispatcher. No native list or callback is
modified/executed by this module; raw/opaque fields remain component snapshots.
See reverse_engineering/planner_scheduler.md for ROM versus patched behavior.

## Custom scheduler engine (offline, 2026-11-14)

`c3_sched_engine` is a private fixed-storage task/offline component seam. It is
compiled with the component but no player route installs it. Keep its engine and
scratch in persistent preallocated storage. Native callback/HUS/HS execution
flags default OFF; enabling a compilation flag does not establish ownership or
ISR safety. The staged IP clone preserves all633words and native programmer/LLD
routes. It is never published by the image builder.

Use the [engine contract](reverse_engineering/scheduler_engine.md) and
[retry contract](reverse_engineering/scheduler_retry_bridge.md) for exact receipt,
current-versus-submitted metadata and native integration limitations. Public
`esp_ble_iso_common_api.h` behavior is unchanged by this batch.

### Successive scheduler preparation / skip receipts

The engine now uses `c3_sched_bridge_prepare_next`, preserving prior programmer
leases when a new DUE head supersedes the active arbiter reference. Its ordinary
pop and state6 skip receipts are separate. The latter can release a proven
non-head lease, but cannot infer completion from hardware state or the kick flag
alone. Native pointer publication and live skip invocation remain unimplemented.
See [start/skip contract](reverse_engineering/start_isr_skip.md).

### Deferred notification coexistence

The scheduler engine can drain an initial bounded deferred pass while another
active event retains its independent leases. Pending notifications do not block
next-event preparation or timer planning. Open callback/dispatch and uncertain
states still serialize incompatible work. Native SW-interrupt request/ack/latching
is not installed. See [deferred dispatch](reverse_engineering/deferred_dispatch.md).

### Pending scheduler work and timer intents

`c3_sched_dispatch` retains HS/HUS/SW work across busy/reentrant driver calls.
`run` performs a bounded ordered pass; `apply_timers` separately confirms persistent
HS/HUS timer intents using supplied engine services. No service/native route is
bound automatically. Every access is externally serialized; plain work fields
are not safe for an unmasked ISR/second task. Post-start kick processing remains
explicitly owed. See [contract](reverse_engineering/scheduler_dispatch.md).

### Default-OFF native entry mailbox

`C3_CIS_RE_SCHED_NATIVE_ENTRY` compiles three tiny C3 IRAM entry thunks plus a
DRAM mailbox when enabled. Its task-side target API exposes only those own entry
addresses. It installs no table route, wakes no owner and calls no engine from
ISR. The mailbox's MIE protocol does not serialize arbitrary engine/task access.
Native admission, scheduling deadlines and handover remain separate. See
[entry contract](reverse_engineering/scheduler_native_entry.md).

### Optional scheduler core IRAM placement

`C3_CIS_RE_SCHED_RT_PLACEMENT` places reconstructed core functions in IRAM; it
defaults OFF and does not activate native entry/service routes. The retained-root
link audit reports direct code placement separately from unresolved supplied
callbacks. The live retry builder requires caller-preallocated staging; its old
fail-atomic task wrapper must not be used on the ISR path. The fixed engine now
uses9776bytes including3504bytes of retry workspace. See
[placement/stack contract](reverse_engineering/scheduler_rt_placement.md).

### Experimental ISR clock candidate

`C3_CIS_RE_SCHED_RT_CLOCK` defaults OFF and requires C3/core RT placement. Task-side
prepare/bind checks same-image expected clock/OSI routes; the resulting reader
requires ISR context, MIE exclusion and separate live timer-owner epochs. It
never upgrades the old task-only setters/readbacks/callback helper. Actual source,
controller lifetime/awake proof and composite contexts remain integration work.
See [private contract](reverse_engineering/scheduler_rt_clock.md). No public ISO
header/API change was made.

## Experimental ISR timer services (2026-11-14)

`C3_CIS_RE_SCHED_RT_TIMERS` defaults OFF and requires RT_CLOCK/RT_PLACEMENT.
Task-only binding produces HS/HUS service tables sharing fixed148-byte state.
It does not install routes, run the dispatcher or transfer controller ownership.
Do not combine the new context with old task-only adapters by casting pointers.
Callback/backing, native owner wiring, awake/lifetime, stack and hardware echo
qualification remain prerequisites. See [timer contract](reverse_engineering/scheduler_rt_timers.md).

## Callback ownership check (2026-11-14)

`c3_sched_callback_owner_matches` may run inside a serialized engine driver's
invocation to check the exact modeled callback identity and copied operands.
It does not replace the native gate's external context verifier and must not be
used alone to authorize native execution. Planner callbacks are unsupported by
this engine-specific check. No existing player/default driver calls it.

## ACL source/programmer evidence (2026-11-14)

Private `c3_sched_acl_source_matches` and `c3_sched_acl_publication_matches`
consume copied ACL timing/environment/software/hardware evidence only. They do
not capture native state or grant a backing lease. Their epoch argument must be
independently valid for the observation scope; a stored ticket is insufficient.
Combine with engine callback identity checks, protected native lifetime/entry
verification and independent publication/retirement receipts before execution.
No default player/runtime path uses these helpers. See
[ACL source contract](reverse_engineering/scheduler_acl_source.md).

## Callback composition and lifecycle observer (2026-11-14)

Private `c3_sched_callback_acl_matches` combines modeled callback ownership with
ACL producer evidence and rejects other registry families. Publication observation
selects the hardware slot from the software-queue delta. Neither creates a lease
or authorizes native invocation. The existing opt-in ACL epoch observer now also
wraps installed constructor/cleanup linker references; default remains OFF.
A lifecycle epoch is still an observation, not serialization or lifetime proof.
See [route coverage and remaining limits](reverse_engineering/scheduler_callback_composition.md).

## Experimental native ACL capture (2026-11-14)

`C3_CIS_RE_SCHED_ACL_CAPTURE` defaults OFF. It requires C3, RT clock/placement,
ACL epoch observation and the existing task identity capture. Its task-only
prepare binds independently expected same-image targets and the separate
allocation ticket; its reader requires ISR context/MIE clear and current engine
callback ownership. It installs no native route and supplies no callback driver.
Context1832B/output904B are caller-preallocated; no real-time heap usage.

The allocation ticket changes only during constructor/cleanup wrappers; the
broad observer still changes on frame/arbiter operations. Neither is a lock or
proof of complete reset/deinit coverage. See
[native capture contract](reverse_engineering/scheduler_acl_capture.md).

## Entry delivery and post-start completion (2026-11-14)

Private mailbox delivery can feed the component dispatcher under external full
serialization. `C3_CIS_RE_SCHED_ENTRY_IRQ_DELIVERY` separately enables an uncalled
ISR/MIE-clear candidate requiring native entry plus RT clock/placement. It does
not execute callbacks, service timers, acknowledge IRQs or install any route.

Dispatcher callers must now finish the independently verified native post-start
kick/skip work and acknowledge its exact ticket/serial before more callbacks or
timer setters can run. Posts remain allowed while held. Synthetic test completion
is not a native implementation. See [contract](reverse_engineering/scheduler_entry_delivery.md).

## Native post-start getter candidate (2026-11-15)

`C3_CIS_RE_SCHED_RT_KICK` defaults OFF and requires C3 RT clock/placement. Its
explicit ISR/MIE-clear poll validates the current pending ticket/serial and
samples the native byte getter twice. Stable zero completes the component
barrier; stable nonzero returns SKIP_PENDING without clearing the flag or calling
skip. No automatic caller or route installation exists. Nonzero handling needs
frame-completion successor scope and exact per-retirement evidence first.
See [contract](reverse_engineering/scheduler_kick_service.md).

## Completion-scope update — 2026-11-15

Programmer-completion same-cookie successor scope is implemented and host-tested.
The old programmer/backing lease remains held until a separate retirement receipt;
one successor is allowed only after arbiter removal. Native callback invocation,
per-retirement skip capture and global scheduler installation remain pending.
Normal, diagnostic and opt-in retained builds pass; frame begin/end direct IRAM
closure passes (33 ELF functions, pinned ROM memset). No firmware was flashed.
See [current status](status.md) for qualification limits.

## Completion driver update — 2026-11-15

Capture/scope/invoke/capture/close is implemented with preallocated command state.
Default-OFF `C3_CIS_RE_SCHED_RT_FRAME` adds the distinct a0/a1/a2 ISR adapter;
RT clock/placement and a separately qualified native verifier are mandatory.
Completion claims persist through callback return and clear only at exact native
retirement. No native capture/skip interception, hook or global handover is
installed. Host/sanitizer gates and three builds pass; direct IRAM placement
passes with five unresolved indirect sites, so complete ISR qualification is
still pending. See [driver contract](reverse_engineering/scheduler_frame_driver.md). Nothing flashed.

## Programmer capture / retirement update — 2026-11-15

`C3_CIS_RE_SCHED_PROGRAM_CAPTURE` adds default-OFF read-only, double-sampled
software/hardware queue capture. Requires C3 RT clock/placement and independently
qualified source/awake/exclusion verifier; installs no route. Frame commands now
remain pending until `c3_sched_frame_retire` verifies an exact per-entry pop/skip
receipt for the original completion ticket and held backing. No aggregate scan
receipt, callback return or elapsed time permits reuse. Native interception and
runtime verifier wiring remain pending. Focused sanitizers, full host gate and
normal/diagnostic/enabled builds pass; direct placement passes with unresolved
verifier/ISR qualification. No native queue writes or flashing. See
[capture/retirement contract](reverse_engineering/scheduler_program_capture.md).
