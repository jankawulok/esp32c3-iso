# Full scheduler/programmer route candidate — 2026-11-15

## Scope

Implemented a task-prepared complete633-word candidate combining all34 core
scheduler replacements with the four explicit programmer prerequisites. This
closes the gap between the target catalog and a future single-pointer installer.
It does **not** publish `r_ip_funcs_p`, freeze native producers, transfer timer
ownership, authenticate binding, or implement reset/wake handoff. No flash or
native calls/reads/traps occurred during this offline work.

The original table extent and relocation evidence are unchanged; see
[scheduler_route_image.md](scheduler_route_image.md). All new code is component-
internal plain C with caller-owned output and no heap/logging.

## Capture → decode → stage → verify

1. `c3_sched_route_table_capture` optionally captures the full table plus its
   observed pointer identity. Existing ROUTE_SNAPSHOT switch remains default OFF.
   It uses preallocated scratch, double volatile reads, local critical exclusion
   and final IP/modules pointer checks. The scratch is serialized through output
   publication; output cannot alias the native table, globals, lock or scratch.
   This remains an advisory snapshot, **not** proof of producer quiescence.
   No MMIO/timer/callback operation is performed. The task path is not ISR code.
2. `c3_sched_entry_catalog_decode` extracts the38 original raw addresses from an
   exact633-word stable snapshot. It checks shape/width/alignment/disjoint output
   and raw nonzero/even targets. It does not authenticate provenance or ABIs.
3. `c3_sched_route_bundle_build` compares every independently supplied expected
   address with that snapshot and requires every replacement to change its slot.
   Both END slots6c0/904 must use the same replacement. The original core-only
   image builder still refuses programmer patches. The bundle explicitly adds
   only END6c0, common guarded push6c8, SKIP6d0, END alias904 after all validation.
   Validation failure leaves caller output untouched.
4. `c3_sched_route_bundle_verify` checks all633 words against the exact baseline
   and replacement catalogs plus both coverage receipts. It verifies38 changes,
  595 preserved words, all34 core bits and all four programmer bits. Core manifest
   preserved count599 describes the intermediate core-only image; the final
   bundle count595 includes programmer interception. The final image must use
   the bundle verifier; passing it to the core-only verifier deliberately fails.

Native TX6d4, RX6cc, init6c4, BLE/BT push7a8/7ac, programmer helpers8fc/900/920,
LLD/PHY/ACL and unknown/tail words retain exact captured values. No guessed
function-pointer layout is introduced: offsets come from the already pinned
original relocation inventory. Shape checks neither enable unknown hook860 nor
prove prepared NVDS/other profile capabilities.

The caller must preserve the stable baseline, target catalogs and candidate
storage while qualifying a handoff. A changed preserved baseline word cannot be
hidden by only editing a coverage count; changing all external inputs together
is outside this verifier's authentication contract. Image verification is
failure-atomic preparation, not concurrent native publication.

## Ownership failure corrections found during integration

The older slice wrappers silently returned when unbound/invalid and returned
after latching service failures. The older runtime dispatch/END/SKIP wrappers
similarly returned on failed guards, invalid ownership or unconfirmed retirement.
That is unsuitable for installed native entries: original callers cannot inspect
an invented status and could continue with stale state.

They now use resident nonreturning stop paths. Validated owners first latch
engine/service/timer uncertainty; invalid pointers are not dereferenced for fault
logging. No rollback, lease release or fallback occurs. Successful paths retain
their previous saved-MIE behavior. The explicit component runtime API still
returns its documented result; only the installed native thunks stop on failure.
No stop path was executed in this work.

## Validation and remaining gates

CONFIRMED offline: focused strict-warning Clang ASan/UBSan tests cover every633
image word, late original/replacement failures, aliasing, metadata corruption,
missing slots, nonmatching END aliases, TX/RX preservation and default-OFF
capture output preservation. Full receiver host gate passes (radio not tested).
Normal/diagnostic/retained enabled builds and placement results are recorded in
[validation](../validation.md). Native-enabled capture is compiled and retained,
not executed. Individual pinned-GCC static frames are32B capture,336B catalog
decode,448B bundle build and16B bundle verify; no aggregate stack claim. Critical-section duration and live capture remain UNKNOWN.

Next actual takeover work: independent native lifecycle/source proof providers,
baseline hook qualification, binding readiness, producer/direct-call coverage,
atomic persistent-pointer publication/readback, reset/wake transition handling,
full transitive code/data/stack audit, then bounded C3 testing. No catalog or
bundle boolean substitutes for these conditions. The existing player does not
invoke any new path.

The full-image verifier now walks the two prevalidated, ordered offset lists
once alongside the 633 table words. This removes the nested offset searches
from repeated verification under interrupt exclusion. Exact target and
preserved-word checks still apply. Bundle and handoff fault-injection fixtures
passed with ASan/UBSan, and the diagnostic C3 application built. Exclusion
duration on hardware has yet to be measured.
