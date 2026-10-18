# C3 receive constructor and terminal dependency boundary

2026-10-02; rev3 ROM ELF, attached silicon0.4, IDF
fff9895c82d744c7237be8847347bdd1b07c6643. Instructions are the evidence;
table offsets below are byte offsets, not adopted C prototypes.

## Reconstructed record stores

c3_rx_record_re_dtm_plan is a pure component API for the fixed2M RX branch
of r_lld_test_start. It accepts an existing90-byte image and resolved channel /
coexistence helper outputs. It reproduces only the record writes: mode29 with
bits7/6, PHY1004, DTM AA71764129, CRC555555, channel low6, window8026,
capacity255, zero halfword42 and counters74/76/78. Other bytes are preserved,
including identity+2, address-shaped6..11, flags20, TX-shaped28 and unnamed
fields. Native RX does not clear the whole90-byte record.

CONFIRMED instruction locations:4002a244..312 mode/coexistence;
4002a31c..352 window/capacity/42;4002a36c..3b8 AA/CRC;
4002a3f6..422 channel;4002a79a..836 PHY/counters.
The API rejects invalid resolved bit widths transactionally. It neither maps
exchange memory nor writes hardware. Native requests other than fixed2M and
TX are deliberately outside its domain. It is not a complete constructor,
BIS initializer, allocator or replacement native ABI.

## Dependencies that cannot be hidden in a record builder

| Native evidence | Effect | Replacement requirement |
| --- | --- | --- |
|4002a12c..164, module+288|Allocate44-byte global environment; memset44|Use fixed component storage; recover full consumed offsets first|
|4002a154, IP+612|Fetch time used at environment+4|Keep qualified native time format|
|4002a16c..1a0, IP+504/+508|Install arbiter callbacks, duration2500, priority/flags|Use independently owned arbiter object; do not reuse global env|
|4002a1b8..1dc|Set global60031000bit14 and600310d0bit27|Global test-mode setup, not per-record state; must be excluded/replaced explicitly|
|4002a226..234, module+480|Resolve mode29 coexistence bits into stack bytes|Call/helper semantics require separate qualification; builder takes resolved values|
|4002a34a..358, rwip_rf+4|Call with0|Global RF lifecycle side effect; name alone does not establish contract|
|4002a3bc..3c8, IP+512|Convert request channel|Builder takes already converted low6 value; no guessed channel ABI|
|4002a83a..848, IP+1712|Insert global environment into arbiter, state42=0 on success|Publication/rollback ownership must be explicit|

## Stop and callback implications

CONFIRMED stop4002a888..978 enters/exits via OSI+20/+24. It calls RF+4
with1, clears600310d0 and globalmode bit14 before branching on environment42.
State0 removes the pending arbiter object with mode0, allocates/sends TestEnd
through module+200/+224 and calls IP+500 with0. State1 sets globalmodebit26
and environment42=2; terminal callback later emits TestEnd and calls IP+500
with1. Neither sequence is suitable for each member of a receive pair: global
mode, environment and HCI ownership would be shared.

Frame ISR40029f68 removes the global object with mode1 first. State2 follows
terminal allocation/destruction; other states update priority and reinsert the
same object. Native callback4002a090 accepts status0/1 -> IP+520 and2 ->
IP+528. Other statuses go to platform+12 assertion/log path, line459.
Thus scheduler skip status4 cannot safely be delegated to this DTM callback.
The component job core accepting4 is a software state rule, not evidence of a
native DTM skip contract. Recover skip cancellation and queue retirement before
paired RF. Fresh complete callback evidence is
20261002_rx_owner_frame_complete.dis; older frame export ended mid-instruction.

UNKNOWN: helper side effects, independent logical reservation and rollback,
terminal queue retirement ordering for two programmed records, and baseband
error8000 origin. No global bits were changed for this reconstruction.

## Verification and next implementation

Host store/preservation test PASS with warnings-as-errors, ASan and UBSan.
Tests check instruction-derived constants, untouched identity/pointer bytes,
channel flag preservation, counter reset, invalid-input rollback and aliasing.
Target build must compile this object; it remains unused by the live writer.
Next recover IP+500 destructor dependencies and event-start accesses, then
construct a fixed single-event owner that has no global DTM cleanup dependency.
EOF, skip, terminal stop and post-handler queue retirement need distinct paths.

## Cleanup dependency recovered

ROM40029c48..9c and archive relocation-bearing r_lld_test_cleanup agree:
read global lld_test_env; only TX mode (environment38=1) reads allocated buffer
handle36 and calls IP+208 or+204 according to raw argument. All non-null modes
call module+272 on the global environment and then clear its global pointer.
RX therefore has no TX buffer-release branch, but cleanup still frees the
44-byte global allocation. This is further evidence against delegating this
cleanup for component static jobs. No native prototype is added. Evidence:
20261002_rx_owner_cleanup.dis and20261001_firstthird_lld_test_archive.dis.
Target object compiled successfully; final image unchanged because the unused
pure routine is discarded by the linker. No flash or RF experiment needed for
this offline boundary. Next recover start callback's hardware submission stores.

## Event-start reconstruction and cancellation distinction

Fresh20261002_rx_owner_start_cancel.dis covers ROM40029ccc..40029f14.
Archive relocation-bearing start export agrees with stores. Start verifies the
supplied object against global lld_test_env; maps record0, derives mode from
record0 low5, invokes IP+532 with(0,mode), invokes module+480 for coexistence,
updates only record controlbits7/6, then builds a stack program image and calls
IP+1736. It sets globalenv42=1 after the call with no return-status receipt.
This last store is not proof that hardware accepted an event.

Implemented c3_rx_record_re_start_plan for the record-control/program-image
stores only. It copies env4 coarse, env16duration, env22priority, resolved
callback word; fine/context zero, bytes22/23=00/0f, selector24 and flag25 zero,
byte26zero and option28zero. Bytes27,29..31 are not initialized by this ROM
path. The pure builder preserves supplied prior bytes there, rather than
reading uninitialized C memory. It does not invoke helper tables, map records,
set env42, or submit hardware. Component preconditions reject non-RXmode,
invalid time, zero duration, nonpending state or unresolved callback. These
are conservative API checks, not assertions that native has identical checks.
Host sanitizer test verifies exact instruction-derived image, untouched holes,
transactional failure and composition with the recovered common-producer plan.

The arbiter cancellation callback40029e66 is different from program-queue skip.
It expects globalenv42=0, increments priority22 by rwip_priority13 and reinserts
through IP+1712. It does not drain RX, freeenv or publish a program descriptor.
Thus cancellation of an unpublished pending object must not manufacture a
native program-retirement receipt. A published skip retains queue ownership
until genuine retirement. The current single-job adapter previously passed
skip4 to native DTM callback, which asserts on that status. Fixed it to retain
FINISHING/native_pending and record failure counters, without delegation,
requeue or release. This is a fail-closed diagnostic path, not completed skip
recovery. An observed skip must stop and be analyzed before continued RF work.

## Resolved start helper: not a PHY selector

IP-table relocation+214hex identifies r_lld_test_set_tx_power, but its name is
only a hint. ROM40029bd2..c46 shows actual effect: pass(mode,activity) to
rwip_rf+28, read record(0x400+90*activity)+24, preserve its upper byte and OR
the helper return into the cleared low byte. Native start supplies activity0
and record mode low5. The helper return width/range and RF function side effects
remain UNKNOWN. Do not omit this write or reinterpret it as PHY selection.
Evidence20261002_rx_owner_mode_helper.dis and IP relocations. The pure start
plan intentionally does not model this unresolved helper effect.

## RF table resolution and normal-mode constructor experiment (2026-10-17)

CONFIRMED static evidence: archive r_rw_rf_init +0x50..0x58 loads module
entry +488 (384+104) and stores that pointer into rwip_rf +4. Module-table
relocation +0x1e8 is r_rf_force_agc_enable. The pinned ROM trampoline
40001408 jumps to4002e074; that body is exactly8082 (ret). The archive body
also consists solely of ret. Thus the native constructor's argument0 and stop's
argument1 do not themselves alter RF registers through this pinned target.
This conclusion does not cover a runtime replacement of rwip_rf or its table;
the implementation retains the original indirect call. RF calibration, PHY,
coexistence helpers and rwip_rf+28 are separate paths and remain unchanged.

Added default-OFF C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE. It requires the
replacement constructor, normal-format conversion, control clearing and native
allocation guard. Before acquiring ownership it refuses inherited mode bit14,
stop bit26 or control bit27. It omits the stock constructor's transient bit14/
bit27 setters. First event conversion requires bit14 already clear for this
profile instead of requiring set; activity format, AA/CRC, PHY and window
programming follow the existing path. Native stop/EOF behavior is unchanged.
This tests whether the temporary global test-mode transition can be removed;
it neither enables ACL admission nor claims simultaneous ACL/BIS operation.

## Retired-only stop reconstruction and completion control (2026-10-18)

CONFIRMED static evidence, pinned archive stop_hack versus ROM:

| Evidence | Arguments / effect |
| --- | --- |
| ble_dtm_funcs_reset +0x08..0x10 | Writes archive stop_hack to IP+540, overriding initial ROM pointer |
| f_hci_le_test_end_cmd_handler +0x10..0x16 | Calls IP+540 without preparing arguments; a0=0 means stop accepted; nonzero follows HCI error response |
| stop_hack +0x10..0x1a / +0xce..0xd4 | OSI+20 entry / OSI+24 exit calls, no prepared arguments |
| +0x32..0x3a | RF+4 with a0=1; pinned target previously resolved to ret |
| +0x3c..0x44 | Clears mode bit14, before testing state42 |
| +0x46..0x4e | State0 inactive branch; state1 separate active stop branch |
| +0x5e..0x6e | IP+1720 remove(object,0); native ignores returned value |
| +0x74 | Whole-register zero at600310d0 in inactive branch; ROM does it before state branch |
| +0x78..0x88 | Module+200 r_ke_msg_alloc with a0..a3=(522,0,255,4) |
| +0x8a / +0xb2 | Parameter byte0=0 and halfword2=packet count; no native structure typedef inferred |
| +0x98..0xaa | RX count is mapper(0x400)+74, read as16bits |
| +0xb6..0xc0 | Module+224 r_ke_msg_send(parameter pointer), transfers native message ownership |
| +0xc2..0xcc | IP+500 cleanup(0) |
| +0xea..0xf6 | Active branch sets mode bit26 and state42=2; NOT reconstructed by retired stop |

Default-OFF RX_PRESERVE_GLOBAL_CONTROL observes600310d0 at owned completion
but omits its whole-register clear. Before either default clear or optional
observation, require dispatched arbiter+8 to match our nonnull environment.
Mismatch retains the reservation and reports failure. No saved register value
is blindly restored. The diagnostic logger runs only from normal tasks.

Default-OFF RX_REPLACE_RETIRED_STOP installs at IP+540 only for known ROM,
known archive, or its own target. It requires normal-mode constructor, owned
retirement, control preservation and replacement cleanup. Unrelated environments
delegate the saved native handler. Our environment must be RX, state42=0,
allocated and independently stop-retired; otherwise return the native-observed
status12 and retain ownership. Never perform an active stop on an unretired job.
It retains native OSI exclusion, RF helper call (requiring exact pinned target),
remove, message transport and cleanup ordering. It omits mode/control writes.
The native four-byte control message allocation remains in the HCI command task,
not ISR, event callback or packet path; no per-frame allocation is added.
Native HCI TestEnd count remains its original16-bit template-record counter,
not a new claim about total BIS SDUs. Link checker verifies caller fingerprint,
helper slots and reconstructed function presence; runtime receipts are separate.


## Runtime RF/RMA/RTP closure — 2026-10-18

Read-only runtime inventory resolves part of the earlier helper UNKNOWNs.
C3v0.4/controller51d9dfd; archive/ROM identities unchanged. Symbol names were
crosschecked against table relocations, ROM veneers and actual instructions.

| Edge | Observed target / evidence | Writes in inspected path |
|---|---|---|
| modules+480 | 40000be0→ROM4002e30c, get-ant callsite with a0=raw format,a1=activity,a2/a3=stack output bytes | Output bytes only; child lookups/fallback below |
| modules+476 | 40000bd0→4002e2ca, raw index lookup | Reads g_rma_rule_db; writes supplied output bytes only |
| modules+464 | 40000bcc→4002e19a, raw format lookup | Reads rule DB; calls format conversion, writes supplied bytes only |
| modules+524 | 40001430→4002e5fe | Bounded ROM lookup, no stores/calls |
| platform+56 | 40001578→40031464 | Returns sdk_cfg_opts pointer; getter reads bytes28/29 |
| rwip_rf+4 | 40001408→4002e074 | ret; native call remains |
| rwip_rf+28 and modules+520 | IRAM r_bt_rtp_get_txpwr_idx_by_act_hack, equal runtime pointers | Reads RTP rules/config; local stack output/index only |
| modules+516/+504 | 40000bf4→4002e56e /40000bf0→4002e460 | RTP rule lookup, stack output only; format child uses modules+524 |
| platform+244 | IRAM r_sdk_cfg_priv_opts_ext_get | 10-byte address-return leaf; hack reads byte1 |
| platform+188 | 40000ccc→40006976 | Existing qualified EMI mapping; see emi_mapping.md |
| IP+532 | 4000132c→40029bd2 | Reads rwip_rf+28 index, maps selector0x400; writes halfword at90*ID+24 preserving high byte |

Important correction: rwip_rf+28 is NOT directly the r_rf_txpwr_cs_get entry.
Archive r_rw_rf_init+0x1c..0x4e copies modules+520 into rf+28.
ble_base_funcs_reset+0x14..0x20 patches modules+520 to the IRAM RTP hack.
That hack uses platform+244/byte1, unlike the original ROM implementation's
platform+56/byte30. Runtime inventory confirmed this distinction.

CONFIRMED for this inspected helper closure: no global RF/MMIO stores were
found; setters here update the selected exchange-memory record. Keep native
calls/rules/calibration intact. This is not proof that the shared programmer,
PTI paths, scheduler conflicts or arbitrary controller revisions are safe.
Template0 must still be excluded from any live ACL backing.

The task-only inventory captures thirteen live targets after radio retirement;
no helper is called by that inventory. Optional RX_PINNED_HELPERS checks all
those targets at constructor/event start before using their audited semantics.
Pointers are compared to linked symbols, not hardcoded IRAM addresses. It
refuses a different runtime helper closure. No undocumented C ABI prototype
or RF setting was introduced.
