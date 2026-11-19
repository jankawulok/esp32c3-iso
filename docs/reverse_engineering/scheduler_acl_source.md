# ACL callback and programmer source agreement

2026-11-14. Static evidence and task/offline consistency checks only. No native
callback, flash, route activation or device test in this batch.

## Artifact identities

IDF commit `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
ECO3 ROM ELF SHA256 `19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`.
Freshly extracted `lld_con.o` SHA256
`258b50e0f6e7e0a2a98ce7d47cbfb0e0fa58f99c8c1905359fb45aa90bf66388`.
Last tested silicon elsewhere: C3 revision0.4; not newly queried here.

REA session reports Ghidra unavailable because the configured full-JDK path does
not exist. This batch uses original GNU disassembly and relocations; no new
Ghidra or REA decompilation result is claimed. Extraction, disassembly and hashes
remain `/private/tmp/c3-sched-acl-source-evidence`, outside Git.

## CONFIRMED instruction data flow

| Original evidence | Observation |
|---|---|
| ROM4001b652..692; archive r_lld_con_start+0x3c..48 | Index lld_con_env by incoming ID*4, allocate156 bytes and store the resulting pointer in that entry. |
| ROM4001b6c2..6e2; archive constructor+0x80..8e | Populate node+24/+32 from IP+840/+828 and store ID at environment+142. Relocations identify start/canceled callbacks. |
| ROM4001acd2..ad08 | Read ID at environment+142, multiply by90 and access mapper(0x400)+90*ID. |
| ROM4001b0f6..13a | Program input callback from IP+856, time from environment+4/+8, duration+16, token/context=ID, priority+22, activity input byte24=ID. |
| archive sch_prog_ble_push_hack+0x9e..c4 | Hardware descriptor+8 receives (0x400+90*input_activity)>>1. This is an EM halfword offset, not a CPU pointer. |
| native common programmer and c3_program_re reconstruction | Software slot holds coarse+0, frame callback+4, token+8 and valid marker+12. Hardware time occupies+2/+4 and inverted fine+6. |

IP relocations+33c/+348/+358 identify canceled/start/frame callbacks respectively.
These are offsets into the table, not portable source structures or new native
function prototypes. Runtime ECO/wrapper targets must still be established from
the actual installed table; a symbol name alone is insufficient.

### Cleanup ordering matters

CONFIRMED: ROM400196a8..b0 loads the table pointer and calls module+272;
modules_funcs relocation+110 identifies r_ke_free. ROM400196c4 clears the table
entry afterward. Archive cleanup+0x5a..76 has the same call-before-clear ordering.

A nonnull copied lld_con_env entry alone is therefore not allocation lifetime
proof. This is a static ordering finding, not an observed race or crash: whether
another observer can see the intermediate state depends on real serialization,
allocator behavior and entry context. Do not infer an exploitable window or
replace a protected observation scope with pointer equality.

## Implemented private checks

`c3_sched_acl_source.c` reuses the existing component-owned ACL timing/identity
snapshot. It retains that classifier's single-ACL, count<=10, raw manager-state9,
record-tag and link-mask restrictions. A supplied independent observer epoch must
match the tracked snapshot and have the observer's valid quiescent ticket shape.
Equal ticket values do not authenticate capture scope or controller lifetime.

`c3_sched_acl_source_matches` compares START/CANCEL requests with a caller-copied
156-byte ACL environment and recorded callback, geometry, priority, link ID and
raw state fields. It reads bytes without native structure casts and accepts an
unaligned copied buffer. It does not validate all producer-private fields merely
because a full allocation-sized snapshot is supplied. Alarm/planner domains
refuse. Engine callback identity must separately pass callback_owner_matches.

`c3_sched_acl_publication_matches` ties one independently selected software slot
and copied hardware descriptor to frame callback, ID token, coarse/fine time and
EM control-record selector. It never interprets slot coarse time as backing.
It neither selects a live queue slot nor derives a mapped CPU pointer. The
existing mapper may use different page mappings; no base-address arithmetic is
introduced here. No backing lease or retirement is inferred from a match.

There is no default caller, native memory access, state write, allocation, logging
or ISR promotion. Native awake/lifetime/route/context, protected capture, backing
lease and exact queue scope remain prerequisites to actual invocation.

## Fixed stale-geometry gap

The preceding engine callback ownership check verified retained identity and
callback operands, but did not compare copied node geometry with current engine
geometry. A retry could therefore leave an old native coarse/fine/duration/
priority image while matching the callback address. That is a missing guard,
not a live observed failure: the path was never installed.

`c3_sched_callback_owner_matches` now decodes the copied common prefix and refuses
unless its start time, duration and priority equal the committed current record.
It does not perform native retry writeback; a missing writeback must refuse
rather than silently execute the original schedule.

## Verification / next experiment

Focused strict-warning ASan/UBSan tests PASS:6250 ACL producer combinations
(10 IDs times625 fine values) cross-check against the reconstructed common/BLE
programmer output. Truncated copies, stale/untracked epochs, callback/node/field
mismatches and changed hardware time/EM selectors refuse. Engine sanitizer suite
also passes with copied-geometry mutations refused during actual model dispatch.
A real model-retry regression rejects the old source geometry, then accepts
corrected copied evidence; no native write is used to obtain that result.
Full host/target build receipts are recorded in docs/validation.md.

UNKNOWN: hardware execution, callback WCET/IRAM closure, complete producer-private
state, actual allocation/backing lifetime and awake/sleep/coexistence handover.
Next bind these checks to a protected native capture/entry owner and independently
observed programmer publication. Do not use the new predicates to relax existing
ACL-idle, queue or backing-retirement guards.
