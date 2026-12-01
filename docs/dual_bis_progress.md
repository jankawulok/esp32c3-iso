# Dual-BIS delivery progress

> [!NOTE]
> **Historical milestone log (2026-10-14)**: Records early two-BIS bring-up when public ISO API admission still allowed only a single BIS. Paired two-BIS `FL`/`FR` public channels, bounded 30 s BAP/ISO playback, and `examples/auracast_speaker` dual-BIS builds with runtime 1-BIS fallback are now integrated; see [`status.md`](status.md) and [`integration.md`](integration.md).

## Asynchronous logging comparison — 2026-10-14

Tested on C3 revision 0.4 in the pinned environment from README, with the existing nRF source. The 45-second test received the first copy of BIS1, the first copy of BIS2, and BIG control. The second LC3 decoder ran in its static task. The scheduler reservation stayed at 9,000 µs; no hardware layouts or registers changed.

Confirmed results:

- SDU worker consumed 4,502 deliveries: 4,488 valid, 14 lost, zero stale deliveries or ring drops.
- Maximum output-ring wait: 1,490 µs, versus 21,696 µs before logging separation.
- Zero PCM queue drops; one startup I2S underrun, which stayed flat.
- BIS2 worker: zero errors or drops, at least 2,644 bytes of free stack; final progress reported 4,387 decoded frames.
- All 4,553 groups and 13,659 native events retired cleanly, with zero bad or unconfirmed receipts.
- Initial acquisition received no packets but retired and retried cleanly. No assert or reset was observed.

The source carried silence for much of the run; both channels produced nonzero PCM near the end. This verifies delivery and lifecycle behavior for that workload. Sustained complex stereo audio, retransmission recovery and long-run stability remain unqualified. The old intermittent radio stall remains open.

## Explicit scheduled BIS labels

Added `bis_index` to component-owned job specs/actions, packet metadata and copied receive records. This is a scheduling label, not a newly decoded on-air field or a controller structure.

- Values 1–31 identify scheduled audio BISes.
- Zero means control or unassigned legacy metadata; it cannot identify an audio stream.
- Single-BIS jobs inherit the selected plan's index.
- The dual-BIS diagnostic labels its jobs BIS1, BIS2 and control respectively.
- Host tests verify that index 32 is rejected without changing the pool, distinct indices survive preparation, and callback actions preserve identity. Existing checks of native program-image bytes still pass.

This prepares multi-channel routing. Public ISO admission still allows one selected BIS. The label is not yet used by public application callbacks and adds no encryption qualification. Host tests and target builds passed; live qualification of this metadata change remains pending. The installed unlimited player predates this change.

## Current playback

The bounded test ended normally, which stopped its audio. The current unlimited single-BIS1 player was restored. Its capture confirmed no time limit, 1,200 decoded frames, zero missing frames or decoder errors, and nonzero PCM. Bounded diagnostics must not be left installed as normal playback firmware.

Next: pass scheduled BIS identity into the fixed task-side delivery router, add independent sequence and recovery state for each BIS, and qualify two public receive channels. Reclaiming scheduler gaps is separate work.
