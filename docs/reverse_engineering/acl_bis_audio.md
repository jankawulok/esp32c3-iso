# Bounded audio playback with a connected ACL

## Result

**CONFIRMED for one 20-second mono test:** the C3 received and decoded BIS1,
played PCM through I2S, and kept a Mac ACL connection serving GATT reads.
This is an experimental path, not the normal official ISO/BAP receiver mode.

Test image SHA256:
`af1c052c0278d472c1706ae467da7d267eb31fd59c13a7dcc03355e8242d4c2b`.
Same pinned IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller compile
`51d9dfd` / archive hash in README, ESP32-C3 revision 0.4.

- nRF source: two unencrypted BIS, 48 kHz, 100-byte LC3 frames, 10 ms ISO interval,
  BN=1, NSE=IRC=3, PTO=0, 2M PHY. Only BIS1 was selected and played as mono.
- Mac ACL negotiated 30 ms, zero peripheral latency, 4 s supervision timeout.
  The diagnostic requests 30 ms through the normal NimBLE GAP API.
- 1,999 receive opportunities, 1,999 valid 100-byte packets, zero failed selected
  opportunities. One skipped ISO frame was concealed (2,000 decoded frames total).
- Clock tracker accepted 1,999 observations, rejected zero; final accumulated
  correction was -1,077 HUS. Timestamp interpretation is the existing qualified
  descriptor decoder, not a new ABI.
- Zero LC3 errors, PCM drops or stale frames. I2S reported two empty-queue silence
  writes, zero driver errors. Their exact occurrence times were not recorded.
- Worker stopped, backing constructor fields restored, native queue retired,
  timer stopped/deleted, allocation lease released. No radio fault observed.
- Mac completed 148 GATT reads of 255 bytes over 28 seconds and remained connected
  through the final read, including after the 20-second audio session ended.
- No observed assert, watchdog, unexpected reset or unrequested ACL disconnect.

This is not a long-run or audio-quality qualification. PLC includes intentionally
unscheduled ISO events as well as missed selected opportunities; those counters
must not be confused. One skipped frame in this run does not establish a steady
loss percentage.

## Implementation

`C3_CIS_RE_ACL_BIS_AUDIO_PROBE` defaults OFF and requires the single-event
experimental path, LC3 and I2S. Acquisition and controller reset happen before
ACL connects. The diagnostic source uses a known fixed mono48k/100-byte codec
profile; it is not general BASE negotiation or encrypted stream reception.

The component retains the constructor-only allocation lease and one GPTimer for
the complete bounded session. Each opportunity still requires a fresh ACL timing
snapshot, guarded placement, exact programmer token/arbiter ownership, owned
end request, native queue retirement and backing restoration. Only the existing
constructor store set is modified. A miss produces a missing-frame record;
ambiguous ownership/retirement stops the experiment and retains ownership.

The radio task (priority8, below the stock BLE controller) copies payloads into a
fixed 32-entry SPSC ring. The decoder task (priority5) detects event-counter gaps,
uses LC3 PLC, and supplies mono PCM to the existing priority6 I2S writer. PCM
availability is checked before push with bounded task backpressure, preventing
burst losses without blocking radio callbacks. Decoder/driver allocation happens
at setup; no component packet-path or callback allocation was added. Vendor
codec allocation behavior retains the existing adapter's qualification limits.
Callbacks/ISRs do not decode or log. Radio progress logs run in the task.

## Findings that made the test possible

### Pending ACL anchor is not the preceding ACL anchor

**CONFIRMED bug:** the first gap test considered only positive offsets after the
native snapshot's scheduled anchor. The scheduler often already points to the
next ACL event. BIS frames before that next event were rejected even when safely
after the preceding event. At a 30 ms ACL interval this selected about one frame
in three, causing excessive PLC despite successful selected receptions.

The pure gap helper now also permits the single preceding interval. It checks
both boundaries with the same 1.25 ms guards and 1.5 ms reservation; it does not
extrapolate arbitrary old/future slots or reduce guard times. Caller separately
checks fresh identity, programmer ownership and publication lead. Host cases
cover both representations of the same gap, previous busy time, next-event guard,
out-of-range projections and integer extremes. The corrected hardware run reached
approximately 100 receive opportunities per second.

### Opaque halfword +86 changes in both directions

**CONFIRMED observation:** earlier single-packet runs saw 0000 -> 0100. The first
persistent run later observed 0100 -> 0000 after confirmed native retirement and
stopped conservatively. Its meaning remains **UNKNOWN**. The verifier now preserves
either observed value, without writing the halfword or assigning semantics to
its bits; all other unexpected tail changes still stop the experiment.

### Transport maximum differs from codec frame length

The first audio attempt refused the source before publication because it required
`max_sdu == 100`. Actual BIGInfo permits 251 bytes while BASE selects 100-byte LC3
frames. The diagnostic now admits the transport capacity and checks actual
received frame length separately. This does not broaden codec/profile support.

## Earlier runs and remaining work

- First persistent run at 11.25 ms ACL stopped after approximately 4.8 seconds on
  opaque+86 verification. It decoded audio but had PCM burst drops. No assertion
  or ACL failure was observed; the retained lease was not reused.
- With preserved opaque values and PCM backpressure, an initial 30 ms run completed
  cleanly but decoded 666 valid frames plus 1,333 PLC frames because of the pending
  anchor bug. Zero PCM drops. This is superseded by the corrected result above.

Remaining: integrate the persistent scheduling/SDU path into the reusable ISO
backend; negotiate normal profiles; qualify longer runs and other ACL intervals;
add two-BIS/stereo coexistence and copy recovery; maintain channel-map/control
updates and stream restart/termination. The normal player still requires ACL idle.

## Longer-run limitation discovered later

A120-second follow-up kept ACL/resource handling healthy but exposed many
phase-dependent scheduling skips. A250us guard experiment then asserted in the
controller; that setting was removed. The geometry remains at1.25ms. Therefore
the20-second result above is a bounded demonstration, not stable playback across
all ACL/BIS phases. [Counts, failure attribution and next read-only trace](acl_bis_guard_failure.md).
