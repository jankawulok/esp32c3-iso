# Status and remaining work

As of 2026-10-14: single selected BIS playback works, including selection of BIS2 from a two-BIS BIG. Three copies and common BIG control are handled in the qualified single-BIS profile.

Two-BIS diagnostic: first copies of BIS1/BIS2 and common control use independent activity records. Both LC3 channels decode, but only BIS1 reaches playback/public channel callbacks. A static eight-frame worker ring moves the second decoder out of the radio owner task. Thirty-second runs retired cleanly. An earlier intermittent radio stall remains unresolved.

An 8.6 ms scheduler reservation passed bounded two-BIS queue retirement, compared with the normal 9 ms reservation. It showed more lost SDUs (74 vs34 in the preceding run), so it is not a production default. PCM drops/underruns also remain in the dual-channel diagnostic. Logs and firmware are intentionally not included.

Remaining priorities:

1. Separate remaining backend startup orchestration from the player.
2. Resolve delivery/PCM pressure and intermittent radio retirement stall.
3. Qualify both-BIS retransmission recovery, public two-channel delivery and stereo playback.
4. Implement ISO timestamps, timing metadata and bounded SDU delivery delay.
5. Narrow independent reservations and qualify ACL/control coexistence.
6. Qualify encrypted/framed broadcasts and broader transmitter profiles; current public admission remains restricted.
7. CIS establishment/receive and full official API compatibility remain later work.

## Delivery observations, 2026-10-14

Added an advisory task-only SDU queue observer: input/output depths and drops, plus maximum output-ring residence in controller half-microseconds. A producer timestamp is published with each delivery; the consumer updates an atomic maximum after copying it. This measures task delivery wait, not DAC latency or an official ISO timestamp.

The relocated normal single-BIS1 player built and ran for a 25-second capture: final progress 2,194 decoded frames, seven missing frames, zero decoder errors, zero PCM queue drops, two I2S underruns (including startup). Maximum observed output-ring wait was 21,696 microseconds; input/output ring drop counters remained zero. No observed assert/reset. Serial was closed; this new-repository image remains installed.

CONFIRMED: delivery wait can exceed one audio frame without ring overflow. UNKNOWN: whether synchronous progress logging, decoding load or another task causes the maximum. Next isolate logging/load and record delivery residence alongside stale-SDU/PCM events. Do not attribute the delay to RF or change radio windows based on this counter alone.

The [CIS assessment](cis_feasibility.md) separates reusable BIS infrastructure from the unproven ACL coexistence and timed response paths.

## Output-ring consumer fix, 2026-10-14

The receive owner previously formatted and wrote all periodic progress messages synchronously inside `rx_loop_stop`, after its SDU drain. These writes could hold the output-ring consumer up while the higher-priority SDU worker continued publishing deliveries.

Replaced these live progress writes with a four-record static SPSC snapshot ring. A static 3,072-byte, priority-1 logger task formats/writes the copied counters. The owner only copies a bounded record and notifies the logger; a full diagnostics ring drops a summary rather than blocking audio. Codec, radio timing, SDU delay, PCM buffers and I2S settings are unchanged. Advisory snapshots never authorize ownership changes or restart.

CONFIRMED: target build and fourteen host suites passed. The 55-second live capture had no missing frames or decode errors in its final progress, no PCM or SDU ring drops, and one startup I2S underrun that stayed flat. Output wait maximum was8,741us at the first progress report and stayed flat, compared with21,696us in the prior synchronous-logging run. No observed assert/reset. The new image remains installed; capture is outside Git.

LIKELY: synchronous progress logging caused the previously observed steady-state delivery stall. This test supports that diagnosis but is not a controlled RF loss comparison. Residual startup wait below one frame is separate from the removed periodic blocking. Simultaneous two-BIS and long-run qualification remain outstanding.

## Dual-BIS logging retest and identity metadata

The bounded 45-second dual-BIS test delivered 4,488 valid SDUs and 14 losses, with zero stale deliveries. Maximum output-ring wait was 1,490 µs. PCM and ring drops were zero; all 13,659 native events retired cleanly. This extends the logging fix to both BISes for the tested workload. The source carried silence for much of the run, so sustained complex stereo audio remains unqualified.

Added component-owned BIS identity metadata, with host tests for validation and preservation. The public API still admits one BIS. See [details](dual_bis_progress.md). Unlimited playback is restored; the metadata-only change has not been flashed.
