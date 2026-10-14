# Receive ISO timestamps

## Semantics and evidence

Bluetooth Core6.1, Vol6 PartG3.2.2 and3.3: an unframed BIS SDU synchronization reference is the BIG reference anchor plus BIG_Sync_Delay. The controller-to-host timestamp represents that reference in a free-running controller clock, in32-bit microseconds. It excludes retransmission arrival delay, task/decoder delay and BASE presentation delay.

Sources: [Core6.1 ISOAL](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/isochronous-adaptation-layer.html), [Core6.0 ISOAL timestamp section](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-60/out/en/low-energy-controller/isochronous-adaptation-layer.html). The pinned IDF `esp_ble_iso_common_api.h` aliases `bt_iso_recv_info`; `ts` is only valid with `ESP_BLE_ISO_FLAGS_TS`.

## Implementation

The admitted unencrypted/unframed BN1/PTO0 profile has one SDU per10ms event. `c3_bis_timing_build` computes the common BIG sync delay including both BISes and Max_PDU airtime. The official relay subtracts BIS spacing when only BIS2 is selected: backend anchors are selected-BIS first anchors. Dual-BIS jobs carry the common BIS1/BIG anchor for both channels. Copy offsets are excluded by job metadata.

A fixed task-owned clock extends controller half-microsecond wrap before conversion to32-bit microseconds. Merely dividing the wrapped controller value is wrong because the controller wrap is not an integral multiple of the public timestamp wrap. Both channels share the extension, allowing equal anchors. Timestamp zero can be valid; use the flag. Sub-microsecond values truncate. Reconfiguration/unbinding resets the session clock epoch. Applications must discard the previous epoch on disconnect.

Valid and scheduled missing SDUs receive timestamps. Backward/out-of-range anchors or ambiguous half-wrap gaps produce no TS flag and leave the clock unchanged. Payload delivery remains available without a valid timestamp. Existing duplicate/sequence admission still precedes metadata delivery. This adds no controller writes, ISR work or allocation; radio and playback buffering are unchanged.

## Validation and limitations

2026-10-14: host tests cover common/repeated anchors,10ms cadence, missing-event gaps, stale rejection without state/output mutation, controller wrap,32-bit timestamp wrap, half-us truncation and exclusion of presentation delay. Target build checks official metadata integration. No flashing or live timestamp qualification was performed.

CONFIRMED: standard formula and API flag semantics, task-side arithmetic and build. LIKELY: supplied corrected scheduler anchors provide useful local synchronization references based on earlier RF timing work. UNKNOWN: absolute timestamp accuracy, long-run live wrap/drift and multi-speaker DAC alignment. This implementation does not establish synchronization between separate devices' numeric clock epochs. Playback must still map each receiver's local timestamps to its local output clock. Framed SDUs, BN>1, PTO>0 and CIS require different formulas and remain unsupported by this path.

The example now accumulates independent channel counters for timestamp presence, sequence-adjusted10ms cadence and maximum jitter. It uses modulo32-bit timestamp subtraction and modulo16-bit sequence subtraction, resets each cadence baseline on connection or absent TS, and prints counters only on BIG stop. The250us advisory threshold is an experiment choice, not a specification tolerance or a stop/ownership gate. This instrumentation is build-verified only; counters have not yet been observed on hardware.
