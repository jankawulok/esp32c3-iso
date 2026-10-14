# Counter join and shutdown producer drain — 2026-10-04

Implemented/tested2026-10-03; documentation completed after interruption.
IDFfff9895c82d744c7237be8847347bdd1b07c6643,C3rev0.4/controller51d9dfd,
DebianMT7925/BlueZ5.82.750usdeadline/780usoccupancy, experimentaltrim12us;
three-slot completion traceON, absolute sender/prefill2, unique155byte48kHzLC3.

## Counter join

CONFIRMED: same component BIS counter now latched in EOF ring and verified
across three slots. Task-only4096-entryuint16 table (8192bytes),8counter prefix,
explicit out-of-range count, no overwrite/allocation. Joins completion masks,
raw descriptor presence/error/empty masks and emitted SDU valid/lost state.
ISR addition only a counter field copy. Diagnostic is optional with trace.
Records/logs have opaque raw error labels; an absent exposed descriptor does
not prove the sender transmitted nothing or rule out hardware rejection.

First30s:2772valid/229lost of3001(7.63%), all229lost counters match burst records.
224no exposed descriptor,4raw-error descriptor,1copied packet beforeSDUloss.
All3001nativegroups and9003retirements complete; no drops/conflicts/outside,
no asserts/ownership failures/codec errors. Copied-but-lost counter3542 is final
nativegroup. Imagebb4c5479976908fdc38d6f4cde85e28e012b623850b23b91d09c6dfc1b6b18f1.

## Shutdown fix

CONFIRMED source: owned shutdown previously waits10ms without draining copied
packets, then issues/waitsHCIend, then finally drains. SDUdeadline8ms can expire
while final payload waits in producer ring. Now retain250ms absolute ownership
wait bound, drain descriptors/completion/SDU output during wait, poll1ms, drain
again immediately on receipt even if wait loop skipped. No callback/PHY/MMIO
change; retain timeout ownership and existing stopped-worker contract.

Post-fix30s:2860valid/142lost of3002emitted(4.73%), zero decoder errors. Join
matches all142losses/burst counters:133no exposed descriptor,9raw-error,
0copied-before-loss.3003nativegroups/9009retirements; one completed group lacks
emittedSDU and remains separately accounted, not silently counted valid/lost.
No incomplete/conflicting/outside joins, no trace/RX/SDU drops, pending0;
SDUlate3/stale0, max decode5671us, max deadline lateness999us. No assert/reset/
watchdog observed; clean stop/decoderclose. Different acquisition prevents
claiming entire7.63→4.73% reduction caused by shutdown fix. CONFIRMED fixed
shutdown starvation mechanism and no copied-frame emitted loss in this run;
whole-session reuse and stable playback still unfinished.
Installed imagea7127c212c0ac0b747cce7afa9783c499e3fd540c80ea77d090c0391b0f6181b.

## Prior CRC evidence cross-check

Earlier controlled nRF CRCINIT555555→555554 changed DTM status0040→0048,
11167accepted→0; descriptor+2bit3 CRCfailure CONFIRMED in that DTM path
(notes/dtm_rx_probe.md). All current exposed errors are low nibble8. CRCfailure
meaning LIKELY for altered BIS mode, not independently requalified here. Earlier
blanket statements that status semantics are entirely unknown are too broad;
keep mode-specific confidence and raw logging. Other bits/MIC UNKNOWN.

Build/flash/live checks passed both images; Python analyzer syntax checked;
ELFnm confirms join8192bytes. Source stopped, serial closed. Evidence:
20261003_counter_join_{live.log,analysis.json} and20261003_final_handoff_*.

## Next

Primary unexplained loss occurs before exposed descriptor copying. Assess
acquisition/receive-enable timing and sender channel-map changes. Receiver
currently freezes acquired map and lacks BIGcontrol map-update handling; this
is an actual missing feature, not proven cause of current losses. Compare fresh
BIGInfo observations while keeping the same source BIG alive before modifying
baseband controls. Native API/I2S deferred.
