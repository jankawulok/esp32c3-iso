# Global scheduler native-adapter audit — 2026-11-13

No flash or runtime interposition. Fresh C3 archive SHA-256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Fresh `sch_arb.o` SHA-256:
`c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c`.
Read-only extraction/disassembly output is outside the repository.

`tools/audit_scheduler_archive.py` inventories scheduler relocations and raw
indirect call sites with member/section identity and before/after artifact hash.
It deliberately does not call local .L labels function names or claim a complete
call graph from relocations. ROM/internal pointers remain separate evidence.

CONFIRMED in archive `arch_main.o` `.text.ble_base_funcs_reset`: relocations load
`r_sch_arb_event_start_isr_hack`, `r_sch_plan_set_hack`,
`r_sch_prog_end_isr_hack` and `r_sch_prog_ble_push_hack` and instructions store
these values through the initialization pointer chain. This confirms writable
initialization routing in this pinned archive, not arbitrary safe override or
complete event-producer interception. Full table identity, live installed values,
callback ABI and reset reinstallation must be verified before routing changes.

No direct arbiter insert/remove relocation appeared in the archive scan. This
is not evidence those functions are unused: ROM and indirect paths require
separate tracing. The global replacement must account for alarm/plan/slice and
programmer bypasses as well as arbiter insert/remove/start/cancel.

REA skill used. REA opens the extracted RISC-V ELF object, but its analysis
provider rejects relocatable RISC-V targets, and the configured JDK26 path is
missing. JDK27 is installed locally. No client configuration was changed and no
REA decompilation is claimed. Native objdump remains usable; these tool failures
are not hardware limitations or a reason to abandon direct disassembly.

Current implementation remains offline: calendar/registry admission,
prepare/start/independent completion and bounded cancellation dispatch. Native
runtime takeover is NOT complete. Remaining prerequisites include verified
producer interception, multiple physical backing/programmer contexts, exact
callback dispatch, timer/sleep/coexistence ownership and no-flash target builds.
Hardware qualification must later establish all event-family behavior; host
models alone cannot establish complete replacement.

## IP-table route inventory

Fresh `ip_funcs.o` relocations confirm slots6a0..730 for arbiter, programmer,
plan, alarm and slice functions; BLE push7a8, BT push7ac, insert hook860,
planner hook864, and programmer-reset/end/state helpers8fc..920. The
arbiter insert is6b0, preparation timer6b4, remove6b8, cancellation ISR6bc;
start ISR6a8. Offsets are original table relocation positions, not declarations
of a guessed C function-pointer structure.

`tools/audit_scheduler_routes.py` emits exact hashed artifacts, relocations,
and ROM load-offset candidates for each slot. Candidate load offsets alone do
not establish pointer provenance, call reachability or a safe interposition ABI.
All evidence files remain outside Git. No callback prototypes were added.
Global ownership needs coverage beyond the insertion wrapper, including the
preparation timer/ISR, cancellation, plan/alarm/slice interactions and native
programmer bypasses. Retaining programmer/LLD execution is still intentional;
replacing arbitration is not equivalent to replacing the whole controller.

## Privacy renewal is a separate producer

CONFIRMED original-ROM instructions at4001ff90..ffa2 load `r_ip_funcs_p`
(3fcdff8c), then slot6b0, then `jalr a5` in
`r_lld_rpa_renew_evt_canceled_cbk`. This verifies one actual indirect insertion
route, not merely a matching load offset. It demonstrates that an event inventory
limited to advertising/scan/ACL/ISO misses private-address maintenance. Added a
separate `C3_SCHED_PRIVACY` family to component records and admission tests.
No native callback declaration or runtime interception added.

ROM slot-offset scan reports29insert candidates,26remove candidates and8generic
program-push candidates. They span advertising/auxiliary, connection, initiating,
privacy renewal, periodic advertising, scanning, periodic sync and test paths.
Candidate counts are not proven distinct producers or complete reachability.
