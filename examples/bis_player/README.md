# BIS player

Working integration example for one selected BIS, with optional LC3 and I2S output. The public application layer in `native_bis_app.c` uses the official ISO header. The normal example retains its original orchestration in `main.c`; an opt-in path below uses the component stream adapter.

Default format: 48kHz/10ms, one selected mono BIS; packed stereo in one BIS is supported when admitted by BASE. Select BIS2 with `-DC3_SAMPLE_BIS_INDEX=2`. Default selection chooses the first compatible periodic broadcast (`C3_CIS_RE_FIRST_BROADCAST=ON`). To filter ID0x123456, use `-DC3_CIS_RE_FIRST_BROADCAST=OFF -DC3_CIS_RE_BROADCAST_ID=1193046`.

DAC wiring: WS GPIO1, BCLK GPIO2, DATA GPIO3, gain GPIO4 low (12dB on the tested MAX amplifier). PCM gain is unity, startup prebuffer one frame, DMA two5ms buffers. Adapt to your board before flashing.

`receiver_defaults.cmake` is the normal single-BIS profile. The two-BIS experiment is deliberately disabled. Stock ISO must remain disabled. `sdkconfig.defaults` pins the tested NimBLE/controller configuration, including silicon minimum revision0.3.

Radio callbacks are allocation-free; codec setup occurs in task context outside packet callbacks. The codec is an external dependency. Estimated official ISO synchronization timestamps and experimental two-channel public delivery are available; timestamp accuracy and concurrent control ACL remain unqualified.

## Reusable stream adapter

Build with `-DC3_SAMPLE_STREAM_ADAPTER=ON` to use the native owner's built-in stream run (`.stream`/`.stream_config`). The default remains OFF; use OFF for the original comparison path. Bounded live results for the optional BAP frontend are recorded below.

```sh
idf.py -C examples/bis_player -DC3_SAMPLE_STREAM_ADAPTER=ON build
```

This option uses the currently configured radio profile; it does not enable two-BIS reception itself. Use the dual profile described in the integration documentation for two BISes. The option requires normal native BASE/LC3 reception, BIG control supervision and 1 kHz task ticks. Legacy contract/synthetic/cancellation/control-loss diagnostic paths are rejected by CMake.

The component handles acquisition/handoff, profile/radio setup, packet routing, encoded queues, ISO dispatch, stop supervision and radio/worker retirement. Player hooks open its existing decoder and PCM output, decode borrowed views, publish bounded snapshots to the existing logger and close output only after confirmed radio cleanup. Single/packed-stereo SDUs and independent two-BIS PLC use the same decoder helpers as the original path. No second decoder session, dual queue or logger task is created.

ISO delivery occurs before decode; decoder hooks never dispatch through ISO again. Paired frame hooks update application diagnostics for both views without duplicating official callbacks. DAC gain, PCM gain, prebuffer and DMA policy are unchanged. Failed stream/output receipts retain state and suppress automatic advertising restart. The optional BAP frontend below has passed bounded reception, decoding and clean teardown. Longer playback, repeated reacquisition and stack headroom qualification remain before making it the default.

On the adapter path, advertising resumes from application completion after successful native detach and path-status checks. A failed detach/path receipt retains advertising suppression. The original comparison path is separate.

## Component BAP frontend

After configuring the two-BIS recovery profile in [integration](../../docs/integration.md),
add these flags to use component-owned announcement selection, fixed BAP streams
and native handoff with the existing player decoder/I2S path:

```sh
idf.py -C examples/bis_player \
  -DC3_SAMPLE_STREAM_ADAPTER=ON \
  -DC3_SAMPLE_BAP_FRONTEND=ON \
  -DC3_CIS_RE_BAP_RX_CONTRACT=ON \
  -DC3_CIS_RE_RX_EARLY_ADJACENT_PROBE=ON \
  -DC3_CIS_RE_RX_EARLY_US=50 \
  -DC3_CIS_RE_RX_RUN_SECONDS=0 \
  -DC3_CIS_RE_RX_SESSIONS=0 build
```

The early probe additionally requires dual-BIS recovery and adjacent jobs. It
admits exactly 50 us early RX while preserving logical ISO anchors, the 9 ms
reservation, 780 us occupancy, 750 us deadline and ownership/retirement guards.
It changes no RF/PHY registers. Default profiles remain unchanged.

Run seconds/sessions of zero mean continuous playback. A bounded 30-second
player test delivered 3001 valid frames per BIS with zero loss and clean teardown.
That source interval was silent. A subsequent continuous check decoded nonzero
PCM with zero missing/decode errors and advancing I2S consumption. These are
short checks, not long-run or broad broadcaster qualification. The frontend does
not implement official opaque BAP sink entry points, BASS or concurrent ACL.

## Experimental decoder task

`-DC3_SAMPLE_DECODE_WORKER=ON` moves LC3 decoding out of the stream callback into
a static task using four owned frame slots. It requires the stream adapter;
defaultOFF. Host tests and target build pass; hardware qualification is pending.
Run `python3 tools/check_sample_decode.py` from the repository root for the
borrowed-buffer/PLC/drain/overflow checks.
