# Callback evidence composition and ACL lifecycle observation

2026-11-14. Source/host and linked-image validation; no device execution or flash.
Pinned IDF/controller/ROM identities are unchanged from scheduler_acl_source.md.

## Integrated component checks

`c3_sched_callback_acl_matches` joins engine callback ownership/geometry with the
ACL-specific source checker. The exact event must be classified ACL in the
registry; matching callback/node operands from another event family do not pass.
Independent HS/HUS owner epochs, lifecycle ticket and full copied environment
must all agree. Alarm/planner domains remain outside this ACL-specific helper.
There are no native reads, calls, locks or state writes in this predicate.

`c3_sched_acl_publication_observe` first recognizes exactly one software-queue
publication using the existing raw observer, then indexes a copied256-byte
hardware queue image with the observed slot. It checks that slot's time and EM
selector against the ACL source. A caller cannot accidentally validate an ACL
software entry against another chosen hardware slot. NONE/UNKNOWN transitions,
malformed/truncated inputs and aliases refuse without changing output. This
still requires independently protected native snapshot scope; neither matching
bytes nor a single observed transition excludes intervening ABA by itself.

No helper creates an engine receipt, backing lease or permission to invoke a
callback. Protected native lifetime, route/awake state and full entry context
remain external requirements. Neither helper has been promoted to ISR use.

## Lifecycle observer gap and change

The earlier `C3_CIS_RE_ACL_EPOCH_OBSERVE` hooks surrounded event start/frame and
arbiter insertion/removal. They did not directly surround allocation or cleanup.
That limited what the diagnostic epoch could say about allocation reuse.

New `c3_acl_lifecycle_epoch_hooks.c` wraps `r_lld_con_start_eco` and
`r_lld_con_cleanup`, under that SAME existing default-OFF option. It uses the
existing nested epoch begin/end mechanism, forwards original inputs and raw a0
return, and performs no node read, allocation, logging, scheduler mutation or
retry. Observer failure does not suppress the original controller call.

These are raw forwarding shims isolated in the component, not claims of original
C source prototypes. Original archive start_eco+0x24..26 saves incoming a0/a1;
+0x88..94 forwards them into the base constructor and consumes status in a0.
The base constructor allocates156 bytes and installs lld_con_env[ID]. ECO setup
continues after that call, so wrapping the OUTER installed constructor includes
its hook and post-initialization work too.

Cleanup entry consumes a0/a1/a2 as shown in pinned ROM4001964c onward. ROM stop
4001c18a..198 calls IP+800 with ID,1,22. The archive IP+320 relocation identifies
r_lld_con_cleanup. Its free-before-table-clear ordering is documented separately;
the wrapper now brackets both under the observer when this route is used.

## CONFIRMED bounded route evidence

Fresh `ip_funcs.o` relocations identify initial table+320 as cleanup and
+3b0/+890 as start_eco. `ble_con_funcs_reset`+0xde..e8 installs start_eco at+944
and+2192. GNU wrapping substitutes the new constructor wrapper in this link.

The diagnostic ELF's r_ip_funcs_ro size is2532 bytes. Its actual bytes at+320,
+3b0 and+890 match the new wrapper symbols; both wrappers are in .iram0.text.
Linked reset disassembly resolves the constructor target to that same wrapper.
Linked shim instructions call the original constructor/cleanup and epoch helpers,
not themselves. Compiler reports16-byte own stack frames for both shims. This is
not aggregate ISR/callee stack qualification; original native routines retain
their existing code placement and side effects.

A bounded original-ROM search found only the map stubs at40001094 and40001120
as direct references to cleanup/base-constructor entry addresses. That does not
exclude arbitrary indirect calls, runtime overrides, literal fixed-address calls
or an unobserved reset path. Wrapping linker-visible references does not rewrite
ROM. Actual installed route identity and observer coverage still need runtime
qualification before treating an epoch as complete invalidation coverage.

These hooks are observations, not a lifetime lock, producer freeze, scheduler
handover or permission to activate native callbacks. Source callers still require
an independently current protected scope. A stale or invented ticket cannot
satisfy that requirement by matching stored software values.

## Validation

PASS: strict-warning ASan/UBSan engine, ACL-source and lifecycle-hook tests.
Combined checks exercise ACL start/cancel, stale epochs, wrong node/ID, truncated
environments, and non-ACL records with otherwise matching operands. Publication
checks cover all16 slots for10 IDs, producer wraparound, wrong selected hardware,
foreign token, multiple/no transitions, output aliases, unchanged failure output
and every truncated hardware image. Prior6250 ID/fine producer cases remain.

Mocked lifecycle tests check original argument/return forwarding, epoch refusal
inside construction/cleanup, nested cleanup during construction, ticket change
after return and original call preservation when the observer is faulted.
Full host gate and normal/diagnostic C3 builds PASS. No hardware assert/crash test
or new radio behavior was exercised. Custom scheduler entry/invocation options
remain OFF; observer wrappers are present only in the unflashed opt-in diagnostic
image, not an installed custom scheduler owner.

Artifacts: `/private/tmp/c3-composite-*`, including diagnostic ELF route manifest,
reset disassembly and own-frame compiler report, outside Git. Next qualify actual
protected native capture/entry composition, backing leases and ISR callback path;
then stage publication/handover with sleep/coexistence/reset checks intact.
