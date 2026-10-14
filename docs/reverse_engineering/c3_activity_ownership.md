# C3 activity ownership recovery — 2026-10-01

## Shared RX retirement guard implementation

Added rx_claim/rx_retired to the fixed job pool. Exactly one job may hold the shared native cursor at a time. Claim requires matching activity and cursor0..9; either QUEUED or FINISHING may drain RX. Retirement requires the actually observed next cursor, including9->0. Wrong token, unchanged cursor and competing job claims fail without releasing ownership. Pending RX blocks that job's native-release transition and preparation of another pair. This is component bookkeeping; it does not itself check, copy or free any native descriptor. All native consumers must be serialized by the eventual backend.

CONFIRMED archive r_lld_test_rx_isr+18..34 supplies activity0 to IP+676, and for each positive return calls IP+680 then loops. ip_funcs.o relocations name r_lld_rxdesc_check/free. CONFIRMED ROMfree4002010a..116 advances p_lld_env+216 modulo10. Native frame ISR40029f88..92 first removes its arbiter object with mode1; the DTM callback only dispatches statuses0/1/2, with other values on a diagnostic path. A custom callback must handle scheduler skip4 separately and cannot reuse DTM dispatch with arbitrary job context. Native removal is before DTM requeue; it is not proof all RX descriptors have already been retired. Evidence:20260929_dtm_async/lld_test_disassembly.txt,rxdesc_free_disassembly.txt,20261001_firstthird_assert_frame.dis and ip_funcs.o relocations.

Native check/free have pool management side effects. Do not model them as passive ownership-bit reads or manually clear a bit instead of calling native retirement. Tests validate component ownership transitions only; actual per-activity RX retirement remains unqualified.

## Fixed first/third job routing core

Implemented c3_radio_jobs.c/include/c3_radio_jobs.h: two component-owned jobs, immutable metadata during native ownership, generation-tagged callback context and PREPARED/QUEUED/FINISHING/DONE transitions. RX2 requests polling; EOF0/1 requests polling and completion; skip4 requests completion without polling. Stale tokens, double EOF and callbacks before publication are rejected. Reuse requires backend confirmation of native release. No allocation, logging, controller calls or MMIO writes. Caller MUST serialize preparation and callbacks, including native submission followed by marking QUEUED; the module supplies no lock. Tokens repeat after the31bit generation cycle, so backend quiescence remains required.

CONFIRMED native programmer40030eee loads descriptor+16 and40030efe stores it in software queue+8; callback pointer is separate at queue+4. Radio backing selector is descriptor byte24. This supports independent job-context routing in software, not yet hardware qualification. Evidence: evidence/20260930_rxnormal_program_rom.dis and scheduler_layout.md.

## Mode-specific radio field +4

CONFIRMED r_lld_test_start request byte0 selects direction. Direction1 follows TX setup: platform slot196 returns a pointer-shaped value stored at mapped record+4 at4002a47c. RX direction0 follows4002a79a: request byte4 minus1 shifts left2, checked against mask0x0c, then OR0x1000 and stored at+4 at4002a800. Tested2M request byte4=2 produces0x1004, agreeing with live snapshot bytes04 10 in20261001_firstthird_disabled_c3.log. Evidence: evidence/20260930_rx_test_constructor_rom.dis.

Offset+4 is therefore not universally a pointer; clearing it as pointer state would destroy RX configuration. Full90byte cloning remains unqualified: other mutable fields, descriptor ownership and synchronization remain UNKNOWN. Snapshot+6..11 resembles the local address, but its lifetime/aliasing must be recovered before naming it permanently. No new native prototype or record C layout adopted.

Read-only ROM/archive investigation, no new controller calls or firmware writes. ESP-IDF commit fff9895c82d744c7237be8847347bdd1b07c6643; attached chip revision0.4.

## CONFIRMED allocator behavior

ROM r_llm_activity_free_get4002c5a8 receives a writable byte pointer in a0, zeros it, scans68byte records from p_llm_env+8 for byte+64==0, bounded by platform accessor+56 returned byte+13. It returns a0=0 on success,7 on exhaustion. It clears24bytes at record+40, sets halfwords+48/+58 to1650, clears MMIO6003132c+4*index, and calls module slots472/512 with index. Archive relocations identify those slots as r_bt_rma_deregister_rule_cs_idx and r_bt_rtp_deregister_rule_cs_idx. This is a mutating operation, not a read-only getter. It does not set byte+64 busy; two calls without a caller transition can select the same slot. No C prototype added.

ROM r_llm_activity_free_set4002c698 clears the same MMIO word, clears record+64, then tailcalls IP+1780 with record+12. Relocation identifies r_sch_plan_rem. This is not merely a boolean release.

Archive llm_adv.o hci_le_set_adv_param_cmd_handler+d8..f6 calls IP+1196 (relocation r_llm_activity_free_get) with sp+3, checks returned status, then passes returned byte to IP+1356. At+230..246 it recomputes the68byte record and writes byte+64=1. This confirms caller-owned state transition for advertising; value1 is not a generic custom-radio reservation recipe. Additional constructor/rollback and synchronization requirements remain UNKNOWN. Evidence:20261001_c3_activity_allocator.dis and20261001_c3_adv_activity_caller.dis.

## CONFIRMED RX activity routing

ROM r_lld_rxdesc_check4002022c saves input a0 in s8. Current completed20byte descriptor is selected using p_lld_env+216 and mapper0x1000. At400203aa..b0, descriptor halfword+12 shifted right11 is compared with s8; mismatch returns0 without claiming the descriptor. Thus native checker supports activity distinction; DTM wrapper hardcodes0 rather than checker inherently restricting it. Completion bit at descriptor+0 bit15 is checked first. Exact mode-specific consumer/ISR dispatch, initialization and pool ordering must be preserved. Evidence:20260929_dtm_async/rxdesc_check_disassembly.txt.

## Next implementation boundary

Recover IP+1356 initialization and release/rollback call sites, plus LLD activity-specific frame callback/RX pool dispatch. A fixed three-entry adapter can then use qualified activities if their reservation and lifetime are established. Do not use advertising state1 for custom activities, call the allocator from ISR, or queue three references to mutable activity0. These findings establish software mechanisms to investigate; they do not prove a hardware blocker or all-copy reception.

## Constructor and callback follow-up

CONFIRMED IP+1356 relocation is r_llm_adv_set_dft_params, not generic activity initialization. ROM4002acba indexes68byte LLM slot, asserts old record pointer is null, calls modules+200 with a3=26 and stores returned pointer into slot+0. modules_funcs.o relocation+0xc8 is r_ke_msg_alloc. This allocates advertising parameters, so omit it from an allocation-free custom radio callback path. Evidence20261001_c3_adv_defaults.dis. A custom LLD activity need not pretend to be an advertiser; LLM slot bookkeeping and baseband backing are distinct layers. Whether custom exclusive radio ownership needs LLM reservation remains UNKNOWN.

CONFIRMED r_lld_sync_frm_cbk40028fdc takes activity from incoming a1 and status from a2, stores original a0 separately. Status0/1 dispatches IP+332 EOF with a0=activity,a1=original a0,a2=0/1; status2 dispatches IP+336 RX with a0=activity; status4 dispatches IP+340 skip. Relocations identify EOF/RX/skip. RX40028f04 indexes lld_sync_env[activity] and passes activity to IP+348 r_lld_sync_process_pkt_rx. Native DTM callback instead routes to its global test environment. These are raw register contracts checked against instructions, not guessed C layouts. Custom callback routing is feasible in software; native sync callback cannot be used without its matching environment. Evidence20261001_c3_sync_dispatch.dis (dispatch continuation checked through400290b2).

Implementation preparation: copied packet metadata now records the zero-based selected subevent latched at RX start. Task timestamp analysis uses that saved subevent and rejects out-of-range values, rather than deriving it from compile-time policy/eventcounter. This allows future individual opportunities to carry their own timing association. It does not arm additional activities or change radio timing.
