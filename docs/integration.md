# API and integration

Public application API: `esp_ble_iso_common_api.h` from ESP-IDF. `c3_native_receiver.h` and related attachment/profile/session helpers supply the current backend integration; they are component extensions, not Espressif APIs. Internal `c3_*` headers contain recovered controller ABI and must remain version-pinned.

Current common/BIG API subset supports receiver initialization, callback registration, one selected receive channel or the admitted experimental BIS1/BIS2 pair, sync/termination and receive data-path operations. All 21 official header symbols are defined; only eight are functional within the admitted receiver subset. Other functions return unsupported errors. This is not full ISO feature coverage. See `c3_native_iso_common.c`, `c3_native_big_callbacks.c`, `c3_native_iso_unsupported.c` and `docs/reverse_engineering/native_iso_api_plan.md` for exact contracts.

Channel/QoS/callback storage must outlive attachment. Receive payloads are borrowed for callback duration only. Controller callbacks write compact records to preallocated storage; normal tasks perform parsing and application delivery. Do not close/reuse state after an unconfirmed radio retirement.

Use `examples/bis_player/main/native_bis_app.c` for official-header application calls; The component now owns normal discovery startup, selection waiting, lost-PA recovery and the native PA-to-BIS handoff. The existing player invokes these stages; the new `examples/iso_receiver` uses the component stream-run adapter for acquisition/profile/routing/delivery. Codec and playback policy remain application-owned. Copying only the public API calls is insufficient to start reception; use the backend service calls described in [receiver startup](receiver_startup.md).

The receiver currently releases stock scanning/periodic activities and requires ACL idle before taking radio ownership. ISO receive timestamps now report the SDU synchronization reference in controller-clock microseconds modulo2^32, with `ESP_BLE_ISO_FLAGS_TS` when the anchor is admissible. Accuracy inherits the estimated radio anchor; multi-speaker playback accuracy has not been qualified. See `docs/iso_timestamps.md`.

## Project build setup

Before including IDF's `project.cmake`, include the component's shared `cmake/receiver_defaults.cmake` profile and register the component directory in `EXTRA_COMPONENT_DIRS`. Use the example's compact `sdkconfig.defaults` as the controller/NimBLE configuration reference. Override cache options with `-D` rather than editing recovered source. The player separately enables I2S; the shared backend profile leaves I2S at its component default (off). Set `C3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON` for a project that delivers encoded SDUs and does not use the vendor LC3 codec.

The backend attachment/service lifecycle still needs the initialization shown in the example. This packaging does not remove that remaining implementation work.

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

These helpers are a small part of a future source-compatible BAP receiver;
PA identity, source metadata/lifetime, stream objects, task dispatch, sink
creation and deletion are not implemented by them. Official ISO coverage remains
8/21; there is no new official BAP API coverage claim.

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
