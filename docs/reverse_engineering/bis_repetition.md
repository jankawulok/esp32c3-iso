# BIS repetition and receive recovery

## Standard behavior
[Core6.1 Vol6 PartB4.4.6.6](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/link-layer-specification.html) defines groups of BN subevents. The first IRC groups carry current-event payloads; remaining groups pre-transmit future payloads according to PTO. No receiver acknowledgement controls these repetitions. A later copy of the same payload is not another audio frame.

Our actual Debian fixture advertises BN1,NSE3,IRC3 (20260930_bis_48k155_hci.log). Thus the same payload has three scheduled transmission opportunities. These are repeated PDUs inside the BIS transport, not repeating PCM/LC3 frames in successive SDUs. Host RTN is a request to the controller; BIGInfo describes the actual geometry chosen.

## Implemented and tested
`c3_bis_subevent_payload` is a public-wire/task-side helper mapping an event and1-based subevent to39-bit payload identity and pre-transmission event offset. Validates geometryBN1..7,NSE1..31,integer grouping,IRC bounds and requiredPTO; ignoresPTO if all groups are immediate. No hardware/controller ABI. Fixed work/no heap.

ASan/UBSan tests cover three immediate copies, two-payload bursts, future-event pre-transmissions,39-bit wrap, ignoredPTO and malformed geometry; failure leaves outputs unchanged. C3 build passed. This helper is not yet used by live controller callbacks or live receive deduplication.

Existing planner calculates up to3subevent start times and channels for BN1/IRC=NSE/PTO0. **Live receiver programs only the first subevent of each event** and advances to the next event. Task-side16-bit counter dedup applies to currentBN1 diagnostic only. We do not yet recover a failed first copy by scheduling the second/third copy, nor support pre-transmission buffering. Accepting anIRC3BIG is not evidence of retry support.

## Required receive implementation
- Program repeated subevents at their calculated times/channels while retaining one payload identity; current2ms stop-request and delayed empty-event completion can exceed subevent spacing, so cannot requeue naively from a normal task.
- Record validity from fully qualified baseband status; retain the first valid payload per identity, not the first bytes observed regardless of errors.
- Deliver each SDU once, after ISOAL mapping, using fixed per-channel state; never count repetition as missing/new audio. Pre-transmission requires bounded future-payload storage.
- Deliberately suppress first opportunity in a test source/channel and show a later copy restores the same SDU; normal reception alone cannot establish recovery.
- Stereo uses independent payload/channel bookkeeping but a common SDU reference/presentation time.

Repeated-event programming and validity/ownership are unfinished. No hardware impossibility inferred.

## Later-subevent RF experiment — 2026-09-30
Implemented opt-in `C3_BIS_TEST_SUBEVENT=1..3`, or0 to rotate by event counter. Runtime guard requires selected subevent exists. Existing BN1/IRC=NSE/PTO0 geometry retained. Advance CSA2 state to selected subevent, add exact Sub_Interval offset to arbiter coarse/fine with normalization/wrap, keep BIG anchor/payload counter unchanged. No new ABI/prototypes or PHY settings. Only the owned idle test fixture changed.

Fixed subevent3: source814us spacing;52copied155byte48kLC3frames decoded,0errors/ringdrops,19PLC from gaps;4dumps match source/HCI. Scheduled selection0/0/65 (extra65th insertion remains outside64 accounting); cleanup status0. Estimated observedBIGanchor delay4689..4718HUS fits later reception; exact on-air timing still not independently captured. Decode+PLC batch max8100us and3anchor-to-ready samples>10ms: future rendering requires a separate bounded PLC/decode budget.

Rotating1/2/3: selection22/21/22,63received of64accounted windows,0decode errors/ringdrops,2PLC from counter gaps,4payloaddumps matchsource/HCI;cleanupstatus0. Selected later windows receive valid source payloads, but this selects ONE opportunity per event. **Automatic first-miss -> later-copy recovery is not implemented yet.** Do not report these tests as retry recovery or standards-compliant reception.

Concrete timing obstacle to naive fallback:814us between subevents; rotating test empty deadline request completion max16100HUS/8050us. Current insertion policy also requires2.5ms lead. A stop/wait/task/reinsert path cannot meet this source's spacing. Next: inspect/preprogram scheduler/baseband event descriptors ahead of time or recover native fast receive-window switching, with fixed per-payload duplicate suppression. Missing convenience/ownership work is not evidence of hardware impossibility.

## Queue investigation and corrected fine time — 2026-09-30
Read-only snapshots show all current program records reference the same activity0 backing at EM0x400. Merely submitting three entries cannot freeze three channel configurations. Stock DTM also discarded selected arbiter fine time by zeroing program descriptor+8; guarded forwarding now preserves it, consistent with Sync producer/consumer evidence. Latest rotating test61decoded,4PLC,0errors/drops; all four dumped payloads match source/HCI. No repeatable loss-rate improvement or automatic recovery claim.

Target agreed with user: receive all three opportunities and discard duplicates. First CRC-valid copy wins per BIS and39-bit payload identity; later valid copies are duplicates, not new audio. This requires ownership-safe preprogrammed windows or native fast switching; sequential task stop/reinsert cannot meet814us spacing. Alternate activity storage lifetime/callback completion and validity qualification are the next investigation, not a proven hardware blocker.

## First-valid gate prepared
Fixed caller-owned gate handles current BN1 immediate repetitions, up to three opportunities. Begin once per BIS/39bit identity; invalid CRC cannot mark delivered; later valid copies duplicate. Host sanitizers and C3 build passed. Caller must zero initialize/serialize and supply qualified CRC validity. Not live-integrated: native DTM start/ISR hard-code activity0/global testenv; independent window initialization/retirement is still being recovered.
