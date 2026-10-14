# Controller reconstruction assessment — 2026-10-02

## Evidence and current boundary

IDF fff9895c82d744c7237be8847347bdd1b07c6643. Assessment only; no firmware,
flash or radio change. Current startup error remains unresolved.

CONFIRMED: C3 binary repository README explicitly licenses its Object-form
libraries under Apache2.0 and supplies LICENSE. Apache2.0 sections2/4 permit
derivative works subject to licence/notice/modification obligations. The local
H4 repository has README and NOTICE but no standalone LICENSE; public upstream
listing agrees. H4-wide licence coverage and chip ROM coverage should not be
inferred solely from the C3 library licence. This is provenance accounting,
not a claim that technical reconstruction is prohibited.

CONFIRMED: Ghidra exports exist for C3 scheduler/LLD/programming and H4 ISO
record construction/submission/completion. These are inferred pseudocode,
not recompilable recovered source. Observed problems include excess arguments,
misinferred return types, unresolved external table calls, overlapping globals
and invalid instructions in one export. Renaming variables improves readability
but cannot establish structure width, signedness, calling convention, ordering
or volatile access semantics. Original instructions and relocations remain the
reference. Compiler output need not be byte-identical, but behaviour must match
at the verified boundary, including error paths and shared ownership.

## Recommended reconstruction boundary

Reconstruct a dedicated receive LLD/event owner in plain C inside this component,
using C3 hardware programming semantics and H4's separate opportunity records,
submission ledger and deferred completion model as architectural evidence.
Retain NimBLE, controller boot, calibration/PHY, encryption/ACL, coexistence,
sleep and the qualified common scheduler/program queue initially.

This would replace the current global DTM-fixture lifecycle rather than keep
adding per-job behaviour to its callbacks. It may remove software ownership
constraints; it does not prove the baseband error8000 disappears or that H4
hardware capabilities exist on C3. Hardware format/timing/IRQ contracts remain
necessary with a completely new controller as well.

## Ordered work

1. Build a bounded dependency/call graph for C3 DTM event start/end, scheduler
   programming and RX retirement, and corresponding H4 opportunity ownership.
2. Annotate Ghidra projects with evidence-backed names/types; maintain raw offset
   access for unconfirmed layout fields. Do not compile exported pseudocode as-is.
3. Reconstruct one small C3 routine with verified inputs/outputs and MMIO order.
   First validate it offline against instruction-derived vectors/traces.
4. Compile a separate object; inspect emitted code, sections and dependencies.
   Resolve redirects through known table slots, linker interception or an
   isolated copied archive. Removing/replacing archive members requires auditing
   every defined symbol/relocation and internal call, not just one symbol name.
5. Start with an equivalent single-event replacement; bounded live qualification
   must preserve startup, shutdown and native queue/RX ownership.
6. Implement grouped first/third jobs with separate backing and one explicit
   reservation owner; keep native retirement distinct from callback completion.
7. Add continuous clock tracking and loss recovery, then broader BAP/ISOAL
   compliance. Full controller replacement is a separate, much larger fallback.

Go/no-go: complete native dependencies, accepted single-event behaviour and
stable ownership before grouped RF. The unresolved startup assert must remain
visible; never manufacture a hardware-error callback to suppress it.

References: ghidra_workflow.md, h4_iso_preparation.md, scheduler_layout.md,
radio_pair_preparation.md, C3 library README/LICENSE, H4 README/NOTICE,
https://www.apache.org/licenses/LICENSE-2.0.
