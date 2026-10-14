# C3/H4 baseband interface: functional correspondence

## Source availability and scope

Inspected local public ESP-IDF H4 integration source `components/bt/controller/esp32h4/bt.c`, H4 library README/NOTICE, and recovered instruction/decompiler evidence. Public integration source handles controller lifecycle; the lower radio/controller implementation used here is in `libble_app.a`, not available as its original C source in this checkout. Ghidra output is recovered code with inferred types, not authoritative original source.

IDF fff9895c82d744c7237be8847347bdd1b07c6643. C3 controller archive SHA256 2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7; H4 archive SHA256 1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6. No H4 hardware attached. This step is static analysis; no new flash, RF or register mutation. Installed C3 image remains 1a7a559d73125ed68ec6c2d0e84b00545743c2793e934c058bfb03831dc43152.

## Two interfaces, not only register writes

CONFIRMED C3: MMIO controls/status/interrupt queue in the 0x60031xxx region, plus mapper-based exchange-memory activity records (selector 0x400, stride 90), RX descriptors (selector 0x1000, stride 20) and payload buffers. A mapped record is not interchangeable with a control register: firmware stages event parameters there and native programming/interrupt paths manage ownership. +70 is a record offset, not a chip-wide MMIO address.

CONFIRMED H4: inspected code writes MMIO controls at 0x600c1870/1878/187c, and constructs linked radio/scheduled records with low-20-bit references. Binary assertion paths include `controller/src/linkedListMode/ble_lll_sync.c`; this corroborates the observed record-link programming. Exact physical memory reference translation remains partly unknown.

## Functional map

| Function | C3 evidence | H4 evidence | Reuse decision |
|---|---|---|---|
| AuxPtr fields | Native calculator consumes channel/offset/PHY and timestamp | 43.o Id6Ut... parser extracts channel, accuracy, 30/300-us offset, PHY | Shared protocol values; parser/calculation concepts reusable |
| Channel programming | Activity +22 normal c000, software follow-up 4000 OR channel; +38 packs channel above bit 9 | 68.o mdQ... scheduled +24 bits 8..14 receive output of channel-encoding helper | Translate logical channel through each native producer; encoding is different |
| PHY staging | Activity +4 = 1000 OR (PHY<<4) OR (PHY<<2) in sync insertion | Separate scheduled/radio controls, including PHY-shaped high bits in 68.o DqFt... | Same input concept; raw encoding correspondence incomplete |
| Receive window | Activity +26 short (w+37)/2, otherwise ceil(w/625) OR 8000 | mdQ... +44 value, +46 format 000f for nonzero w<ffff; otherwise 001f and value w>>1; zero writes word 1 | Confirmed different format; do not copy numeric values |
| Event start/end | Environment coarse/fine fields and duration enter native programmer; activity +32 duration-derived value | mdQ... +64/+68 converted start/end and scheduler call jVs... | Reuse scheduling sequence, not record layout/time encoding |
| Packet data references | Mapped RX descriptor plus translated payload reference | Radio-record +0/+8 low-20-bit links from +108/+104 | Ownership/reference representation differs; no pointer transplant |
| Completion/status | Native IRQ queue, RX bitmap04/end20; +70 becomes 5 before dispatcher | Linked records and separate completion functions | No qualified H4 counterpart to C3 +70 yet |

H4 window encoding is instruction-confirmed at mdQ... +0x112..0x120 and +0x206 onward (evidence/20260930_h4_aux_68.dis), with decompiler in evidence/20260930_ghidra_aux_h4_sync.c. C3 producer evidence: evidence/20261001_sync_window_producers.dis. Other rows reference h4_radio_aux_controls.md and existing 68.o/54.o exports; exact semantic names remain provisional where noted.

## Steering strategy

1. Retain a logical event request (anchor, PHY, channel, window, packet references), then use C3-native producers to encode it. This is already partly implemented by the bounded BIS adapter; it is not a request to write H4 records on C3.
2. For AUX, qualify the C3-native calculator and insertion path together. Calculator output is already shadow-validated; insertion consumes state and schedules, so it requires controller serialization and event ownership before execution.
3. Recover the active-event release/reload mechanism. The measured native EOF is too late for the currently calculated narrow AUX start window. Merely inserting after EOF or copying a channel cannot solve that timing constraint.
4. Compare H4 completion and linked-record ownership to C3 mode/status producers by data flow. Find a counterpart through callers/consumers, not address deltas or equal bit masks.
5. Test a single bounded parameter change only after its native encoding, write timing, and ownership are supported. Current probes do not randomly poke memory; mutation options remain OFF.

UNKNOWN: shared silicon register semantics, dormant ISO hardware, exact +70 meaning, and whether C3 has a qualified early release/reload path for this AUX scenario. Different record encodings establish a software-interface difference, not proof of missing physical capability.


## Instruction and timing validation — 2026-10-01

CONFIRMED H4 window branches against relocatable instructions, not only Ghidra types: mdQ... +112 loads fffe, +116 branches for unsigned w>fffe; +11a..120 stores format15 at +46 and value at +44. +206..210 shifts w right1 and stores format31/value. +200..202 writes word1 for zero. Thus documented w<ffff versus w>=ffff boundary is correct. Time units and hardware interpretation of these formats remain UNKNOWN; the branch data flow is confirmed.

C3 latest captured calculated AUX start→source8 entry delays: 114.5,114,113.5 us; calculated start→scheduler-end entry:156.5,156,155.5 us. Calculated receive window is126HUS=63us. Evidence evidence/20261001_irq70_large_serial.log, programs4..6. This supports the narrow claim that inserting at the observed native completion cannot meet that same calculated window. It does NOT rule out a different qualified hardware reload/autonomous follow-up mechanism or prove physical packet arrival time. Pre-entry interrupt-service latency remains unmeasured.

Scope correction: “same kinds of inputs” means logical protocol/event parameters, not identical physical values, units, field boundaries, or baseband capability. H4's linked records and C3's exchange-memory activity records are different inspected interfaces. Equivalent behavior needs explicit translation through each native producer. No address-delta or raw-value transplant is justified.

No new firmware changes/tests in this validation; existing installed image and prior regression unchanged. Next concrete comparison: recover H4 linked-record completion/next-record selection, then seek a C3 producer/consumer with that role. +70 alone cannot steer an event until its meaning is qualified.


## H4 completion-node ownership — 2026-10-01

CONFIRMED producer 68.o h4Sje... +9a stores a node at radio-object +100, installs jKY... at node +84 and oof... at +88 (relocations +96/+9c and +a2/+a6). Earlier node +4 receives low20bits of a separately allocated buffer. Completion callback jKY... +94..b0 reads old object+100, packs it into completed node word0 low20bits while preserving upper12, then writes completed node to object+100. This is callback-time software list insertion/recycling. Later callback paths invoke scheduling preparation, including mdQ...; that function submits through jVs... and clears object+100 when its result is zero. Exact result semantics and complete allocator/queue contracts remain UNKNOWN.

This narrows interpretation of object+100: it participates in node ownership/reuse, not a proven hardware auto-next pointer. Object+104/+108 references packed into radio fields by YVjt... remain separate audit targets. Do not equate every low20bit reference with hardware autonomous chaining. Evidence: existing evidence/20260930_h4_aux_68.dis (constructor and jKY sections) and recovered evidence/20260930_ghidra_aux_h4_sync.c. No H4 board/test, no new C3 flash or state changes.
