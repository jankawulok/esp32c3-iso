# H4 ISO record preparation and C3 reuse — 2026-10-01

## Scope and binaries

Read-only disassembly/relocation and Ghidra12.1.4 analysis; no H4 board attached. IDFfff9895c82d744c7237be8847347bdd1b07c6643. H4libble_app.a SHA1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6. Original relocatable instructions govern; decompiled types and return signatures remain inferred. No undocumented prototypes added.

## Confirmed producer and submission edges

| Edge | Evidence | Confidence |
| --- | --- | --- |
| Multiple distinct source records | 57.o LoCO initializes92bytes per record via table pointer loaded from environment+128, loops to twice byte+36. Record+24 bits19..23 receive index modulo byte+36. +84 callback ixYr, +88 no-op. | CONFIRMED raw record banks; LIKELY parity banks of ISO opportunities; byte+36 protocol label not assigned solely from arithmetic |
| Per-record channel computation | 57.o eOV tests environment+108 mask0x0f80. First-index path invokes34.o el1 with event low16, value+96, count+82, map+72, state+88/+90. Other path invokes34.o59qf with maintained state. Both tail-call72.o c4 encoding-table lookup.34.o instructions exhibit bit permutation and multiply17/add/state/map processing. | CONFIRMED call/data flow; very strong CSA#2 ISO correspondence, not a copied ABI |
| Channel output enters record | P9 +238 calls eOV; +266 moves returned a0 to a6. Vli+1e masks a6 to7bits, +28 shifts by8 and +34 writes record+24, preserving other bits. | CONFIRMED encoded channel is staged separately in each source record, before submission |
| Independent time staging | P9+240.. computes record+64/+68 using index from environment+108 bits7..11 multiplied by environment+48 plus anchor+100 and margins.60.o sKTD converts both times then forwards record to110.o jVs. | CONFIRMED independent per-index timing; exact physical units/margins not inferred |
| Shared scheduler submission | 110.o jVs tail-calls common19.o VER; VER calls Er4 insertion and, on nonnegative result, CGy event posting. | CONFIRMED producer-to-scheduler edge, not proof of automatic hardware chaining |
| Hardware reference conflict handling | Vli+1c4..1f0 reads600c107c/1080 low20bits, reconstructs40800000-based references and compares source pointer. Nonmatching path submits original. Matching path copies92bytes to environment+132+92*(event lowbit) and submits copy; one copy pointer retained per call chain, further conflict returns-2. | CONFIRMED conditional copy and two parity slots. Exact meanings of MMIO pointers UNKNOWN; no head/tail/active names assigned |
| State after submission | Vli+26e.. selects table slot using event parity*count+recordindex and sets its bit0 via60.o aUjt. ixYr later traverses slots and invokes callbacks. | CONFIRMED bookkeeping; corrected2026-10-02 from raw helper instructions; RX completion/duplicate semantics not yet recovered |

Important correction to older h2_h4_cis_reference.md/findings: Vli does **not always** copy every source record into environment scheduler slots. It submits the original unless the pointer matches one of the two hardware-exposed references. Copy slot index is event parity, not arbitrary subevent index. The source constructor has multiple distinct92byte records; the two scratch slots are a separate mechanism. Older claims about callback selection remain valid for copied records, but their ownership/generalization was incomplete.

## Callback interpretation limits

ixYr loads optional callbacks from global8Squ table offsets32/36.35.o ucw registration helper copies exactly88bytes into this table through the same section-local anchor. No caller assigning callback32's target was recovered inside the inspected app/common archives. Their identity as RF programming versus notifications is UNKNOWN; do not label every indirect call a radio launch. The shared scheduler path and per-record channel/time staging are directly supported without that assumption.

The earlier68.o periodic-sync completion jKY recycles nodes via software list insertion and can prepare another operation. This is a different path from57.o ISO preparation. Do not treat AUX completion as proof of BIS automatic-next behavior.

## C3 implementation decision

C3 already has protocol channel/timing calculation. Added three fixed component-owned logical opportunity entries (coarse,fine,channel), prepared together for each supported BN1/IRC=NSE/PTO0 event. These are ordinary plain-C application records, not H4 or C3 undocumented structures. The current native adapter selects one entry and submits its existing owned activity; it does not queue three radio operations yet. Guards rejectNSE outside1..3, IRC!=NSE, PTO!=0 before preparation. First three entries are copied into a static diagnostic snapshot; task logs them after native stop. No new allocation, ISR logging, MMIO semantics, or controller ABI.

C3 radio queue still references one90byte activity. Before submission of all entries, recover/reserve independent activity backing or qualify a hardware reload path; copying H4 callbacks or layouts cannot provide ownership. H4's model supports independent record preparation and conditional copying, not numerical register transplantation.

## Evidence

20261001_h4_iso57_revisit.dis; h4_radio60_revisit.dis; h4_radio_submit110.dis; h4_channel_wrappers34.dis; ghidra_h4_iso57_revisit.c; ghidra_h4_iso57_program.c; ghidra_h4_radio60.c. Existing20261001_ghidra_h4_channel_encoding.c supplies72.o c4. Ghidra eLls export hit bad instruction data and is NOT relied on; eOV inferredvoid is contradicted by caller a0 consumption/tail-call instructions, so no C prototype is adopted.

## C3 independent scheduler pair — 2026-10-01

Implemented default-off CONFIG_C3_CIS_RE_SCHED_PAIR_TEST in c3_sched.c. Two distinct static132byte arbiter objects are initialized before either insertion,3256HUS apart; each has separate native list linkage and callback identity. Existing qualified raw offset/shim/remove path reused; no H4 numeric layout copied. Callbacks only snapshot/release/publish fixed records; task logs. Storage increase132bytes; callback record slot consumes existing reserved byte. This qualifies scheduler ownership only, not baseband backing or reception.

Image45ff96138d5b4809241c4f751a090b8116433ada5c36c035d9aad46b7bd47a07 built/flashed/hashverified. Three pairs queued with all6insertion results0 and all6start-release callbacks/remove results0. Requested and actual pair timing each3256HUS=1628us. Each actual callback was3coarse ticks earlier with fine+12HUS. No deferred callbacks/trace drops. Debian20second ACL/3GATTreadsPASS; no observedassert/reset/watchdog in35second serialcapture. Evidence20261001_schedpair_{c3,debian}.log. Current installed image is ACL/no-radio pair diagnostic, not BIS firmware.

Next backend qualification: separate90byte mapped activity backing and native programming descriptors for first/third, routing RX by activity. The common programming path copies descriptor+16 into callback context and selects radio backing independently from byte+24; that separation can implement per-job identity without a global DTM callback. Existing programmed radio descriptors still require qualified field initialization/EOF retirement.

## C3 radio identity producer — CONFIRMED software fields

Archive lld.o:r_lld_core_init+346..392 iterates12records with90byte stride, maps0x400 and updates each record halfword+2 as `(old & ~31) | index`. Native programmer uses descriptor byte+24 to reference `(0x400+90*index)>>1`; RX checker compares descriptor+12>>11 with requestedactivity. Raw software initialization/selection/comparison are CONFIRMED. Hardware propagation between these fields remains LIKELY until independent custom activity reception; do not infer other+2bits or copyH4register fields. Evidence20261001_c3_radio_slot_identity.dis. r_lld_reset_reg is a global MMIO initializer, not a per-record constructor; it was not called.

Read-only task inventory (default-off pair diagnostic) confirms mapped records0/1/2 low5 values0/1/2 at addresses3fca42cc/3fca4326/3fca4380,exact90byte stride. No radio writes/allocations. Final image45c83183246db06ffd5da669cfc5be5203d110b80f5d934aace7c091c2f61b6b built/flashed/hashverified;7second boot inventory/advertising passed without observedassert/reset. Evidence20261001_schedpair_identity_c3.log. Final installed diagnostic waits forACL then runs3no-radio pairs.

Implementation rule: independent backing must keep destination activity identity. A byte-for-byte clone of activity0 would overwrite that identity; native per-activity buffer/encryption/channel state must also be audited before committing a template. Twelve physical initialized records do not imply twelve free logical controller activities; CONFIG_BT_CTRL_BLE_MAX_ACT remains3. Independent ownership/retirement is still required.


## Ledger follow-up: completion and diagnostic paths (2026-10-02)

CONFIRMED from 20261001_h4_iso57_revisit.dis and radio60_revisit.dis:

- 4Xk obtains parity from env+104, count from env+36 and record index from
  record+24 bits19..23. It loads the ledger pointer from env+128, then selects
  ledger+8*((parity*count+index)&255).
  At +2a it passes 1; +40 calls C7BD, which writes bit1 via mask -3 and
  `(argument&1)<<1`. Later record+56 flag checks begin at +8a. Thus bit1
  alone is not evidence of packet validity or successful CRC.
- eyQ3 walks later ledger entries, reads bits0/1, then tests bit2 at +94.
  When set, +a4 calls VuJ1, reading the pointer at entry+4. Subsequent
  instructions validate the pointed record index against the selected slot.
  This establishes deferred bookkeeping and a pointer-based selection path;
  automatic RF continuation and arbiter release remain UNKNOWN.
- Sp5u loops over 2*env+36 entries, reads bits0/1/2 and calls ets_printf,
  also printing env+120/+104. Classify it as a diagnostic printer. Its call
  from an error path does not establish destructor or reservation-release
  semantics.

No H4 ledger flags, structure or register mapping is transplanted into C3.

## Scan priority comparison

The local ESP-IDF v6.1 H4 controller archives were checked with the RISC-V
symbol reader. SHA-256: libble_app.a
`1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6`;
libbtdm_common.a
`d0ea44fc63940082ccadba3321b54096495ddd16eb9a3cccd7640fec0eaecd2e`.
The symbol inventory exposes scan configuration helpers but no named
scan-start, scan-cancel, arbiter-insert, or priority-table counterpart to
the C3 names. This observation concerns names only. The H4 scan priority
and preemption policy remain UNKNOWN. A future trace should anchor on the
standard scan-enable command dispatch and follow the resulting activity
record into the shared scheduler, then verify the competing ISO path.

For C3 scheduling, treat discovery scans as gap work and preserve already
admitted ACL and ISO deadlines. The observed C3 priorities of 5 for passive
scan and 14 for recurring ACL are workload samples, not defaults to copy
into the component or values attributable to H4.
