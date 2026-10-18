# ACL identity and allocator-only coexistence probes

2026-10-18. Pinned IDF/controller/ROM from README; ESP32-C3rev0.4,
SDK activity count9. These experiments never insert BIS alongside an ACL.

## Recovered evidence

| Classification | Evidence | Finding |
| --- | --- | --- |
| CONFIRMED | ROM4001c8f2..920, r_lld_con_event_counter_get | Input indexes lld_con_env by4; null returns0; nonnull reads halfword+124. |
| CONFIRMED | Archive con_start +0x38/+0x88; ROM4001b684/4001b6e2 | Incoming native ID is saved in s3 and stored at environment byte142. |
| CONFIRMED | Archive con_start +0x20e..0x212 | Activity backing stride90 multiplied by incoming ID. |
| CONFIRMED | Archive con_start +0x2d6..0x314; ROM4001b942..964 | Rejects ID outside low5bits, maps selector0x400, stores exactly0x0800 OR ID into backing halfword+2. |
| UNKNOWN | Meaning of0x0800 | Its presence in the native ACL binding is confirmed; no semantic label assigned. |
| DISPROVEN | Initial whole-halfword equality check | Raw ACL record ID is not simply equal to the public handle; first proposal correctly refused0802 until native stores were recovered. |

The capture reads manager state via the existing recovered snapshot helper,
all ten LLD pointer slots, the selected environment counter/self-ID and raw
backing control/PHY/window/ID. Scheduler observations use the already recovered
arbiter words0/8/12 and program queue consumer/producer/count256/257/258,
head valid12, callback4 and context8. No native C structure is declared.

It checks the configured pool bound BEFORE calling the native EMI mapper
(invalid native offsets can assert), validates memory ranges, and captures CPU
owned state in a short critical section. Raw CPU cycles are diagnostic values,
not a worst-case timing guarantee. Hardware may still update backing fields;
this snapshot is not a reservation. Fixed records go through the existing
16-entry ring; a normal task logs snapshots once per second. No allocation or
logging occurs inside the critical section or controller callbacks.

## Live identity and stopped advertising

CONFIRMED first connection, after bounded BIS retired cleanly:
C3 public handle2, sole LLD mask004, mapped record raw ID0802,
manager states6/1/9/0/0/0/0/0/0 (count9). The counter advanced6->384
across186 samples. Current fixed BIS map2,3,8,4,5,6,7 overlaps the ACL.
It must not be admitted merely because idle record1 was preserved earlier.

CONFIRMED second image: public ble_gap_ext_adv_remove(0), called after the
advertiser has stopped on connection, returned0. Slot1 changed1->0 while the
same ACL remained active at2. Snapshot self-ID byte142=2, backing0802,
manager states6/0/9/0/0/0/0/0/0. Counter9->362 across173 samples.
The pure planner then proposed1,3,4,5,6,7,8, mask1fa. This map was NOT
installed on the radio. Manager raw9 is the observed established connection
state in this fixture, not a universal semantic definition of all state values.

The planner excludes template0, every live LLD bit and every nonzero manager
state. It requires exactly one matching LLD/self-ID/native ACL binding and
leaves output untouched on failure. Host tests compose this proposal with the
actual seven-job preparation/program-byte24/RX-identity/retirement model,
including rejection of RX claims for the ACL ID. This proves model composition,
not native radio ownership or concurrent operation.

## Allocator-only freeze

Default-OFF ACL_ALLOC_FREEZE_PROBE waits about1s after connection, then freezes
new allocations through the already wrapped IP+1196 for30 sampler periods
(about3s). It does not arm HCI RX admission, claim BIS backing or insert events.
It accepts only the observed stopped-scan0/raw6, one ACL/raw9, other states0
shape, with seven proposed free records and no lld_test_env or lld_scan_env.
Raw manager6 alone is not proof of stopped scanning. Two fresh identity
snapshots bracket the existing sequentially consistent in-flight/CAS protocol;
identity or state changes roll the freeze back. Unknown allocator bypasses
remain outside this qualification.

Probe mode and owner metadata are atomic. Release clears owner/mode BEFORE
publishing active_count0, so another fixed task's newly acquired ownership
cannot be overwritten by the previous release. Probe release is separate from
radio release: a probe cannot claim a native radio-retirement receipt. Wrong
owner, ISR, failed second observation, in-flight allocator and occupied test
state are covered by host tests. Failures retain or refuse ownership explicitly.

CONFIRMED two live runs: active_count9 while ACL counters advanced, then
state2/released with active_count0; connection stayed up until requested peer
disconnect. Counter ranges9->300 and4->145, all advancing. Blocked allocation
attempts0: live denial under competing allocation has NOT been exercised;
denial behavior is host-tested. Probe sampler minimum free stack1316bytes of
2048; logger minimum1184 of2048. All observed snapshots/rings had dropped0.

An optional GATT read was NOT qualified: first the serial-session transition
caused USB_UART_CHIP_RESET before advertising; after synchronizing with clean
BIS retirement the read ran before BlueZ characteristic discovery completed
and returned No attribute selected. Neither failure is evidence of GATT data
support under the freeze. No controller panic/assert/watchdog was observed.

## Configuration and next steps

ACL_IDENTITY_PROBE additionally makes the test player remove its stopped
advertising set and suppress automatic PA restart on connection, isolating one
normal ACL. Initial bounded BIS discovery/reception is unchanged. The freeze
probe adds a fixed sampler stack budget2048 instead of1152bytes. Both options
default OFF and are disabled in the final continuous playback image.

Next implement a fresh, guarded explicit backing map and an ACL-aware radio
admission/retirement proof. Current all-link-idle guards remain. The idle
record1 witness cannot validate an advancing live ACL. Radio retirement must
account for the ACL legitimately remaining scheduled/active rather than require
that all controller work disappear. Nine-ms reservations, collisions, RMA/PHY
helper scope and simultaneous ACL/BIS timing still need qualification.


## 2026-10-18 — Scope RX end requests to the owned queue head

The end-request all-link-idle loop was independent of the already recovered
active arbiter + matching native queue callback/token proof. Optional OWNED_END
now revalidates those observations at the actual bit26 request boundary.
It additionally checks outstanding1..16, current generation, event, QUEUED
state and native-pending receipt. The final recheck/fresh mode read/write run
under the existing local producer lock, with duplicate-event and changed-count
refusal. Native queue offsets, mode register and bit26 are unchanged.

The predicate is pure component data, not a native ABI struct. The backend
captures values through recovered byte offsets. Its IRAM placement and two
bounded ACL-idle sessions are qualified (see validation.md). This is not a
proof of hardware ownership with interleaved ACL descriptors: live overlap,
RF/RMA/PTI effects and other admission/start/retirement gates remain UNKNOWN.

ROM4002ff2e remove was rechecked:4002ff54..5c compares active+8 with the
supplied object and clears exactly that word on match;4002ff64 returns without
pending-list removal for nonzero mode when it does not match. Thus return0
alone is not a retirement receipt. Preserve the existing observed matching
object→zero transition and independently verified queue retirement. A future
ACL-aware stop must allow unrelated native work without dropping these receipts.


## Live HCI admission shadow and scoped stop — 2026-10-18

CONFIRMED: under the separate native allocation freeze, a fresh ACL2 identity
and map3 proposal were checked both by the requesting task and at the real
`f_hci_le_enh_rx_test_cmd_handler+0x1c` return site. Native no-activity returned0;
the shadow kept it0. Result810c0000 is the observed RX-start event with status12,
not a constructor success. ACL counter advanced6→363 over175samples, allocation
scope returned from frozen to released, and no controller instability was seen.
No receive event was inserted alongside ACL. Image f164f9678ad97c312266259e67b96d3f7a0f38c2ef36e4ba2cfacc4a899f6ea7.

Scoped stop now retains all group/token/descriptor receipts and additionally
records that the released group was deliberately NOT requeued. It accepts
active0 or an unrelated pointer exactly matching `lld_con_env[id]` with the
already recovered byte142==id. It refuses its own pointer and unidentified
active objects. This is disposal of the completed BIS owner, not permission to
operate on another native object. Native remove return0 is still insufficient.
The unrelated-active-ACL branch remains UNKNOWN until actual overlap is tested.

## 2026-10-18: identity-bound radio lease

CONFIRMED on the pinned C3 v0.4/controller build: the new scope can freeze
allocation while an existing ACL continues. AA is read as two halfwords at
record+12/+14 and CRC init as record+16 plus the low byte at+18. Records have
90-byte stride; do not assume word alignment. The immutable binding also
checks the recovered link/manager/record pointers and native self ID. Changing
AA, CRC or link pointer invalidates host-model admission; advancing counters
and changing PHY/window do not invalidate that identity.

The native allocator wrapper's in-flight interval ends before the caller
publishes manager state. Acquisition now freezes allocation, completes a public
`ble_gap_conn_rssi` command, then takes the final identity snapshot. This is a
controller command-dispatch publication barrier; its scope is the audited
controller path, not proof about all possible native tasks or allocators.
No RSSI interpretation or new undocumented ABI is used.

CONFIRMED: non-connectable extended-advertising configuration under the scope
returned host-mapped HCI memory-capacity error519, incremented the allocator
blocked count to1, left the binding ready, and did not start advertising.
The reject-only RX shadow then returned status12 and constructed no RX owner.
Scope release succeeded while the ACL counter advanced. Actual concurrent
BIS construction/programming and shared RX descriptor ownership remain UNKNOWN.

A first connectable-configuration trial returned host ENOMEM6 with blocked0.
DISPROVEN as native-allocation evidence: NimBLE ble_gap.c checks spare host ACL
capacity before sending that command. The corrected non-connectable trial
avoids that host check. No controller instability was observed in either run.
