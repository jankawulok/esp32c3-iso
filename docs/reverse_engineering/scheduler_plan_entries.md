# Planner native entry adapters — 2026-11-15

Implemented eleven remaining planner entry adapters, excluding initialization
(IP+6e0, handled by the separate lifecycle group). These use the recovered C3
planner algorithms/codecs rather than calling stock planner functions.
All native entry execution is default OFF. No route installation, device access,
firmware flash, native callback call or diagnostic trap was performed.

## Evidence and exact register routes

Original artifacts are the pinned C3 ECO3 ROM and controller archive documented
in [planner reconstruction](planner_scheduler.md) and
[query codec evidence](planner_native_adapter.md). Existing read-only Ghidra
export was cross-checked with original instructions/relocations. Decompiler extra
parameters carried only to assert/debug paths are not treated as ABI inputs.

| Slot | Native normal input and result | Adapter |
|---|---|---|
|6d8 chk|a0 compact check14, tailcalls offset(1,0,0,a0), returns raw0/1/3|`chk`|
|6dc wrap|no input, update registered offsets, no time-MSB toggle|`wrap`|
|6e4 interval|a0 query24, write selected interval+20, no supported return contract|`interval`|
|6e8 offset max|a0 period,a1 width,a2 offset,a3 tag; maximum in a0|`offset_max`|
|6ec offset|a0 mode0/1,a1 secondary,a2 query32 or a3 check14; raw0/1/3|`offset`|
|6f0 range|a0 tag,a1 mode,a2 period,a3 width,a4/a5 independent endpoint pointers; raw status|`position`|
|6f4 removal|a0 node, extraction boolean in a0; NULL/absent0, removed1|`remove`|
|6f8 request|a0 query32; interval then max/min-width offset passes, raw result|`request`|
|6fc set|a0 node28, no supported return contract; explicit profile below|`set`|
|864 hook|canonical `li a0,0;ret`, ignores every incoming argument|`hook`|
|908 conflict|a0 node28, check/optional tag notification, no append|`conflict`|

ROM40030668..67c confirms chk's exact tailcall operands. ROM400301ce..294 saves
four offset-max inputs in a0..a3; the core supports zero-extended16-bit tag domain
and refuses unsupported high raw values before narrowing. ROM400305f8..60e
forwards the node to list extraction. The shared original co-list extraction
null-target behavior returnsfalse for empty/nonempty lists; this adapter preserves
that raw0 result without dereferencing NULL or changing the registry.

Original ROM set40030558..5f6 checks and notifies *before* append. The installed
archive `r_sch_plan_set_hack` is append-only. This is not inferred from a name:
its original relocations/instructions consist of list-root setup and modules+44
append. Native binding explicitly selects `C3_PLAN_SET_ROM_COMBINED` with original
thunk40001534/jump0242f06f, or `C3_PLAN_SET_ARCHIVE_APPEND` with the exact linked
archive set-hack target. Unknown profile refuses; ROM combined behavior is never
silently substituted for the archive append-only entry.

## Query and state transaction

`c3_sched_plan_entry` is a fixed, caller-owned service. It combines native query
codecs, solver/wrap state, constrained query-byte writeback, planner/auxiliary
publication, registration/removal and conflict callback selection. Query
boundaries are24/32/14bytes and independent position halfwords; no undocumented
query/native C structure is declared or cast.

The existing proposal validation is reused through a disjoint owned write copy
before native writes. Only the codec's byte mask is written. Expected bytes,
model generation/revision and native source readback are checked. Failed native
statuses can still publish valid time-bit/wrap changes and preserve untouched
query outputs, as in original instructions. Unsupported geometry/budget/mode is
not converted into a native failure/success code.

Planner removal preserves the last conflict pointer as opaque data, including
when the removed node was the current conflict. It does not clear native state
which the original extraction did not clear, nor does it infer removed source
lifetime or permit later dereference. A later query can supersede/clear it. The
auxiliary publication layer separately requires preservation of an unchanged
cached opaque pointer; a new unregistered pointer remains unsupported.

## Notification and callbacks

Conflict check constructs the original compact period/width/offset/tag check,
commits/publishes wrap and conflict identity, then selects candidate/peer by
callback presence and priority (ties choose candidate). The callback consumes
a0=zero-extended16-bit raw tag+20, **not a node pointer**. Native execution uses
raw verified a0/jalr, with no guessed C function declaration or return semantics.

A separate notification verifier must prove exact target/tag, source lifetime,
entry context, awake state and callable code/data closure. Target must reside in
IRAM/ROM. Registered selected-node prefixes are recaptured after callback and
must remain unchanged; otherwise the service faults instead of overwriting an
unobserved peer change. For an unregistered SET candidate, the source is refreshed
after notification before append, preserving legitimate candidate edits. These
refresh/readback rules have synthetic host fixtures.

Ordinary planner entry reentry from notification is outside this initial bounded
profile and traps; it is never silently dropped or claimed complete. The exact
no-op hook is the exception: it has no state or side effects. Its compiled RV32
object was inspected and is exactly4501/8082. The live hook slot must identify
that target or the independently captured expected baseline target, with the
canonical four bytes. Historical hook validation uses byte reads so2-byte-aligned
RISC-V functions do not cause an unaligned32-bit load. Unknown overrides refuse.

## Native binding and failure discipline

`c3_sched_plan_entry_native_targets_t` fields are chk,wrap,interval,offset_max,
offset,position,remove,request,set,hook,conflict. Target discovery/binding is TASK
only, ordinary call targets rather than CPU vectors. Default-OFF option:
`C3_CIS_RE_SCHED_PLAN_ENTRY_NATIVE`, requiring the bound shared removal owner.
The shared owner supplies publication, clock/timer and complete source/route/
lifecycle/context qualification. Native entry preserves incoming MIE, using the
owner's default ISR or separately opted-in excluded-task policy.

All query/node/endpoints must be qualified disjoint DRAM with actual caller/source
lifetime. Known owner/engine/clock/publication/driver contexts are protected from
state/output alias. Native callback and query/source providers are bounded,
resident, read-only and non-reentrant by contract; these contracts are not
self-authenticated by pointers or booleans. No heap allocation or logging is
introduced in service/entry code. Fixed workspaces retain partial/unconfirmed
state; no rollback, stale state reset or forced programmer reuse is provided.
Native unknown/faulted execution latches owner uncertainty and traps instead of
returning a fabricated raw result. No trap was executed in this work.

## Validation and limits

Focused Clang C11 strict-warning ASan/UBSan test PASS for all eleven operations:
ROM combined versus archive append-only profiles; candidate/peer priority tag
selection; post-notification candidate refresh; wrap, interval, max/search/check,
request and range output masks; opaque stale-conflict removal; NULL/absent removal;
publication/write/notification failures; reentry; and native-OFF preservation.
The exact retained C3 GCC environment also compiles both new sources with the
native body enabled and `-Wall -Wextra -Werror`; no runtime call was made.
Per-function RV32 frames include service144B, conflict service64B. These do not
establish aggregate stack, execution-time, cache/data closure or RF behavior.
Root integration supplies full host/firmware/retained closure checks.

Existing core domain limits remain: fixed8 records, positive periods, bounded
scan budget, supported nonoverflow geometry, offset mode0/1, zero-extended16-bit
position period/width/tag and offset-max tag. Full-width alternate flags remain
full-width; no accidental byte truncation is introduced. These limits need native
producer coverage and hardware qualification before any global takeover.
