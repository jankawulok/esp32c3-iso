# CIS after the BIS work

## Assessment

A minimal peripheral CIS receiver remains a substantial controller project, not a small public-API adapter. BIS proves that this C3 can receive ISO-shaped packets using our recovered generic BLE scheduling path. It does not prove the complete CIS exchange or concurrent ACL ownership.

The Bluetooth SIG describes CIS as an acknowledged exchange: within a subevent the Central transmits and the Peripheral responds. Therefore unidirectional audio still requires a return link-layer response; it is not an RX-only radio implementation. See the [LE primer](https://www.bluetooth.com/bluetooth-le-primer/) and [Core 6.1 Link Layer specification](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/link-layer-specification.html).

## Reuse and gaps

| Area | Reusable evidence/code | CIS work remaining |
|---|---|---|
| Radio scheduling | Controller clock, anchors, static job ownership, queue retirement, receive descriptors | Independent ACL/CIS contexts and collision handling without the BIS reset/handoff |
| Packet reception | Access address/CRC programming, 2M RX, fixed payload records | CIS header/sequence interpretation integrated with real descriptor metadata |
| Channel selection | CSA2 primitives and event/subevent state | Apply and qualify the CIS-specific channel evolution; do not reuse BIS state unchanged |
| Control procedures | CIS request/PDU parsers, procedure model, LLCP observation/rejection evidence | Live request/response/indication/termination dispatcher and instant handling |
| Responses | Stock controller TX infrastructure is available | Recover and qualify CIS response programming and RX-to-TX timing; no successful CIS response demonstrated |
| SDU delivery | Static SDU queues, callbacks, loss accounting, LC3 task path | CIS retransmission/flush state and standards-correct ISOAL/timestamps |
| API | Official ISO types and restricted BIS common API | Real CIS server/channel admission, callbacks and lifecycle; current functions remain unsupported |

## First decisive experiment

Preserve one ACL and schedule one separately owned receive event; then demonstrate a correctly timed, independently addressed return packet between two controlled devices. Use recorded native queue receipts and over-the-air evidence. Only after this passes should we accept a live CIS request.

This separates missing software from a possible baseband limitation. Precise CIS RX/TX turnaround is still UNKNOWN on the reconstructed path. H4 code is a reference for behavior and call chains, not proof that its register layouts or native ISO mode work on C3.

## Difficulty

- Parsers, fixed state and public API glue: comparatively straightforward, with useful existing models.
- ACL coexistence and native job lifecycle: difficult; the current BIS path requires ACL idle and reset/handoff.
- CIS responses, tight turnaround and retransmission state: highest uncertainty and the hardware go/no-go checkpoint.
- Stable standards-compatible operation: requires live central interoperability and deliberate loss/timing tests after the first exchange succeeds.

A calendar estimate before the return-packet/coexistence experiment would be speculative. The previous BIS work removes much of the receive-path discovery, but the most difficult CIS-specific behavior has not yet been demonstrated. No percentage of CIS completion is implied by BIS playback.
