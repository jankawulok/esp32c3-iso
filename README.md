# ESP32-C3 ISO receiver

Experimental ESP-IDF component providing a restricted implementation of the official `esp_ble_iso_common_api.h` for ESP32-C3. It extends the existing controller, scheduler and baseband; it does not implement a replacement RF stack.

## Supported path

- One selected BIS (BIS1 or BIS2) from an unencrypted, unframed broadcast.
- Initial qualified profile: 2M PHY, 10 ms ISO interval, BN=1, PTO=0, NSE=IRC=3.
- Fixed packet pools, queues and controller state; allocation-free component packet callbacks.
- Up to 200-byte selected SDUs, subject to airtime and spacing admission.
- Official ISO types, channel callbacks and BIG reception entry points. Unsupported operations return explicit errors.

Experimental simultaneous BIS1/BIS2 reception supports two public ISO channels and matching FL/FR 48 kHz, 100-byte-per-BIS stereo in the admitted dual profile. Three-copy recovery and public two-channel delivery passed a bounded live test; broader interoperability and long-run stability remain unqualified. ISO receive timestamps are implemented, but their live accuracy still needs qualification. CIS, broadcast transmission and production ACL control during playback remain unfinished. See [API and integration](docs/integration.md) and [status](docs/status.md).

A separate default-off diagnostic has now played **20 seconds of mono BIS audio while ACL remained connected**: 1,999 valid packets, one concealed skipped frame, zero decoder/PCM-drop errors, and 148 GATT reads. This is bounded coexistence evidence; the normal ISO/BAP player still requires ACL idle. Longer testing exposed phase-dependent scheduling skips; stable playback across ACL phases remains unfinished. See [test and limitations](docs/reverse_engineering/acl_bis_audio.md).

The newer default-off controller-boundary path now drives **20 seconds of two-BIS
stereo PCM output alongside ACL**, with repeated native-node reuse and no
per-packet HCI commands. With a negotiated300ms control ACL interval, one run
delivered1929 valid frames per channel,72 concealed frames per channel (~3.6%),
zero decoder/PCM-drop errors and clean teardown. The normal ISO/BAP player still
requires ACL idle. This experimental known-profile path is not production or
loss-free coexistence; it does not yet feed the official ISO callbacks, track
BIG changes, recover every repeated copy, or support unbounded sessions.
See [experimental player setup](examples/bis_player/README.md#experimental-stereo-with-acl)
and [validation](docs/validation.md) for the exact source and runtime limits.


For a plain-language explanation of the stock/custom scheduling boundary, see
[how the scheduler works](docs/scheduler_explained.md).

## Official ISO header coverage

**21 of 21 functions are functional (100%)** at the API/host boundary within the admitted BIS receiver, BIG broadcaster, CIS peripheral server, and CIG central subsets. All 21 symbols from the pinned ESP-IDF `esp_ble_iso_common_api.h` are defined. This percentage counts functions; on-air RF qualification remains limited to the verified BIS receiver profiles (CIS peripheral/central and BIG broadcaster are host-tested at the API boundary), and does not measure Bluetooth qualification or interoperability.

### Functional receiver subset

| Official function | Supported scope |
| --- | --- |
| `esp_ble_iso_common_init` | Component receiver initialization |
| `esp_ble_iso_data_parse` | ISO LTV data parsing |
| `esp_ble_iso_big_register_cb` | BIG lifecycle callback registration |
| `esp_ble_iso_big_ext_adv_add` | BIG broadcaster extended advertising handle registration (host/API boundary) |
| `esp_ble_iso_big_ext_adv_delete` | BIG broadcaster extended advertising handle removal while idle (host/API boundary) |
| `esp_ble_iso_big_create` | BIG broadcaster creation for 1–2 TX BISes (host/API boundary) |
| `esp_ble_iso_big_sync` | One selected BIS or the admitted experimental BIS1/BIS2 pair |
| `esp_ble_iso_big_terminate` | BIG receiver or broadcaster termination |
| `esp_ble_iso_cig_create` | CIG central creation for 1–2 CIS channels (host/API boundary) |
| `esp_ble_iso_cig_reconfigure` | CIG central reconfiguration while disconnected (host/API boundary) |
| `esp_ble_iso_cig_terminate` | CIG central termination and data-path cleanup while idle (host/API boundary) |
| `esp_ble_iso_chan_connect` | CIG central CIS connection initiation (host/API boundary) |
| `esp_ble_iso_chan_get_info` | Admitted BIS receiver, BIG broadcaster, CIS peripheral, and CIG central info |
| `esp_ble_iso_setup_data_path` | Receive output and CIS/broadcaster input path: HCI, transparent coding |
| `esp_ble_iso_remove_data_path` | Data-path removal (including Core Spec §7.7.5 Central path removal after disconnect) |
| `esp_ble_iso_server_register` | CIS peripheral server registration (host lifecycle; RF ACK check pending) |
| `esp_ble_iso_server_unregister` | CIS peripheral server unregistration while idle |
| `esp_ble_iso_chan_disconnect` | CIS peripheral/central disconnection and pending central connect cancellation |
| `esp_ble_iso_chan_send` | Queued CIS and BIG broadcaster TX SDU submission on fixed input ring |
| `esp_ble_iso_chan_send_ts` | Timestamped CIS and BIG broadcaster TX SDU submission on fixed input ring |
| `esp_ble_iso_chan_get_tx_sync` | Latest completed CIS or BIG broadcaster TX anchor/offset/sequence query |

Receive callbacks provide payloads, valid/lost status, sequence numbers and ISO timestamps. Timestamp accuracy inherits the estimated radio anchor and remains subject to hardware qualification. Live on-air RF reception currently admits unencrypted, unframed 2M/10 ms broadcasts with BN=1, PTO=0 and NSE=IRC=3 (with opt-in task-side `bcode` decryption supported in `c3_native_concurrent_bis` at the host level). CIS peripheral/central, BIG broadcaster, and encrypted BIG decryption are verified at the host/API boundary; live silicon RF qualification for those modes remains pending.

### Defined but unsupported

None — all 21 official functions from the pinned header are implemented at the host/API boundary; on-air RF qualification remains limited to the verified BIS receiver profiles.

Remaining receiver work includes broader formats, encrypted/framed broadcast qualification, ACL coexistence, timestamp accuracy and startup/long-run qualification. Speaker advertising and BASS are upper-layer GAP/GATT/profile work, outside this ISO header. Reusing the official BAP sink also requires host-layer integration beyond these public functions; see the [BAP integration audit](docs/reverse_engineering/bap_sink_integration.md).

### Experimental BAP adapter work

An opt-in source-level boundary (`-DC3_CIS_RE_BAP_RX_CONTRACT=ON`) supplies BIS-mask selection, default HCI/transparent data-path helpers, a fixed sink-state model, a stream-to-ISO callback bridge, and 20 official `esp_ble_audio_bap_*` entry points (`esp_ble_audio_bap_stream_cb_register`, `stream_send`, `stream_send_ts`, `stream_get_tx_sync`, `broadcast_adv_add`, `broadcast_adv_delete`, and all 14 `esp_ble_audio_bap_base_*` parser functions) using actual SDK types. The model retains parsed metadata/stream pointers and distinguishes planned PA handoff from source loss. The bridge supplies fixed codec/QoS/channel storage and forwards native ISO events to BAP stream callbacks. The optional receiver frontend connects it to live PA/radio acquisition. It does not implement official BAP sink/unicast/BASS services, and does not link the H4 audio archive. See [integration](docs/integration.md#experimental-source-level-bap-admission-helpers).

### Optional component diagnostics

`c3_native_receiver_get_rx_stats` is a component extension, not an official Espressif function, and does not increase the 8/21 coverage. It exposes independent per-channel valid/lost SDUs, later-copy recovery, duplicate/stale sequence rejection, callback counts/bytes and latest delivered ISO metadata. Query it from the receiver owner task after configuration and before detach; publish a fixed snapshot for logging elsewhere. Counters reset on successful attachment. See [integration](docs/integration.md#optional-receive-statistics) for counting semantics and restrictions.

## Requirements

Tested with ESP32-C3 revision 0.4 and ESP-IDF 6.1 commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller compile version `51d9dfd`. The build requires the ISO headers present in that IDF checkout; upstream controller archives stay in IDF. Undocumented ABIs are version-dependent. Other versions/revisions need qualification.

## Build the example

Activate the pinned ESP-IDF environment, then:

```sh
export C3_CIS_RE_ADF_LIBS_PATH=/path/to/esp-adf/components/esp-adf-libs
idf.py -C examples/bis_player -DIDF_TARGET=esp32c3 build
idf.py -C examples/bis_player -p /dev/your-c3 flash monitor
```

A smaller encoded-only application is available in [examples/iso_receiver](examples/iso_receiver/README.md). It uses official ISO receive callbacks and the component owner/stream adapter, with no LC3 or I2S dependency:

```sh
idf.py -C examples/iso_receiver -DIDF_TARGET=esp32c3 build
```

The player also offers an opt-in component stream path (`-DC3_SAMPLE_STREAM_ADAPTER=ON`); see its README for build-only qualification and comparison with the default path.

The audio example needs Espressif `esp_audio_codec` supplied separately; no vendor codec blobs are bundled. For encoded SDU delivery without LC3/I2S:

```sh
idf.py -C examples/bis_player -B build_encoded -DIDF_TARGET=esp32c3 -DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON -DC3_CIS_RE_I2S_PLAYBACK=OFF build
```

Default selection chooses the first compatible periodic broadcast, BIS1. To filter test ID `0x123456`, use `-DC3_CIS_RE_FIRST_BROADCAST=OFF -DC3_CIS_RE_BROADCAST_ID=1193046`. Select BIS2 with `-DC3_SAMPLE_BIS_INDEX=2`. See the example README for discovery and DAC settings.

## Reuse

Import `components/c3_cis_re` as an ESP-IDF component. Start with the
[encoded receiver](examples/iso_receiver/README.md) for an application that
uses the pinned SDK's `esp_ble_iso_common_api.h` and receives SDUs without
LC3, I2S, or speaker firmware. Its application code shows the additional
receiver-owner startup needed on C3. The [integration guide](docs/integration.md#project-build-setup)
shows how to register the component in an existing project.

Applications own decoding, PCM buffering, speaker discovery, and output.
The experimental scheduler and decoder-worker combinations are opt-in
bench configurations. Start integrations with the default receiver profile.

## Tests and evidence

After configuring/building the example:

```sh
python tools/check_receiver_host.py
```

The host gate first checks official API coverage and runs the checker's positive/negative tests. Run the coverage check independently without a configured firmware build:

```sh
python tools/check_iso_api.py --idf "$IDF_PATH"
```

It compares the SDK declarations with `tools/iso_api_coverage.json`, requires exactly one component definition per function, checks supported/unsupported source classification and README coverage. SDK additions/removals/declaration changes fail until reviewed; update the manifest deliberately after reviewing compatibility. This source check does not prove implementation semantics, type/layout compatibility or interoperability; firmware builds and behavior tests remain required.

These host tests cover task-side parsing/state/queue behavior, not radio timing. [Reverse-engineering notes](docs/reverse_engineering/) retain ABI and controller evidence. Historical notes may refer to the original investigation tree; captures and blobs are deliberately excluded.

No logs, captures, firmware binaries, build products or credentials belong in this repository. See [provenance](NOTICE.md).

The encoded receiver also has an experimental source-level BAP stream frontend:
`C3_ISO_RECEIVER_BAP_STREAMS=ON`. It connects announcement/PA selection to fixed
public BAP streams and the owned native receiver handoff, for one or two BISes.
See the [example instructions](examples/iso_receiver/README.md#experimental-bap-stream-frontend)
and [adapter contract](docs/bap_source_adapter.md). This path has bounded live two-BIS reception checks;
it does not yet provide official BAP sink entry points. The player can opt into
the same frontend with `C3_SAMPLE_BAP_FRONTEND=ON`. Official ISO coverage remains 8/21 functional.

The same frontend is now available directly as `c3_bap_receiver.h` inside the
component; the encoded example is a thin wrapper. It uses fixed storage and one
persistent owner, admits explicit BIS1/BIS2/both masks, and retains failed native
ownership. A bounded30-second two-BIS test of the earlier frontend passed with
6000 combined SDU deliveries and clean teardown. See validation for the tested
image, startup-timeout caveat and separate extracted-component qualification.

The explicit 50 us early acquisition profile passed two extracted-frontend
30-second tests and a bounded LC3/I2S player run, followed by a short continuous
check with nonzero PCM. See [player configuration](examples/bis_player/README.md#component-bap-frontend)
and [validation](docs/validation.md) for limits. This remains opt-in; long-run
startup reliability and interoperability are not yet qualified.

The opt-in BAP subset also exposes the official
`esp_ble_audio_bap_stream_cb_register()` for unattached streams on normal tasks.
It is used by the component frontend; official sink lifecycle APIs remain pending.
See [speaker discovery](docs/speaker_discovery.md) for the distinction between
finding a broadcast and making the speaker discoverable to a phone/Assistant.

### Experimental no-reset startup

The internal stopped-scan handoff can now start BIS without resetting the stock
controller using an opt-in, caller-checked, one-use admission exception. A bounded
C3 two-BIS receive/clean-retirement test passed. It is OFF by default and does
**not** enable concurrent ACL/BIS. See [integration](docs/integration.md) and
[validation](docs/validation.md) for required flags, binary checks and limits.

The experimental no-reset profile now also passes two consecutive receive/
cleanup/reacquisition cycles. It removes its stopped advertising configuration
through NimBLE. An additional default-OFF allocation guard can deny new native
activity allocations while BIS backing is owned; this is conservative exclusion,
not simultaneous ACL/BIS support or a general record allocator.

An optional nine-activity shifted receive map now leaves record1 byte-for-byte
unchanged during tested BIS reception and uses record8 for an audio copy. Two
receive/reacquisition cycles passed, and499 payloads were copied through record8
in a separate bounded run. See [integration](docs/integration.md) for
`C3_CIS_RE_DUAL_RECORD_BASE=2` and required SDK configuration. This separates
receive backing; active ACL admission/shared baseband control remain unfinished.

### Experimental receive lifecycle without global test-mode changes

Opt-in normal constructor, global-control preservation and retired-stop
replacement remove test-mode transitions and whole-register completion clears
from the reconstructed RX lifecycle. This remains an **ACL-idle research
profile**, not enabled ACL/BIS coexistence. See [configuration and limits](docs/integration.md#experimental-global-control-preservation-and-retired-stop),
[recovered stop evidence](docs/reverse_engineering/receive_constructor_reconstruction.md#retired-only-stop-reconstruction-and-completion-control-2026-10-18)
and [validation](docs/validation.md).

### Live ACL identity research

A post-playback ACL was observed at native slot2, overlapping the fixed BIS
map. Public removal of stopped advertising frees a seven-record proposal
excluding that ACL. A separate three-second allocator freeze kept the ACL alive;
**simultaneous ACL/BIS remains disabled**. Both diagnostic flags default OFF.
See [recovered identity and next gates](docs/reverse_engineering/coexistence_identity.md).

### Offline coexistence planning

The component now includes a read-only, one-BIG reservation calendar with exact
snapshot identity, confirmed cancellation masks, explicit setup/tail guards,
publication lead and controller-clock wrap checks. Geometric FIT never authorizes
ACL activity; live admission remains disabled. See
[calendar model and measured-input limits](docs/reverse_engineering/coexistence_calendar.md).

### Experimental ISO scheduling policy

An opt-in custom admission policy now submits real split ISO reservations and
can begin reception with copy2 or3 when the first is omitted/late. Native global
arbiter, timer, RF and programmer are retained. This does not enable normal
BIS+ACL coexistence. Bounded two-BIS tests passed clean retirement; long-run and
callback timing/stack qualification remain. See the
[scheduler adapter report](docs/reverse_engineering/custom_scheduler.md).


### Planned component-owned BIS/ACL arbiter

The [implementation plan](docs/reverse_engineering/scheduler_replacement_plan.md)
sets the500us working baseline, staged native-compatibility and ownership gates,
H4/Ghidra cross-checks, audio-first QoS and official ISO integration. It is a plan,
not an implemented global replacement. REA is connected but its current adapter
rejects the original C3 relocatable/soft-float inputs; this limitation is recorded
separately from successful direct Ghidra analysis.


The BIS player also has opt-in timestamped startup and guarded C3 fractional
I2S clock tuning with fixed-point drift learning. This is experimental audio
playout work, separate from ISO API coverage and Bluetooth scheduling. See
[clock actuator, validation and limits](docs/i2s_fractional_actuator.md).

### Scheduler reconstruction update (2026-11-14)

The custom scheduler now includes a unified fixed-storage engine, deferred retry,
planner search, slices, independent HS/HUS services, guarded raw queue observers
and native route-image staging. Host checks and both C3 builds pass. Global
native takeover remains incomplete and inactive; the player has not switched to
this engine. No firmware was flashed in this batch. See the
[engine contract and remaining native integration](docs/reverse_engineering/scheduler_engine.md)
and [current status](docs/status.md).

Scheduler follow-up: successive preparations now retain older programmer leases,
state6 skip receipts can retire a proven non-head slot, and next-timer arming can
coexist with a returned active callback. Full host checks and both C3 builds pass;
native route activation remains incomplete. See
[start/skip evidence and limits](docs/reverse_engineering/start_isr_skip.md).
