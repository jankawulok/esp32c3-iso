# Encoded BIS receiver

A minimal application using the pinned official `esp_ble_iso_common_api.h` for common initialization, BIG sync, data-path setup and receive callbacks. Component extensions handle discovery, controller handoff and the stream loop. No LC3 decoder, DAC or ADF libraries are required.

Activate the pinned ESP-IDF v6.1 environment, then build from the repository root:

```sh
idf.py -C examples/iso_receiver -DIDF_TARGET=esp32c3 build
```

The default selects the first compatible broadcast and requests BIS1. It accepts only the component's admitted unencrypted, unframed, fixed 2M/10 ms receiver profile; unsupported encryption/profile parameters remain rejected. This is not general Auracast qualification. See [status](../../docs/status.md) for restrictions.

The application starts NimBLE, registers official callbacks, launches a static native owner configured with `.stream` and `.stream_config`. The owner binds discovery, runs the stream and selects its disconnect reason. The official receive callback is a bounded payload-consumer placeholder; it does not duplicate the component's counters. Every two seconds, an owner-task poll queries `c3_native_receiver_get_rx_stats` for each channel and publishes one fixed snapshot through a static one-item overwrite queue. The separate logger task prints admitted valid/lost SDUs, later-copy recovery, sequence rejections, callback count/bytes, last sequence, timestamp and `ts_valid`. A disconnect callback publishes final counters while they remain queryable; each new session publishes an unavailable marker until configured. Latest-only snapshots can be coalesced, so this is advisory logging rather than a session-history recorder. The logger never queries owner-only component state. No allocation or logging is added to receive callbacks. Payloads are borrowed for callback duration; copy them into fixed application storage if needed afterward. There is no audio output.

No ACL advertising or initiation is performed. Static acquisition, owner, stream and ISO channel/QoS objects remain address-stable; failed ownership receipts are retained. Optional stream output/frame hooks can add task-side decoding/playback without recreating packet routing or radio retirement logic. The default requests one channel. The optional paired build below supplies fixed dual storage and two official channels.

Build/host validation is recorded in the repository documentation. The new adapter/example has not been flashed or live-qualified. Existing speaker firmware is unchanged.

## Two-BIS encoded reception

Use a separate build directory **and sdkconfig**. The paired profile requires eight native activities, 780/750 us windows/deadlines and three copies of each BIS plus BIG control. The example option supplies the corresponding build flags and SDK defaults:

```sh
idf.py -C examples/iso_receiver -B "$PWD/examples/iso_receiver/build_dual" \
  -DSDKCONFIG="$PWD/examples/iso_receiver/build_dual/sdkconfig" \
  -DC3_ISO_RECEIVER_TWO_BIS=ON build
```

Run this from the repository root. An existing single-BIS sdkconfig has five activities; changing defaults alone does not replace saved settings. Do not share sdkconfig between builds of different profiles.

The paired request is BIS1/BIS2, one official callback channel per BIS. Each connected callback sets its own receive data path; the logger reports per-BIS component-statistics snapshots, reset per session. The owner-managed stream adapter routes and dispatches each channel, and recovers duplicates through the fixed encoded pair queue. No codec or PCM buffers are linked. Current paired BASE admission remains matching FL/FR 48 kHz, 10 ms, 100-byte LC3 per BIS, unencrypted/unframed BN1/PTO0/NSE3. This option does not broaden radio compatibility or implement encryption.

The encoded paired application is build-validated only. The earlier bounded stereo player test does not qualify this new application's lifecycle, callbacks or stack usage. No firmware is flashed as part of these checks.
