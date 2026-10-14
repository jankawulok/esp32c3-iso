# Encoded BIS receiver

A minimal application using the pinned official `esp_ble_iso_common_api.h` for common initialization, BIG sync, data-path setup and receive callbacks. Component extensions handle discovery, controller handoff and the stream loop. No LC3 decoder, DAC or ADF libraries are required.

Activate the pinned ESP-IDF v6.1 environment, then build from the repository root:

```sh
idf.py -C examples/iso_receiver -DIDF_TARGET=esp32c3 build
```

The default selects the first compatible broadcast and requests BIS1. It accepts only the component's admitted unencrypted, unframed, fixed 2M/10 ms receiver profile; unsupported encryption/profile parameters remain rejected. This is not general Auracast qualification. See [status](../../docs/status.md) for restrictions.

The application starts NimBLE, registers official callbacks, launches a static native owner and calls `c3_native_receiver_stream_run`. Its official receive callback counts encoded valid/lost SDUs, bytes, sequence and ISO timestamps. A separate task prints those counters every two seconds. Payloads are borrowed for callback duration; copy them into fixed application storage if needed afterward. There is no audio output.

No ACL advertising or initiation is performed. Static acquisition, owner, stream and ISO channel/QoS objects remain address-stable; failed ownership receipts are retained. Optional stream output/frame hooks can add task-side decoding/playback without recreating packet routing or radio retirement logic. Two-channel use also requires fixed dual storage, two official channels and the experimental dual build profile; this example requests one.

Build/host validation is recorded in the repository documentation. The new adapter/example has not been flashed or live-qualified. Existing speaker firmware is unchanged.
