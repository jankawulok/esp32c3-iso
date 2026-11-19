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

## Experimental stereo with ACL

This is a separate default-OFF, one-session-per-boot20second diagnostic. It
receives a known unencrypted two-BIS source (48kHz,10ms,100bytes per BIS,
2M PHY,BN1,PTO0,NSE/IRC3), independently conceals left/right frames in a static
LC3 worker, and uses the existing board I2S output (WS1/BCLK2/DATA3,GAIN4 low,
+12dB amp,unity PCM). It is not the normal official ISO/BAP backend.

The established controller diagnostic build additionally enables:

```
-DC3_CIS_RE_ACL_CONTROLLER_STREAM=ON
-DC3_CIS_RE_ACL_STREAM_EARLY_END=ON
-DC3_SAMPLE_CONTROLLER_AUDIO=ON
-DC3_SAMPLE_STREAM_ACL_INTERVAL=240
```

It requires the existing identity/epoch/controller preflight, leased staging,
controller BIS/repeat/stereo/buffered/recycle and I2S prerequisites described in
[component integration](../../docs/integration.md). These four switches alone
are not a complete clean-build preset. A supported source must already be on;
discovery caches BIGInfo before advertising. Connect an LE central to the C3's
printed MAC after its cached-source message. For the tested board on Debian:

```
bluetoothctl
scan le
# Wait until C3-CIS-baseline appears.
scan off
connect 3C:84:27:AF:3D:EA
```

The player requests a300ms ACL interval through standard GAP (240*1.25ms), zero
latency and at least4s supervision timeout. The central must accept it to match
the reported test. That trades control response time for audio radio capacity.
Source can use the nRF's existing stereo USB input; test fixtures used left tone
and right silence. No sender firmware change was needed.

Radio owner copies100byte records into a fixed audio ring. A separate task pairs
by exact39bit payload count, waits a local40ms startup jitter interval, and
renders10ms frames with independent PLC. This delay is experimental local timing,
not a negotiated BAP presentation timestamp. Decoding/I2S never run in controller
callbacks. Final reports must show native lease release plus audio/output cleanup.
The session stops after20seconds; reset to repeat. Current tests still conceal
some unscheduled frames; do not treat selected-packet success as stream loss rate.
Run `tools/check_controller_stream_capture.py CAPTURE` for receipt checks and
`tools/check_controller_audio_pair.py` for host buffer/wrap checks. Logs and raw
vendor frames stay outside the repository. On uncertain retirement, native
ownership remains retained; do not force a restart without analyzing the receipt.


### Optional player output-phase calibration

`-DC3_SAMPLE_I2S_EXTRA_DELAY_US=5000` is a speaker-only+5ms trial adjustment.
It defaults to0 and requires timestamped I2S startup. The broadcast's BASE value
and native ISO timestamps remain intact; PCM playback tags receive the local
trim, including the references used by automatic rate correction. For a40ms
BASE this tests a45ms local playback target while another receiver remains at
its announced target. Source packet format, PCM frame sizes and radio scheduling
are unchanged. The test does not establish the acoustic latency of either device.

The input guard allows0..10000us, but only the+5ms profile has a bounded live
check. That run reached all four existing PCM slots without dropping data;
larger offsets and heavy-loss backpressure require separate qualification.
Keep the default0 for other projects until output timing is measured/calibrated.
