# Encoded BIS receiver

A minimal application using the pinned official `esp_ble_iso_common_api.h` for common initialization, BIG sync, data-path setup and receive callbacks. Component extensions handle discovery, controller handoff and the stream loop. No LC3 decoder, DAC or ADF libraries are required.

Activate the pinned ESP-IDF v6.1 environment, then build from the repository root:

```sh
idf.py -C examples/iso_receiver -DIDF_TARGET=esp32c3 build
```

The default selects the first compatible broadcast and requests BIS1. It accepts only the component's admitted unencrypted, unframed, fixed 2M/10 ms receiver profile; unsupported encryption/profile parameters remain rejected. This is not general Auracast qualification. See [status](../../docs/status.md) for restrictions.

The application starts NimBLE, registers official callbacks, launches a static native owner configured with `.stream` and `.stream_config`. The owner binds discovery, runs the stream and selects its disconnect reason. The official receive callback is a bounded payload-consumer placeholder; it does not duplicate the component's counters. Every two seconds, an owner-task poll queries `c3_native_receiver_get_rx_stats` for each channel and publishes one fixed snapshot through a static one-item overwrite queue. The separate logger task prints admitted valid/lost SDUs, later-copy recovery, sequence rejections, callback count/bytes, last sequence, timestamp and `ts_valid`. A disconnect callback publishes final counters while they remain queryable; each new session publishes an unavailable marker until configured. Latest-only snapshots can be coalesced, so this is advisory logging rather than a session-history recorder. The logger never queries owner-only component state. No allocation or logging is added to receive callbacks. Payloads are borrowed for callback duration; copy them into fixed application storage if needed afterward. There is no audio output.

No ACL advertising or initiation is performed. Static acquisition, owner, stream and ISO channel/QoS objects remain address-stable; failed ownership receipts are retained. Optional stream output/frame hooks can add task-side decoding/playback without recreating packet routing or radio retirement logic. The default requests one channel. The optional paired build below supplies fixed dual storage and two official channels.

Build and host validation receipts are recorded in the repository documentation; on physical ESP32-C3 v0.4 silicon, a bounded 30-second 2-BIS BAP frontend run (`-DC3_ISO_RECEIVER_BAP_STREAMS=ON -DC3_ISO_RECEIVER_TWO_BIS=ON -DC3_ISO_RECEIVER_TEST_SECONDS=30`) passed (`6,000` SDU deliveries, `clean=1`, `retire=0`, `stack_hwm=1696` bytes; see [`docs/validation.md`](../../docs/validation.md)). Direct-ISO-only continuous flashing and long-run/interoperability tests remain pending.

## Two-BIS encoded reception

Use a separate build directory **and sdkconfig**. The paired profile requires eight native activities, 780/750 us windows/deadlines and three copies of each BIS plus BIG control. The example option supplies the corresponding build flags and SDK defaults:

```sh
idf.py -C examples/iso_receiver -B "$PWD/examples/iso_receiver/build_dual" \
  -DSDKCONFIG="$PWD/examples/iso_receiver/build_dual/sdkconfig" \
  -DC3_ISO_RECEIVER_TWO_BIS=ON build
```

Run this from the repository root. An existing single-BIS sdkconfig has five activities; changing defaults alone does not replace saved settings. Do not share sdkconfig between builds of different profiles.

The paired request is BIS1/BIS2, one official callback channel per BIS. Each connected callback sets its own receive data path; the logger reports per-BIS component-statistics snapshots, reset per session. The owner-managed stream adapter routes and dispatches each channel, and recovers duplicates through the fixed encoded pair queue. No codec or PCM buffers are linked. Current paired BASE admission remains matching FL/FR 48 kHz, 10 ms, 100-byte LC3 per BIS, unencrypted/unframed BN1/PTO0/NSE3. This option does not broaden radio compatibility or implement encryption.

The default `direct-ISO` paired application is build-validated (whereas the bounded 30-second 2-BIS BAP frontend run noted above passed on ESP32-C3 v0.4 silicon; see [`docs/validation.md`](../../docs/validation.md)). Long-run stereo stability and interoperability remain separate qualification steps.

## Experimental BAP stream frontend

Build with `-DC3_ISO_RECEIVER_BAP_STREAMS=ON` to exercise the source-level BAP
stream bridge instead of the example's direct ISO channel callbacks. This also
enables `C3_CIS_RE_BAP_RX_CONTRACT`. Combine it with the two-BIS option above to
request both FL/FR streams. Keep separate sdkconfig/build directories for the
single- and two-BIS radio profiles.

The frontend runs on the existing receiver owner task. Four fixed announcement
entries hold Broadcast_ID and exact advertiser address/type/SID; the PA-established
event must match an entry and the current acquisition handle. Missing identity
fails closed. The selected parsed BASE/BIGInfo opens fixed sink state, selects
BIS1 (or BIS1/BIS2), binds public BAP stream objects, publishes BIGInfo and submits
the official BIG request. The binding's handoff then uses existing owned PA
release and final-snapshot checks. BAP connected handling configures the ISO data
path, and BAP receive callbacks borrow encoded SDUs. This example still performs
no LC3 decoding or audio output.

Real PA loss is handled separately from the positively confirmed local handoff
release. Failed receipts retain state for diagnosis; they are not force-reset or
automatically retried. Clean completion releases stream pointers only after the
native owner has disconnected channels and detached. Reacquisition clears the
announcement cache, not the sink generation. The normal periodic logger queries
these bound ISO channels; unlike the direct-ISO path, the BAP frontend has no
extra disconnect-time statistics snapshot.

This is a lightweight encoded-only integration path; opaque SDK `esp_ble_audio_bap_broadcast_sink_*` handle APIs remain unimplemented (though `C3_CIS_RE_BAP_RX_CONTRACT=ON` now provides `52` official `esp_ble_audio_*` entry points, and full GATT `CAS`/`TMAS`/`PACS`/`BASS`/`VCS` phone control lives in `C3_CIS_RE_LE_AUDIO_GATT=ON` and [`examples/auracast_speaker`](../auracast_speaker/README.md)). Bounded 30-second 2-BIS hardware receipts are recorded in [`docs/validation.md`](../../docs/validation.md); long-run interoperability remains pending. To restore the ISO-only build, set `C3_ISO_RECEIVER_BAP_STREAMS=OFF`; the optional contract objects can also be removed with `C3_CIS_RE_BAP_RX_CONTRACT=OFF`.

## Bounded hardware test

Set `-DC3_ISO_RECEIVER_TEST_SECONDS=30` (range1..600) for one session with a
10-second discovery selection budget and a 30-second RX-loop budget. The normal
handoff, drain, disconnect/detach and disable receipts still run; this is not an
absolute wall-clock deadline or a forced radio reset. Success leaves the owner
suspended and the logger alive rather than automatically reacquiring. The final
owner record reports overall/startup/stream/path/retirement/disable results and
minimum free owner stack in bytes. A failed cleanup retains ownership as usual.
Set the option to0 for normal continuous service. This is an encoded-only image;
flashing it replaces audio playback until the player is restored.

Discovery/cache/sink/stream implementation lives in component
`c3_bap_receiver.h`; `main/bap_frontend.c` only selects channel count/mask and a
10-second BIG supervision budget and delegates. The timeout includes cold startup
and controls source-loss detection; it does not add PCM/SDU buffering. The
component checks owner task and refuses prepare while native attachment remains
retained. Current factory streams consume SDUs internally; use the generic
stream `frames` callback for an application's encoded payload consumer.
