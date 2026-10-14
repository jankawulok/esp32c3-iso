# H4 radio programming versus C3 — 2026-10-01

## Scope
Read-only firmware analysis; no H4 board is attached for a live radio observation. Decompiled additional H4 app54.o radio-record helper and app46.o gating functions using Ghidra12.1.4; checked instructions/relocations. Existing app68.o lower-level periodic-sync export supplies the calling path. IDF fff9895c82d744c7237be8847347bdd1b07c6643; H4 apparchiveSHA2561bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6. C3v0.4/controller51d9dfd; C3installedimageunchanged9a01e18b3053baa9f0e699a234534f0a818633ca1441beaddb0c45d73263e569. No MMIO reads/writes, flash or RF tests this step.

## Recovered H4 hardware-facing behavior

| Path | Instruction-backed observation | Interpretation / confidence |
|---|---|---|
|68.o:YVjtXX9K1y7zfJ5jP1YG | Writes low20bit references in radiorecord+0/+8 from rawfields+108/+104,AA-shaped24bitdata+44,contextdata+56,controls+20,+48,+80; invokes54.o:E9v7... | CONFIRMED pointer/field programming; exact record-link ownership and AA/CRC names not declared |
|54.o:E9v7FRasgKywGASqWWHT | Stores low20bits ofglobalpointer+8 into record+80; updates halfwords+82 maskbf0f/or4000 and+86 mask8007/or0018 | CONFIRMED shared radio-record setup helper. These packed fields are not C3 offsets or a standalone RX API |
|68.o:mdQTBvAnIVXV5xiitJT2 | Computes futurestart/end, converts times, writes scheduledrecord+64/+68 and window+44/+46, then common scheduler calljVs2... | CONFIRMED distinct scheduler timing/window staging, physicalunits partlyUNKNOWN |
|68.o:DqFtniDpkJciALEzO2Jy | Writes20bit reference to radioobject into scheduledrecord+8,programsPHY-shapedfields+20bits28..31, setsbit20, fillsassociatedflags | CONFIRMED pointer/bit programming; PHYroleLIKELY from producer helper/input and caller, not an ABI |
|68.o:dl9vMD1HWWBGsoxcgw12 | Sets/clears bits19/20 at600c1870; one branch also programs600c1878/+187c from four/three sourcebytes | CONFIRMED optional hardware controls and parameter registers; likely AA/CRC/filter-shaped input, exact purposeUNKNOWN |

Last row address arithmetic checked: instructions use base600c1400 plus470/478/47c, producing600c1870/1878/187c. Search for literal600c1870 would miss this. Fieldvalue masks alone do not identify a radio feature.

## Software gating is not silicon capability detection

App46.o:xIizM73lxI0eF6ujXk1r reads a globalcontext pointer+24, then pointedbyte+6bit0. App46.o:1OsWKJVFC4mhTwNbK2pr tests pointedword+0nonzero. Neither reads an efuse/revision/capability register in its inspected body. These are RAMpolicy/state predicates, not evidence of production segmentation. Their rawroles stayUNKNOWN until stores are recovered. They demonstrate configuration-dependent behavior in H4 firmware, not hidden C3 hardware support.

## C3 comparison and potential reuse

C3native sync alreadyhas timestamp-basedAUXcalculator,14byteoutputs and schedulerfollow-up insertion. C3mappedactivity has90bytestride; programmerqueues16byteentries referencingthatactivity. H4uses20bitRAMreferences and separatelystagedradio/scheduledrecords. This supports a design comparison, not an identical-IP conclusion. Establish shared provenance/features from actual consumers or silicon documentation rather than product naming.

C3normalperiodicinsert writes0xc000channelcontrol; follow-up writes0x4000|calculatedchannel. Bit9statuscausescalculatorbypass. Latesteventremainsoccupieduntiltruncnotification~3.868msfor3750usAuxPtr; autonomousfollow-upattempt stillUNKNOWN. Candidatehidden/unused C3features remain plausible hypotheses; current analysis does not rule them out.

A scan of C3ROM40010000..40034000 found no textual60032LUI or60031870/1878/187c literals; this is only a limited address-pattern search, NOT proof that matching registers are absent or never accessed. C3archive/transformedbase arithmetic, indirectaccess and otherfirmware remain separate audit targets. No accesses to speculativeC3addresses are justified by this negative search.

## Next prioritized work

1. Recover stores to H4gatecontext+24/byte6bit0 and connect20bitradio links to native event completion, so their role can be compared by dataflow.
2. Inventory actual C3 upperchannelmode/control writers and receiver window consumers, including indirect/table-driven programming; compare function rather than numeric register offsets.
3. Use proposed C3 shadowAUXcalculator to qualify computedwindow/lead with no scheduler/state modification. H4analysis does not justify clearingC3bit9.
4. If a C3 control with recovered semantics selects software versus autonomous follow-up, test one bounded experiment with fixed state and clean native completion. Unknown silicon bits are investigation targets, not guessed settings.

Evidence20261001_ghidra_h4_radio_setup.c,ghidra_h4_sync_features.c,h4_radio_setup.dis,h4_sync_features.dis plus20260930_h4_aux_68.dis/ghidra_aux_h4_sync.c. Ghidra signatures remain inferred; no undocumented prototypes added.

## Gate producer validation — 2026-10-01

The proposed dormant-capability explanation remains a hypothesis. The recovered H4 gates now have a much narrower explanation:

- **CONFIRMED:** `46.o:qcMMddyOU8MMtK6EEQcL+0xe0` reads command byte 0. At `+0x112` it loads the pointer from global context +24, and at `+0x11e` stores that command byte as a halfword at pointed offset +6. The `xIiz...` getter reads this same byte and masks bit 0. This is command policy flowing into radio programming, not a chip revision check.
- **LIKELY, very high confidence:** the producer is the LE Periodic Advertising Create Sync handler. It requires 14 bytes, validates SID at byte 1, address type at byte 2, six address bytes at +3, skip at +9 (maximum 499), timeout at +11 (10..16384, multiplied by 10000), and CTE type at +13. These offsets and the list-selection branch match the public HCI command and the comparable NimBLE implementation in this checkout. Its dispatcher call is present, but the opcode-to-jump-table mapping has not been independently reconstructed here.
- **CONFIRMED:** global context word 0 is assigned the result of `r_ble_hci_trans_buf_alloc(2)` at producer +0xb8..0xc2. Allocation failure returns 7. The first gate tests this word for nonzero. The sync-established event emitter `eGip...` writes event bytes `3e,14,24` and clears this word after sending. This is reserved event-buffer lifecycle state.
- **DISPROVEN for this candidate:** treating these two predicates as a recovered hidden ISO enable switch. They select pending periodic-sync acquisition and command policy. The exact hardware semantics of H4 register bits 19/20 remain unknown; command provenance does not identify every register effect.

Comparable source: `components/bt/host/nimble/nimble/nimble/include/nimble/hci_common.h` (`ble_hci_le_periodic_adv_create_sync_cp`, filter option 0x01), and `controller/src/ble_ll_sync.c:ble_ll_sync_create`. Comparable source explains semantics; it does not supply an undocumented Espressif structure declaration.

### C3 hardware comparison: what this establishes

The C3 archive has its own native scan-to-sync path: `r_lld_scan_sync_accept+0x7e..0x88` tests RX status bit 10 and reads `0x6003113c`; the rest of the function walks mapped 8-byte records and invokes controller tables. This is a concrete hardware-assisted acquisition path worth tracing. It is not the failing periodic-chain bit 9, nor is it an established equivalent of H4 `0x600c1870`. Archive behavior must still be checked against the active ROM/patch route before a live experiment.

**UNKNOWN:** shared RTL ancestry, dormant C3 ISO blocks, test-only features, certification restrictions, or product segmentation. Binaries reveal accessed controls and software gates; they cannot establish unused transistor-level logic or business reasons for disabling it. Missing symbol names and documentation are not negative silicon evidence. Conversely, a common packet format or nearby register offset does not establish the same register semantics.

The decisive next comparison is functional: trace the C3 acquisition record producer and active consumer, then compare C3 AUX-follow control programming against H4's scheduled radio-record path. A bounded change is justified only once its input, ownership and completion behavior are recovered. Keep the read-only shadow AUX calculation as a parallel measurement candidate; do not transplant H4 register offsets or clear C3 status bit 9 based on this gate finding.

Evidence: `20261001_ghidra_h4_gate_producer.c`, `20261001_gate_producer_instruction_evidence.dis`, existing whole-archive dispatcher/event-emitter disassembly. No firmware changes, MMIO access, flash or RF tests in this validation.
