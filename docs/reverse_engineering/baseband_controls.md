# ACL baseband programming controls: static trace

## Scope and sources

This is read-only disassembly of the selected C3 `libbtdm_app.a` (`bt_rw_v9`/LLD connection code and `lld_con` code), with relocations from `ip_funcs.o` and `plf_funcs.o`. The archive SHA-256 and toolchain are recorded in `findings.md`. No controller function was called and no EMI memory was read or written at runtime.

The trace asks whether the existing ACL path exposes an independently configurable BLE event primitive that could be used for CIS feasibility. It does not decode every connection-environment field or the complete RF register programming sequence.

## Connection event setup

`r_lld_con_start` takes its first argument as a connection slot: it indexes `lld_con_env[]` at four-byte stride and allocates/zeros a 156-byte per-connection object through the module function table. It stores the slot byte at environment `+142`, installs callback pointers at `+24/+32`, and copies selected values from the supplied connection-parameter block into fixed fields of the connection environment.

The routine also calls the platform offset translator with `a0=0x400`, forms `90 * connection_slot`, and writes connection-derived control data into the resulting selector-1 EMI region. Later in setup it accesses the same selector at a fixed displacement from that per-slot region. This is consistent with the RX-side observed read at selector-1 offset `connection_slot*90 + 80`; exact record semantics remain UNKNOWN. The setup is anchored to an existing ACL connection slot and ACL parameter block, rather than accepting an independent event description.

`r_lld_con_tx_prog` reads fields from that connection's LLD environment, derives a selector-4 record index from the connection slot plus a per-event toggle, translates offset `0x1400`, and updates a halfword in a 14-byte-stride record. It has an additional branch for a special environment mode, but that branch still resolves scheduler-owned record data through the same controller mapping. No caller-supplied packet pointer/length is accepted by this routine.

`r_lld_con_tx` consumes the connection's pending ACL elements, updates selector-4 records, and routes work through internal IP/module table calls. Its data path is queue/connection specific. The inspected control flow does not establish an independent receive packet callback or a generic TX constructor.

The status dispatch in `r_lld_con_frm_cbk` is also table-backed. Relocations map the four active callback targets to `r_lld_con_frm_isr`, `r_lld_con_rx_isr`, `r_lld_con_tx_isr`, and the skip ISR wrapper. The RX wrapper jumps to the installed `r_lld_con_rx` IP-table entry for the existing slot. The TX wrapper invokes the existing connection TX path and its follow-up internal handler. The frame ISR removes/requeues the same connection environment through the scheduler and performs connection-event bookkeeping. These wrappers preserve the connection-specific path; no generic event constructor is visible at this callback boundary.

The installed `r_lld_con_rx_hack` is a per-slot replacement, not a registration hook: function-table reset stores it in the `r_lld_con_rx` slot, while the separate archive `r_lld_con_rx_hook` body is a two-instruction zero-return stub and has no callers established here. The replacement clears a status bit in the selected connection environment, reads 90-byte-stride metadata in selector-1 EMI, and uses the controller-wide `p_lld_env` index at `+216` to address 20-byte-stride selector-3 records. In some branches it calls `r_lld_rxdesc_check` with the connection index. That routine tests and advances controller-maintained descriptor indices against selector-3 records and invokes controller table helpers; `r_lld_rxdesc_free` clears a record and dispatches a stored value through an IP-table function. This is evidence of a controller-owned receive-descriptor pool and ACL RX policy. It does not establish that an application can supply a descriptor, packet buffer, access address, or CRC configuration.

## Control matrix from inspected path

| Control | What this trace establishes | Status for an independent event |
|---|---|---|
| Activity/link ID | `r_lld_con_start` and TX/program routines index the existing ACL slot and its per-link state. | Independent arbitrary ID: UNKNOWN |
| Channel | Selector-1/selector-4 record accesses are established; this slice does not decode a generic per-event channel setter or prove the channel field. | UNKNOWN |
| Access address | No independent access-address argument or generic setter was found in these routines. | UNKNOWN |
| CRC init | No independent CRC-init argument or generic setter was found in these routines. | UNKNOWN |
| PHY | The connection setup copies fields from ACL connection parameters, but the inspected path does not expose a generic per-event PHY selection API. | UNKNOWN |
| RX/TX direction | TX programming and TX consumption are ACL-specific; direction is not shown as an independent scheduler parameter here. | UNKNOWN |
| Packet buffer and length | Existing controller ACL queue/record handling is visible. No arbitrary app-owned packet pointer/length pair is accepted in this path. | Generic packet control: UNKNOWN |
| Start time and duration | These are handled through the separate scheduler/LLD lifecycle documented in `scheduler_layout.md` and `acl_lifecycle.md`. | Arbitrary event control: UNKNOWN |

Absence in these two ACL routines is not proof that a lower baseband primitive does not exist. It does show that reusing the ACL setup/transmit path would mean adapting connection-owned state and packet queues, not simply supplying an independent CIS PDU.

## Named ROM baseband entry points

A symbol-only inventory of the C3 rev3 ROM ELF for `bt_bb`/BLE address or CRC setter names found these Bluetooth-baseband exports: `r_bt_bb_intr_mask_set` (`0x40009aa2`), `r_bt_bb_intr_clear` (`0x40009aac`), `r_bt_bb_get_intr_mask` (`0x40009ab8`), and `r_bt_bb_isr` (`0x40009ac2`), plus `rom_bt_bb_to_index` (`0x4003baa6`). The corresponding `__call_*` stubs are present in the ROM map. No named generic AA, CRC-init, packet-buffer, or event-programming setter appeared in this symbol-name scan. Names alone cannot exclude unnamed/internal routines or raw MMIO programming, so this is inventory evidence, not a hardware blocker.

The selected archive also contains undefined references to `bt_bb_tx_cca_set` and `bt_bb_set_rx_sense` from CCA/virtual-HCI paths. Their presence indicates specific controller/baseband controls, but this slice did not decode their ABI or find them used as generic packet-event setters.

## Scanner-owned BLE receive parameters

Read-only disassembly of `r_lld_scan_start` reveals a concrete controller-owned receive configuration in selector-1 EMI. For each configured scan sub-activity, it gets the selector-1 base, computes `90 * connection/activity index`, and writes raw halfwords at record offsets `+12`, `+14`, `+16`, and `+18`. The constants are `0xBED6`, `0x8E89`, `0x5555`, and `0x0055`, respectively: together the first pair encode the standard advertising access address `0x8E89BED6` in little-endian order, and the second pair encode the 24-bit advertising CRC init `0x555555`. The disassembly also writes zero at record `+70`. These exact stores are present both in the selected archive body and in the C3 rev3 ROM implementation at `0x40026dbc` (stores around `0x4002705c..0x400270b4`), ruling out an archive-only patch artifact. Their later hardware interpretation is not inferred from the constants alone.

This is significant positive evidence that the normal C3 scanner owns an EMI record containing AA- and CRC-like fields. The scan scheduler descriptor places its activity index at byte `+24`; the BLE packer uses that index times 90 to select this same record and writes a time-derived halfword at record `+8`. This directly joins the scheduler’s selected activity record to the AA/CRC stores. The values are hardcoded by the scan constructor, and the scanner event objects are controller-owned with scan-specific start/cancel callbacks and scheduling fields. The inspected setup does not accept independent AA or CRC inputs, and the scanner’s advertising parameters do not establish that those record fields can be repurposed for a custom activity. No write to the selector-1 records was attempted.

**Status:** raw constants and write offsets are CONFIRMED; identification as advertising AA/CRC is CONFIRMED by exact standard values; the record's full layout, hardware consumer, and whether another LLD constructor can set independent values remain UNKNOWN.

The test-mode constructor provides a second activity-specific example. `r_lld_test_start` allocates a controller-owned 44-byte test environment, enters a test-mode MMIO path, and writes `0x4129` and `0x7176` at selector-1 per-activity offsets `+12/+14`, followed by `0x5555` and `0x0055` at `+16/+18`. These pair as the LE test access address `0x71764129` and CRC init `0x555555`. The 5-byte parameter block recovered at its HCI command callsites supplies direction/channel/test fields, not AA or CRC. Thus scan and test constructors both populate AA/CRC-like fields, but choose different fixed AA constants; neither observed constructor offers a caller-supplied pair. This is still controller-specific setup, not a safe event API.

## ACL connection AA/CRC data flow

`r_lld_con_start_eco` passes its first two machine arguments unchanged to `r_lld_con_start`. In `r_lld_con_start`, the second argument is retained as a pointer; halfwords at input offsets `+0`, `+2`, and `+4`, followed by the byte at `+6`, are copied to selector-1 record offsets `+12`, `+14`, `+16`, and `+18` for the selected connection index (`90 * index`). Unlike scan and test setup, these values are not constants. The same constructor creates a 156-byte ACL LLD environment, installs ACL start/cancel callbacks, writes connection-specific channel/control state, and inserts that environment into the existing ACL scheduler path.

Upstream connection-request evidence is consistent with these fields being the received `CONNECT_IND` Access Address and CRCInit: `r_lld_adv_pkt_rx_connect_ind_hack` copies 34 bytes from the received packet into a stack buffer; `r_lld_adv_pkt_rx_connect_post` copies packet halfwords at `+12/+14/+16` and byte `+18` into an internal connection indication message at offsets `+2/+4/+6/+8`. The exact intermediate message handler that transforms that message into the pointer passed to `r_lld_con_start_eco` was not traced in this pass, so the complete source-to-destination identity remains **LIKELY**, while both local copy sequences are **CONFIRMED**.

This establishes that the C3's existing ACL event path consumes per-link AA/CRC values, rather than only fixed advertising/test constants. It materially improves the software feasibility case: AA/CRC-bearing event records are populated dynamically by a controller LLD constructor. It still does not establish a standalone generic constructor, permission to create a non-ACL link, a way to set event-counter/channel-hop state for CIS, or that the baseband will accept an independently scheduled record. Do not call `r_lld_con_start`/`r_lld_con_start_eco` outside the normal link setup path.

The sync receive activity also copies variable input values into these fields. `r_lld_sync_start_eco` passes its first argument to `r_lld_sync_start`; the latter allocates a 112-byte environment, stores the activity index at `+85`, and stores callback pointers at `+24/+32` from relocation-confirmed table entries for `r_lld_sync_evt_start_cbk` and its canceled callback. The constructor reads a pointer from its second argument, then copies source halfwords `+12/+14/+16` and source byte `+18` into selector-1 record offsets `+12/+14/+16/+18` at a `90 * activity_index` stride.

The event-start callback sources its scheduler descriptor activity selector from environment byte `+85`, writes that selector into descriptor byte `+24`, and calls `r_sch_prog_push`. The BLE packer scales this selector by 90 and writes a time-derived value into the same record at `+8`. This links a controller-owned, scheduled sync activity to a record containing variable AA/CRC-shaped values. Full upstream source semantics are not recovered; see `notes/sync_activity.md`. AA/CRC identification is **LIKELY**, and the local source-to-record copy is **CONFIRMED**.

The sync scheduler (`r_lld_sync_sched`) provides further positive evidence for a controller-owned periodic receive activity: it computes and writes one scheduler occupancy from sync-environment fields, advances an interval-derived wrapping time at `+68`, advances an event-like 16-bit field at `+74`, and checks/reschedules through existing program-delay and scheduler helpers. Initialization derives `+64` from a configuration halfword scaled by four and initializes `+74` from another configuration halfword minus one. The recurring timing behavior is **CONFIRMED** at the raw data-flow level; the semantic names and units of these individual fields and exact event-counter correspondence are not yet proven. This function does not reveal CIS-style multiple subevents, ISO retransmissions, or an independent per-event channel calculation. See `notes/sync_activity.md`.

The sync receive consumer and channel-map updater add separate evidence: `r_lld_sync_ch_map_update` stores a halfword and five channel-map bytes in the sync environment under the controller OS mutex. `r_lld_sync_insert` later forwards those bytes into a per-activity selector-`0x400` exchange-memory record at offsets `+34/+36/+38` and clears the pending flag. This is confirmed map programming, but the meaning/consumer of those record fields is not recovered, so it does not establish the per-event channel-selection algorithm. Separately, `r_lld_sync_process_pkt_rx_pkt_check` consults sync/RX metadata, handles an event-like counter, and passes the low byte of selector-1 record `+6` through `rwip_rf+32`. `r_rw_rf_init` relocation/dataflow shows that slot is `r_rf_rssi_convert`; its body sign-extends an 8-bit value. The returned RSSI sample is stored in the internal controller message, as also shown by the C3 rev3 ROM callsite. The channel-hop algorithm and any reusable CIS hop API remain unknown.

## ACL versus periodic-sync selector-`0x400` record

A direct comparison of C3 rev3 ROM `r_lld_con_evt_start_cbk` (`0x4001acb2`) with `r_lld_sync_insert` (`0x400286d4`) shows that the existing ACL and periodic-sync producers use the same 90-byte-stride selector-`0x400` record and serialize five map bytes into the same offsets. The ACL source bytes are connection-environment `+52..+56`; they are written as halfwords at record `+34/+36` and a low-five-bit update at `+38`. The sync source bytes are sync-environment `+92..+96` and are written with the same packing/preservation behavior. This shared raw layout is **CONFIRMED** by the two ROM instruction sequences; the full selector record semantics are **UNKNOWN**.

The ACL event-start callback has an additional gated calculation: when bit `0x200` of raw connection-environment halfword `+132` is set, it multiplies the halfword at `+126` by the byte at `+141`, adds the halfword at `+128`, takes modulo 37, writes the result into the low six bits of selector-`0x400` record `+22`, and stores the result back at environment `+128`. The literal arithmetic and stores are **CONFIRMED**. `r_lld_con_start` copies configuration-input byte `+21` into environment byte `+141` and initializes environment halfword `+128` to zero. `r_lld_con_sched` increments the halfword at `+126` on scheduling-advance/retry branches; event start consumes it and clears it. This supports interpreting `+126` as an accumulated event advance, but the full controller state semantics remain **LIKELY**. The recurrence strongly matches classic BLE channel progression (hop increment times event advance plus previous channel, modulo 37); the exact source-field identity of input byte `+21` has not been independently confirmed, so retain this as **LIKELY**, not a recovered named API.

The sync insertion path behaves differently at record `+22`: it loads a byte from sync environment `+48`, verifies the upper two bits are clear, and stores that byte ORed with bit `0x4000`; it also stores the raw event-like halfword from environment `+74` at record `+80`. The constructor zeroes the sync environment. A scan of every selected archive function with a relocation to `lld_sync_env`, and of the corresponding C3 rev3 ROM sync-function range, found no explicit store to byte `+48`; `r_lld_sync_insert` is the only observed direct reader in those paths. The source of this byte, baseband consumption, and any autonomous channel selection are therefore unknown. No code in this comparison establishes generic CIS support or an application-safe way to construct these records. No runtime EMI reads/writes or controller calls were performed.

### Cross-activity evidence for selector-`0x400` record `+22`

The low six bits of record `+22` are **LIKELY** a channel-number field, based on three independent constructors writing the exact low value `0x27` (decimal 39), the standard BLE primary advertising channel index: `r_lld_adv_start` at `0x40018628` writes `0x8027`, `r_lld_scan_start` at `0x40027158` writes `0x8027`, and `r_lld_per_adv_start` at `0x4002399a` writes `0xc027`. These literals and addresses are **CONFIRMED**; the interpretation of upper control bits `0x8000/0x4000` remains **UNKNOWN**. The periodic-sync path writes `0x4000 | env[+48]` after a six-bit range check, while the ACL event callback updates only the low six bits with its modulo-37 recurrence and preserves all other bits. This is consistent with channel index plus activity/mode flags in a common hardware record, but no baseband read of the record has been identified.

Other same-path producers show the record is activity-specific: the advertising and scanning constructors initialize a fixed primary-channel index, the periodic advertising constructor initializes the same low index with a different upper-bit pattern, and ACL derives a 0..36 value dynamically. This helps identify the low field without declaring a structure or hardware ABI. It does not show that an app-created scheduler event can initialize or use the record safely.

The immediate setup producer has now been traced: `lld_sync_start_req_handler_hack` dispatches a qualifying controller message to `f_lld_sync_start_req_handler`, whose function-table call at `r_ip_funcs_p+368` resolves to `r_lld_sync_start`. The handler builds the argument block with a pointer into the message at `+2`; the LLD constructor reads its `+12/+14/+16/+18` source fields for the dynamic selector-1 writes. This confirms message-owned values flow into the scheduled sync RX activity. The full message producer and field-level protocol semantics remain UNKNOWN; this internal dispatcher is not an application event API. Evidence is detailed in `notes/sync_activity.md`.

## Finding and next static checks

- **CONFIRMED:** the inspected setup and TX programming operate on existing controller activities and controller-owned per-link EMI records; they are not a generic event API at these entry points. The scanner constructor specifically writes advertising AA and CRC constants into its selector-1 per-activity record.
- **CONFIRMED:** scheduler ISR status dispatch resolves to fixed LLD connection handlers. ACL RX uses connection metadata plus a controller-maintained receive-descriptor pool; the stub named `r_lld_con_rx_hook` is not evidence of a populated hook mechanism.
- **CONFIRMED inventory:** the rev3 ROM's named `bt_bb` exports found by symbol scan are interrupt mask/clear/get, ISR, and `rom_bt_bb_to_index`; the selected archive additionally references CCA and RX-sense helpers. This named inventory contains no generic AA/CRC/PDU setter, but does not rule out unnamed/internal routines or MMIO paths.
- **UNKNOWN:** whether lower controller or ROM routines can independently configure access address, CRC init, channel, direction, packet pointer/length, or a series of precisely anchored subevents.
- **CONFIRMED raw comparison:** ACL and periodic-sync LLD paths write the same five map-byte serialization into selector-`0x400` offsets `+34/+36/+38`; ACL additionally computes a gated modulo-37 value into `+22`, while sync writes a different raw value there. Hardware interpretation remains UNKNOWN.
- **LIKELY:** selector-`0x400` record `+22` low six bits hold a channel index: advertising/scanning/periodic-advertising constructors all initialize them to decimal 39 (`0x27`), matching the BLE primary advertising channel index; ACL writes a modulo-37 result and sync writes a checked dynamic byte. Upper-bit roles and the hardware consumer remain UNKNOWN.
- **Next:** trace the exact register-programming helpers called by `r_lld_con_frm_cbk`/scheduler program dispatch and inspect controller patch tables for any separate packet/event constructor. Do not inject scheduler or baseband state until the live ACL and object-lifecycle gates pass.

## Scan-only QA AA control path — 2026-09-28

The controller archive also contains a QA setter not covered by the ACL
control matrix above. `hci_vs_ble_qa_set_scan_aa_cmd_handler` unpacks two
16-bit halves and calls the exported `esp_ble_scan_aa_setting`; the wrapper
tail-calls `ble_ll_scan_aa_setting`. Relocations resolve that function's
configuration lookup to `r_ble_ll_qa_config_get`, which returns the 36-byte
`g_ble_ext_config` object. The setter stores its halves at offsets `+20/+22`.

`r_lld_scan_start_hook` has a gated path which copies those two halfwords to
an active scan activity's selector-`0x400` record at `+12/+14`, but does not
replace the stock advertising CRC fields at `+16/+18`. It can also copy a
scan-channel value from QA configuration `+24` into the low six bits of
record `+22`. These are scan-specific QA controls, not controls for an
independent BLE event.

The selected archive's only two calls through hook slot `r_ip_funcs_p+0x7f4`
are in `r_lld_scan_start_eco`: one passes mode `1` and returns immediately;
the later call passes mode `0` but a nonzero stack flag (`12`), taking the RPA
renew path before the AA/channel copy. Despite that archive-only call graph,
an opt-in runtime A/B test confirmed that the public QA setter changes scan
receive filtering: standard-AA scans received advertisements, a test-AA scan
received none, and restoring the standard AA restored reception. The exact
lower-level caller which applies the setting remains **UNKNOWN**. This test
does not prove an EMI field write directly and does not establish custom CRC
support. Full static evidence and test limits are in
`notes/scan_qa_config.md`.

## DTM receive constructor cross-check — 2026-09-29

The selected C3 archive's `lld_test.o:r_lld_test_start` provides a working
receive constructor to compare with ACL and periodic sync. Its mode-0 branch
(the branch exercised by the successful public HCI receiver-test run) allocates
and zeros a 44-byte `lld_test_env`, installs event start/cancel callbacks at
environment `+24/+32`, and fixes its arbiter occupancy at `0x9c4` in
environment `+16`. It writes the test access address `0x71764129` and CRC
init `0x555555` to selector-`0x400` record `+12/+14/+16/+18` for activity
zero. These values are immediate constants at `r_lld_test_start` offsets
`0x260..0x2ba`; they are not read from the five-byte HCI parameter block.

The constructor passes input byte `+1` to IP-table slot `+0x200`, relocation
confirmed as `r_lld_test_freq2chnl`, and writes the returned low six bits to
the selector-`0x400` record at `+22`, preserving the other bits. The mode-1
branch uses the same channel conversion and fixed AA/CRC setup, but also
programs a selector-`0x1400` record and test-specific MMIO before insertion.
In the mode-0 event-start callback, the DTM environment supplies schedule
time (`+4`), occupancy (`+16`), and priority byte (`+22`) to a stack-local
BLE program descriptor. That callback writes zero at descriptor `+24`,
selecting activity zero, and submits it through IP-table `+0x6c8`,
relocation confirmed as `r_sch_prog_push` (`lld_test.o` event-start offsets
`0x134..0x16a`). Thus DTM uses the same two-stage arbiter/program path as
other BLE activities, with its radio parameters constructed separately in
exchange memory.

**CONFIRMED:** fixed DTM AA/CRC, converted channel write, activity-zero
program selection, and separate mode branches. **UNKNOWN:** whether the
mode-0 radio record can be made to accept arbitrary AA/CRC while preserving
stock ownership, or whether test mode can coexist with an ACL. The live DTM
test required idle startup after prior advertising led to status `0x0c`, so
DTM is not evidence of an independently coexisting CIS RX event. No controller
state was changed during this read-only analysis.

## Live periodic-sync activity record — 2026-09-29

The default-off `C3_CIS_RE_PERIODIC_SYNC_TRACE` diagnostic now takes one
read-only snapshot from its normal FreeRTOS drain task after sync establishment.
In the tested one-sync setup, the periodic RX checker used activity one; the
snapshot maps selector `0x400`, adds the observed 90-byte activity stride, bounds
checks the 90-byte record in internal RAM, and reads seven raw halfwords. It
does not call the mapper or log from an ISR and does not write controller state.

With Debian MT7925 advertising periodic data at 2M and 10 ms, the C3 logged
`record=0x3fca2636`, `+12=0x3e36`, `+14=0x57da`, `+16=0x64c0`,
`+18=0x009c`, `+22=0xc000`, `+34=0xffff`, and `+80=0x002a`. The first two
halfwords form raw `0x57da3e36`, distinct from the advertising AA and DTM
test AA; the next 24 bits form raw `0x9c64c0`, distinct from both fixed
`0x555555` values. This live observation supports the static conclusion that
the scheduled periodic receive activity carries variable AA/CRC-shaped fields.
It does not independently prove the RF hardware consumed those exact bytes;
the stock periodic receiver concurrently delivered valid changing payloads.
`+22` has low six bits zero in this one snapshot, consistent with a data
channel index but not enough to identify the current channel or hopping mode.

The sync established once; 2,533 periodic reports were counted before the
diagnostic source stopped. Four borrowed RX descriptors were copied into fixed
records. Controller push/check trace rings reported zero drops, while the
application periodic-payload ring reported 12 drops during early traffic.
No assert, panic, watchdog, or reset appeared in the retained serial capture.
Evidence: `evidence/20260929_sync_em_record/serial.log` (SHA-256
`f0f686aa1712dfe0f54e66f04d906d20ad12320ed01cc20011347175073c4324`).
The flashed diagnostic BIN SHA-256 was
`8f73ade1ee1389b2d913d53c7e16d8f6232514283eae4bca869ba9424f33be2a`.
The Debian advertiser was stopped and the normal probe-off BIN
`1c419ca0a721166bee24ec80876310ce9547de074b238bac5819f9a86633db78`
was restored and flash-hash verified. No ACL connection was attempted in this
particular run; coexistence is not a finding from it.

### Eight task-side samples

A follow-up revision collected `+22` and `+80` on eight consecutive drain-task
passes (20 ms nominal task period). The raw pairs were
`c000/002a, c000/002d, c000/0039, c000/003c, c000/003e, c000/0040,
c000/0042, c000/0044`. Thus `+80` advanced throughout this sample, while
`+22` remained `0xc000`. This supports treating `+80` as a changing
event-like value (its exact units and relation to the protocol counter remain
LIKELY/UNKNOWN) and shows that `+22` was not software-updated as a per-event
channel value during these samples. It does not exclude a hardware channel
selection mechanism using the map and event fields elsewhere. The periodic
activity remained established and delivered reports; report-ring drops were
8 in this run, while both controller trace rings stayed at zero. Evidence:
`evidence/20260929_sync_em_sequence/serial.log` (SHA-256
`579a7cfeb0d3517a320a9d1034392662e98f4486cae648823a7cb9a601bd621f`).
The updated diagnostic BIN SHA-256 was
`f02266e202d166169f8208ddf4d387e422a8156ab8f872b325917e41bdb30816`.
The normal probe-off image was restored and hash-verified afterward.

## 2026-09-30 — receive capability and lifecycle distinction

The independent-AA/CRC question now has positive live evidence in an idle,
controller-owned test fixture: control29 with global test bit14 cleared
received both synthetic CIS headers0x12/0x1a and exact37-byte PRBS9 payloads.
Evidence: evidence/20260930_rxformat29_serial.log. This establishes neither
application ownership of a generic activity nor standards-complete CIS.

The +26 programming-flag and short-window substitutions produce repeated
10ms event callbacks with control42, but control29 stays continuous. Event
bounding and packet reception must be demonstrated together. Control42
source-on/source-off descriptor counts coincide and contain zero reported
lengths; there is no positive rejected-payload evidence from those runs.

IP-table+532/+0x214 is r_lld_test_set_tx_power (ip_funcs.o relocation,
evidence/20260930_ip_funcs_relocations.txt). Its archive body updates the
low byte of activity+24 after a rwip_rf+28 call; the hypothesized direct
channel+22 overwrite is unsupported. ABI remains isolated in the component;
no new application declaration is required for this static identification.
