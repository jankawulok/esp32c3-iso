# ESP32-C3 ISO receiver

Experimental ESP-IDF component providing a restricted implementation of the official `esp_ble_iso_common_api.h` for ESP32-C3. It extends the existing controller, scheduler and baseband; it does not implement a replacement RF stack.

## Supported path

- One selected BIS (BIS1 or BIS2) from an unencrypted, unframed broadcast.
- Initial qualified profile: 2M PHY, 10 ms ISO interval, BN=1, PTO=0, NSE=IRC=3.
- Fixed packet pools, queues and controller state; allocation-free component packet callbacks.
- Up to 200-byte selected SDUs, subject to airtime and spacing admission.
- Official ISO types, channel callbacks and BIG reception entry points. Unsupported operations return explicit errors.

Simultaneous two-BIS reception is diagnostic, not the public two-channel API. CIS and broadcast transmission are not implemented. Accurate ISO timestamps and simultaneous ACL control during playback remain unfinished. See [API and integration](docs/integration.md) and [status](docs/status.md).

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

Copy `components/c3_cis_re` into an IDF project, or add it to `EXTRA_COMPONENT_DIRS`. Consumers include `esp_ble_iso_common_api.h`; the component exports the pinned IDF header include directories. Keep stock `CONFIG_BT_ISO` disabled to avoid duplicate symbols. The example's receiver defaults and initialization are currently required integration references: the backend is not yet a single-call standalone service.

## Tests and evidence

After configuring/building the example:

```sh
python tools/check_receiver_host.py
```

These host tests cover task-side parsing/state/queue behavior, not radio timing. [Reverse-engineering notes](docs/reverse_engineering/) retain ABI and controller evidence. Historical notes may refer to the original investigation tree; captures and blobs are deliberately excluded.

No logs, captures, firmware binaries, build products or credentials belong in this repository. See [provenance](NOTICE.md).
