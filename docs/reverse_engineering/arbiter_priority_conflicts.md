# Native conflict classes and pairwise priority decisions

2026-10-24. Static reconstruction for shadow policy. No new hardware result,
RF admission change, priority override, cancellation or arbiter takeover.

## Evidence

Cross-checked original archive objects with the actual rev3 ROM ELF and a fresh
read-only Ghidra export. The linked experimental ELF resolves `r_sch_arb_insert`
to the ROM veneer0x40001500 (our wrapper is separate); it does not link the archive
insertion body. This previously documented distinction must remain explicit.

| Input | SHA256 |
| --- | --- |
|sch_arb.o|c7ff875fcb992124742bea70ae3928f341c654a501f6d6398ffd249cd7c7bb4c|
|ip_funcs.o|35bf1397b345490752f4417a38e86588f28ca6f8ae1fc6dfe072fac8afc0848f|
|rev3 ROM ELF, esp-rom-elfs20241011|19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c|
|fresh focused ROM Ghidra export|4272632f835dfc52095f402eff4457e5c4709ba6192e7596c4028ea04f81d182|

Ghidra12.1.4 headless opened the existing `c3_rom` project read-only, no analysis
or input rewriting; GNU objdump/readelf supplied instruction/relocation checks.
REA native adapter remains unsupported for these inputs; no REA artifact evidence
is claimed. Original binaries and generated exports stay outside Git.

ROM routines checked:

-Conflict:0x4002f94c..0x4002f9fe.
-Timer:0x4002fb70..0x4002fbf8.
-Insertion:0x4002fc42..0x4002ff2c.
-Deferred callback dispatch:0x40030126 onward.

IP table relocations identify0x6a0=conflict check,0x6a4=element-cancel/retry helper,
0x6b0=insert,0x6b4=timer programmer,0x860=archive insert hook. The last relocation
alone does not establish ROM hook usage. ROM insertion has no archive-style
pre/post0x860 calls; do not install a hook based on archive evidence.

## Six conflict classes: CONFIRMED static arithmetic

A is incoming candidate, B is the current examined node. Native inputs use
coarse/fine fields+4/+8 and duration+16. For valid times within an unambiguous
comparison horizon:

| Code | Relation |
| --- | --- |
|0|A ends at/before B starts.|
|1|A starts before B, overlaps it, and ends at/before B ends.|
|2|A starts before B and ends strictly after B.|
|3|B starts at/before A and ends at/after A; includes identical intervals.|
|4|B starts at/before A, overlaps it, and ends strictly before A.|
|5|B ends at/before A starts.|

End-to-start touching is not overlap. Equal ends belong to1or3 according to
start ordering. The original uses modulo28-bit coarse differences and signed
integer divisions by625/-625. Our geometric shadow helper explicitly rejects
exact half-wrap coarse separation instead of claiming a general ordering there.

`c3_iso_scheduler_native_conflict()` operates on our request records, not native
structures. It was compared against a separate instruction-derived arithmetic
reference over420000cases: all625fine phases, coarse offsets-3..3, both ordinary
and wrapping time, fine endpoints and625/1198/3000/400000HUS durations. Explicit
boundary cases cover all6classes, equality and touching. This does not execute
ROM on a CPU and does not test RF timing.

## Pairwise insertion decisions: CONFIRMED branches

Actual ROM priority bytes are loaded at0x4002fdf6/0x4002fdfa. The unsigned strict
comparison is0x4002fdfe; active identity check uses arbiter+8 at0x4002fe02..06.
Option mode is exactly the raw upper2bits of the node+20 halfword. Public meaning
of those modes is not assigned here.

| Condition | Pairwise action |
| --- | --- |
|Relation0|Stop scanning before this node.|
|Relation5|Continue beyond this node.|
|Candidate priority strictly higher, B is not arbiter-active|Mark B in a displaced pending sublist. Stop for relations1/3; continue for2/4.|
|Otherwise, raw option mode nonzero|Move candidate coarse time after B's end, preserving fine, then continue with deadline checks.|
|Otherwise, fixed mode0, higher priority, B active, relation3|Stop comparison without displacing B.|
|Same active conditions, relation4|Continue to pending head without displacing B.|
|Other overlapping cases|Refuse.|

The displacement stop rule is native `(relation & 0xfd)==1`, checked at
0x4002fe14..1e. Option-based shifts occur0x4002fe6a..9c. The active exception
occurs0x4002fe9e..b8. Equal priority never takes strict-higher displacement.

**Active exclusion means no pending-sublist displacement of that active node;
it does not mean every nominal overlap with an active reservation is refused.**
The exception is not evidence that the baseband can run overlapping RF events.
Do not use it to bypass programmer, retirement or ACL protection checks.

On successful whole-list selection, ROM extracts the displaced sublist to
arbiter+12, inserts the incoming node, and invokes IP+0x6a4 to process deferred
nodes. Modules relocations resolve0x24=extract_sublist,0x48=push_back_sublist,
0x4c=push_front,0x30=insert_after. Cancel/retry processing and callbacks are part
of the lifetime contract; priority is not merely a sort key.

`c3_iso_scheduler_native_pair_action()` models one pairwise branch only. Its
explicit branch-table tests include strict/equal priority, active/nonactive,
mode0/nonzero, displacement stop/continue and invalid input. It does not perform
list mutation, initial/latest-time checks, option aging, callback delivery,
hooks, timer ownership or programmer admission. No runtime caller is enabled.

## Timer/cancel ROM follow-up

The previous archive-derived200us rearm-clamp arithmetic also agrees with the
actual ROM timer: add400fine HUS at0x4002fb8a; coarse wrap normalization through
0x4002fba4; subtract programming delay at0x4002fbbc..cc; clamp with native
0x07fffffe threshold through0x4002fbf8. Empty-list sentinel remains(-1,0).
The pure timer helper is still not connected to the live timer.

ROM deferred callback dispatch pops the node at0x40030182 and calls node+32 with
node in a0 at0x40030198..9e. Its assert source line is967, versus979in the archive.
The retained-count/signed-byte loop agrees in behavior. This is a concrete reason
not to copy archive offsets/line numbers into ROM evidence records.

## Limits and next steps

The models are component-owned plain C and allocation-free. The normal/experimental
live backends retain their existing policy and native arbitration. Host and target
builds PASS, including ASan/UBSan for the differential reference. No flash.

Before replacement arbitration or native ACL displacement, still recover:

-Complete deadline/option aging and list-order invariants over more than one node.
-Callbacks already executing during remove/cancel and reset/sleep interactions.
-All direct/ROM/function-table callers and bypasses of the chosen replacement seam.
-H4 equivalent arbitration/cancel routing; known H4 record isolation does not prove
  these exact priority/option rules are shared.
-Final BIS2 admission reason distribution on hardware.
