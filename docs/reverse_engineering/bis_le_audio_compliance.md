## Current correction — 2026-10-04

The older checklist below is historical. Current receiver prequeues all three
copies, decodes live LC3 and tracks receive timing; usable continuous playback
is not yet established. BIG map changes are now observed on the actual source,
while control-subevent reception and map application remain missing. See
[big_control_map.md](big_control_map.md). Native ISO API compatibility follows
stable playback; stereo and I2S are deferred.

# BIS and LE Audio Broadcast Sink compliance work

## Target and reference

User confirmed BIS broadcast reception on2026-09-30. Target BAP Broadcast
Sink with collocated Scan Delegator. Original CIS work remains preserved,
but subsequent priority is BIS/LE Audio interoperability.

BAP1.0.2 adopted2024-10-01 retrieved from official HTML:
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/BAP_v1.0.2/out/en/index-en.html
HTML SHA256bd448384f36c38eeec567f86afd230d6ee43333e4e94bd094acd6d3ed9542e14.
Adopted listing: https://www.bluetooth.com/specifications/specs/basic-audio-profile-1-0-2/
Core6.1 LL/ISOAL references remain in notes/audio_timing.md.
These are implementation requirements, not a conformance/qualification result.

## Requirements versus current evidence

| Area | Status | Evidence or missing work |
|---|---|---|
| Real BIS/LC3 payload and PCM | CONFIRMED experiment | Several bounded64-completion captures; bytes compared to source/HCI; decode succeeds |
| Mandatory16kHz10ms40-byte codec setting | CONFIRMED experiment |62 received decodes+2PLC, zero errors/drops; not a full profile test |
| Mandatory24kHz10ms60-byte codec setting | CONFIRMED experiment |62 received decodes+4PLC, zero errors/drops; not a full profile test |
| Mandatory high-reliability settings | UNKNOWN | RTN is a source/controller recommendation; receiver currently accepts NSE<=3/BN1/IRC=NSE only |
| Broadcast discovery and identity | PARTIAL | Current source found by periodic advertising; Broadcast_ID service-data matching absent |
| BASE/configuration inheritance | MISSING | Codec rate manually selected; BASE parsing, BIS choice, metadata updates absent |
| Persistent periodic/BIG synchronization | MISSING | Diagnostic stock reset drops PA after acquisition; no drift servo or resync |
| Subevents/duplicates/control updates | PARTIAL | First subevent only; fixed channel map; no BIG control channel-map/termination processing |
| CRC/MIC and audio validity | UNKNOWN/PARTIAL | Raw low-error flags and exact byte comparisons; complete status semantics not recovered |
| ISOAL | PARTIAL | One unframed SDU/PDU only; no complete validity/flush/loss lifecycle or SDU reference |
| Presentation scheduling | MISSING | Estimated anchors and processing latency observed; no common playback deadline or BASE delay |
| PACS server | MISSING | Existing test GATT service is unrelated |
| Scan Delegator/BASS server | MISSING | Required collocated role; no assistant control point/receive states |
| Rendering | MISSING | PCM RAM only; no timedI2S/DMA/output-delay accounting |
| Encryption/Broadcast_Code | UNSUPPORTED | Encrypted BIGInfo explicitly rejected; Core/profile support requirements need complete ICS review |
| Robust cleanup | PARTIAL |50ms settling passes; immediate TestEnd race unresolved; event65 starts |
| Controller normal BLE coexistence | UNPROVEN for BIS | Current test owns idle controller and resets it; no ACL/BASS service while streaming |
| SIG conformance testing | NOT PERFORMED | Need role ICS/test-suite matrix and actual interoperability testing |

## Verified profile requirements affecting the plan

BAP1.0.2 sections3.1/3.2 require Scan Delegator support alongside Broadcast Sink,
with PACS server for sink and BASS server for delegator. ASCS is a unicast role
service, so it is not our immediate broadcast requirement. Section6.3 Table6.4
requires sink support for16kHz/40-byte and24kHz/60-byte10ms configurations,
including the corresponding low-latency and high-reliability settings. Source
RTN values are recommendations, not an exact mandated subevent count.

Section3.7.2.2 BASE has group presentation delay, subgroup codec/config/metadata,
and BIS-specific overrides. Validate all lengths/indices and inheritance.
Across all subgroups, each BIS index is unique and total Num_BIS must agree
with BIGInfo. Unknown codecs/settings must not be decoded with our hard-coded
legacy48kHz configuration. Metadata updates and source disable must be handled.

## Implementation order

1. Mandatory codec/frame profiles in existing fixed64-byte/480-sample buffers.
2. Task-side bounded BASE/Broadcast_ID parsing and unsupported-setting handling;
   source fixture must publish matching BASE, not just a raw kernelBIG.
3. Rework diagnostic RX ownership for sustained scheduling, periodic sync,
   subevent/control listening, channel-map/termination and clock drift.
4. Complete restricted unframed ISOAL validity/loss and SDU reference timestamps.
5. Fixed presentation/PCM queue and timedI2S; apply advertised common delay.
6. Minimal PACS/BASS and Scan Delegator state machines, plus their required
   ACL coexistence/advertising/security behavior. Use NimBLE public APIs.
7. Add encryptedBIG/reconfiguration where required by selected ICS; validate
   against independent complete LE Audio source/assistant and test suites.

Do not advertise unsupported ISO controller features merely to pass discovery.
Keep raw controller ABI work in this component; no guessed state layouts.
Build/test each stage; defer broad stress runs, not essential safety checks.

## BASE parser increment — 2026-09-30

`c3_base.c` / `include/c3_base.h`: task-only, allocation-free BASE selection API.
Public wire references: [BAP 1.0.2](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/BAP_v1.0.2/out/en/index-en.html), section 3.7.2.2, and [Assigned Numbers](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Assigned_Numbers/out/en/index-en.html), section 6.12.5.

CONFIRMED by host sanitizer tests: bounds checking, subgroup inheritance with BIS overrides, unique BIS indices, total BIS count agreement with caller-supplied BIGInfo, complete-input consumption, and output unchanged on failure. Selects mono LC3 10 ms with one block per SDU: 16 kHz/40 bytes or 24 kHz/60 bytes. Absent frame-block count defaults to one. Unknown codec configuration types reject selection conservatively; metadata LTV boundaries are checked but metadata semantics are not interpreted. Codec identity must be standard LC3 with zero company/vendor fields. This is a supported-subset selector, not a complete BASE conformance validator.

NOT INTEGRATED: periodic advertising reassembly, Basic Audio Announcement UUID extraction, Broadcast_ID discovery, decoder auto-configuration, and presentation scheduling. Current live source does not advertise BASE. Parser success alone does not prove source interoperability.

### AdvData integration and quality target
Task-side periodic report inspection now calls `c3_base_find_ad` for UUID0x1851, then the subset selector using cached BIGInfo.Num_BIS. Fixed report copies192bytes; only complete, untruncated copies parsed. This is inspection, not decoder auto-selection or advertising fragment assembly. Host sanitizers and IDF build passed; no live announcement test yet.

User requests higher quality audio: target optional BAP48_2 /48_4 /48_6 mono10ms profiles (100/120/155 bytes), retaining mandatory16k/24k. Fixed RX and decoder frame bounds currently64bytes. No claim of high-quality reception yet. Standard references remain BAP1.0.2 codec table and Assigned Numbers; LC3 is lossy. Stereo, timed DAC playback and subjective/objective audio quality verification remain separate work.

### Live BASE selection proven — 2026-09-30
Diagnostic option BIS_BASE_REQUIRED now waits for a matching BASE/ BIGInfo pair before handoff and opens LC3 at the announced rate. Debian helper updates active kernel-owned periodic AdvData with one LC3 subgroup and BIS1. Live24k/60 test decoded60frames with0errors and8PLC;4logged payloads match source/HCI; cleanup confirmed. Presentation delay40000us was discovered but is not yet used for rendering. Live BASE-driven codec selection is CONFIRMED for this fixture. Extended Broadcast_ID announcement and choosing among sources remain missing.

### Higher quality codec receive milestone — 2026-09-30
48kHz mono10msLC3 BASE profiles100/120/155bytes now accepted and live-tested. Decoder errors0 in all;155-byte run delivered64/64scheduled packets with0ringdrops/losses. Native pool reported272bytes; copying capped155 with no pool modification. Standard48kQoS remains UNKNOWN: experimental unframedRTN2 source differs from framed/RTN5 preset. No continuous playback or stereo claim. Next: sustained event lifecycle, framed ISOAL/QoS, and presentation/I2S.
