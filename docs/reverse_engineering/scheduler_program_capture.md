# Programmer capture and per-entry retirement receipt

2026-11-15. CONFIRMED software/build/instruction evidence; native runtime remains
UNKNOWN. No flash, device access, route install, native callback/skip execution,
queue write, reset test or new chip revision read. Last previously tested silicon
is C3 revision0.4; this batch does not qualify it on hardware.

## Evidence reused

Pinned IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
Fresh archive SHA256:
`2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
The existing ACL capture and original sch_prog.o disassembly establish the
259-byte software prefix, 16 hardware slots at stride16, selected control
halfword at slot+0, and PLF+188 mapper. Offset0 goes through the exact linked
`r_emi_get_mem_addr_by_offset` symbol. No H4 address/layout is transplanted.
See [skip evidence](scheduler_kick_service.md) and
[frame ordering](scheduler_frame_successor.md). No new decompilation is claimed.

## Read-only capture candidate

`C3_CIS_RE_SCHED_PROGRAM_CAPTURE` defaults OFF and requires C3 RT clock/placement
and ECO3+. Task-only preparation validates the exact mapper/table before mapping
hardware, copies the independently handed-over clock binding and fixes context.
There is no arbitrary caller-supplied hardware-address or mapper adoption.

ISR/MIE-clear reading requires fixed DRAM state/output, owner/route bindings and
an independently qualified read-only context verifier. That verifier must prove
native producer exclusion, controller initialized/awake state and source/mapping
lifetime for the entire observation. Interrupt masking and equal images alone
cannot prove these properties or exclude ABA.

The reader takes two complete software259/hardware256 images, separated by an
I/O memory fence. Stable queue geometry and byte equality are required. It checks
binding/verifier around capture and rechecks the mapper result. A stable image
is not a physical backing lease or permission to invoke code. Binding/source
failure during a qualified read latches uncertainty; inconsistent images refuse.
False preserves external output; fixed scratch can change. OFF reads no native
memory, calls no verifier/mapper and preserves outputs/state.

The pure stable-image checker tests the same queue geometry and full copied-byte
agreement. The selected-control helper extracts the halfword only for a live
selected software slot. Neither guesses RF meanings or infers backing identity.
The frame capture service supplies the software image/exclusion result to the
existing component callback driver. Wiring the native verifier and actual entry
boundary is still required; no player/runtime caller or hook is installed.

## Command-bound retirement

`c3_sched_frame_run` now keeps command state pending after callback return. It
retains the exact held key/backing/token/coarse/target and completion ticket.
The command cannot dispatch another callback while pending. Its completed and
retired counters, as well as pending flag, are checked against unexpected changes.

`c3_sched_frame_retire` accepts a separately captured image immediately AFTER the
native per-entry invalidation/count/header update. The supplied selected hardware
halfword must have independently proven identity/time; skip requires state6.
End status0/1 requires the selected head pop. It validates original completion
serial/status/epochs against the engine, generation/claim and full held lease,
then uses the existing exact one-pop/one-skip observer and transactional ledger
receipt. Only success releases that selected lease/claim and makes the fixed
command reusable. This helper never writes native memory or calls skip.

A wrong or multi-entry final image, unconfirmed scope, changed owner epoch,
ticket, backing, target or hardware state faults while retaining ownership and
pending command. Null/no-pending/aliased calls refuse without a state change.
Successful return from the native callback cannot substitute for retirement.
An unrelated callback completing first invalidates the required immediate-boundary
ticket. A broad final snapshot after a multi-entry scan is insufficient.

## Validation and resource measurements

PASS: focused strict-warning Clang ASan/UBSan capture and engine tests, complete
receiver host gate, normal/diagnostic builds and enabled retained-symbol build.
Capture test mutates every one of259 software and256 hardware bytes separately;
checks all16 selected halfwords, invalid geometry, empty queue, aliases and OFF
state/output preservation. Engine cases cover all16 ring positions, statuses0/1/4,
wraparound, command reuse for a successor only AFTER retirement, wrong/stale
receipts and multi-entry aggregate rejection with both leases preserved.

Direct placement audit (retire/native read/native frame roots):85 ELF functions,
12160 summed function bytes, pinned ROM mapper and memset; no direct placement
failures. Two indirect context-verifier sites remain unresolved. NOT a complete
ISR/cache/data-residency, transitive native/ROM stack, timing or hardware proof.
This matches Espressif's requirement that IRAM safety includes indirect callees
and all accessed data, not just the top-level function:
[IRAM-safe handlers](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-reference/system/intr_alloc.html#iram-safe-interrupt-handlers).

Enabled linked ELF SHA256:
`b25691fa81f1ef4063adf61f3c131ada3284de70556aae62aa2ce27614ba899c`.
Actual RV32 fixed sizes: capture context1096B, copied image515B, frame command604B.
Own compiler frames: capture reader96B, capture adapters16B, mapper16B,
retirement128B. These are separate function frames, not combined stack bounds.
Logs/build/size/audit artifacts remain `/private/tmp/c3-program-capture-*` outside Git.

## Remaining work and next experiment

Implement/install the exact per-entry native interception or owned skip/end body,
connect source/awake/exclusion verification, and route each boundary through this
capture/receipt path. Native list publication, global scheduler handover,
reset/sleep/coexistence and hardware qualification remain. No missing hardware
feature or intrinsic radio timing limit is established by this batch.

### Live software publication identity on split BIS

The existing submission-timing option now also counts whether the
new software slot matches the actual submitted callback, coarse
target, job token and validity byte. Both initial and deferred
submissions are sampled after the existing producer/count receipt
under the existing serialized publication boundary. This remains
advisory. It does not change admission, call the global programmer
guard, or confirm hardware descriptor contents.

CONFIRMED on C3 v0.4, pinned ESP-IDF v6.1, in a 30-second encoded
two-BIS run with custom HUS start and rearm. Image SHA-256
`a6daef4906a7b893fb0923f285ca8d9660e4144649aee5b8a2c850da8076b698`.
IRAM placement and verified app-only flash passed. All 15,071
observed publications matched, including seven from the initial
native BIG group. The 15,064 subsequent split jobs all retired
and matched timer readback. No late submissions or controller
faults. Both BISes delivered 3,000 valid SDUs with 3 lost indications
each, and ISO teardown passed. Serial was closed.

The checker initially compared publication count against only split
starts, incorrectly excluding the seven initial native jobs. The
publication option now reconciles against all confirmed submission
timing receipts, and the complete capture passes. The C3 retains
the bounded encoded image. Hardware-side identity and a live
programmer ownership binding remain separate requirements.

### Live hardware publication readback

The serialized BIS submission observer now also checks the published
exchange-memory record's coarse time, encoded fine time and activity
backing reference. It range-checks the ECO3 selector-zero mapping and
samples the selector again after reading the record. Invalid or changed
mappings count as unavailable. This is a read-only diagnostic.

CONFIRMED on C3 v0.4 and pinned ESP-IDF v6.1 in a 30-second encoded
two-BIS run. All 15,059 publications, including seven native startup
entries, matched software identity and hardware timing/backing readback.
No mismatch or unavailable sample. All 15,052 split starts retired and
matched timer readback. Minimum submission lead was 1,610 HUS with zero
late submissions. Both BISes reported 3,000 valid and 3 lost SDUs.
ISO teardown was clean and no controller faults were observed.
Build, IRAM placement and verified app-only flash passed. Image SHA-256
`9d87fa897d0c94fe00f892a681805b0e203226750dae05b373cb68a3ec316324`.
Serial was closed. Programmer ownership remains native.

### Readback-gated BIS publication commit

Opt-in `C3_CIS_RE_ISO_PUBLICATION_GATE` makes the previously advisory
software and timing/backing observations prerequisites for committing a
published job. The first and deferred paths check producer and count
advance, software callback/coarse/token/validity, and hardware coarse,
fine, and backing before the existing job transition. An unavailable
mapping, mismatch, or unconfirmed state transition stops the diagnostic
before another push or backing reuse. This path does not roll back
a native push. The native programmer still performs the writes.

The capture checker has a separate `--publication-gated` receipt
and reconciles it against all confirmed publications, including seven
native startup entries in a normal two-BIS run.

CONFIRMED on C3 v0.4 with pinned ESP-IDF v6.1 in a ten-second
encoded two-BIS run. All 5,004 publication commits passed the gate
(4,997 split jobs plus seven initial native jobs). All split jobs
started, rearmed, and retired through the final group. Minimum
programmer submission lead was 1,606 HUS, with zero late submissions
or controller faults and clean ISO owner teardown. Each BIS delivered
1,000 valid SDUs and reported 3 lost. The build and app-only flash
passed, and both readback functions linked to IRAM. The checker
rejected a synthetic short commit receipt. No hardware failure
was injected. The C3 retains the bounded test image.
Image SHA-256
`222f5139e6cfa88f98480ea62cc1eb0995a84e3ba23054d7411f03dd1a82e1ff`.

### Slot ownership through retirement

The opt-in publication gate now stores the exact job token for each of
the sixteen native programmer slots. It refuses a publication over a
held slot. End and qualified skip receipts carry the actual slot index.
A matching token and cleared native validity byte are required before
component job retirement can release the slot. The native programmer
still writes and clears the queue.

CONFIRMED on C3 v0.4, pinned ESP-IDF v6.1, in a ten-second encoded
two-BIS run. All 5,057 publications matched and retired their exact
slot leases, including seven initial native jobs. All 5,050 custom
starts and rearms confirmed through 999 groups, with zero late
submissions or controller faults and clean ISO teardown. Minimum
submission lead was 1,613 HUS. The checker now supports
`--publication-slots`. The C3 retains the bounded image and serial
was closed. Image SHA-256
`99ae8044e888fa6d0f8049b76680b228e5f9839abad1c727143cf0d6aa297e0b`.

### Slot admission before native push

With the publication gate enabled, first and deferred jobs check the
producer index, queue capacity, component slot lease, and native
validity byte before beginning publication or calling the native push.
Existing post-push readback and exact retirement checks still apply.
The capture checker reconciles the pre-push admission count with
retired leases through `--publication-admission`.

CONFIRMED on C3 v0.4 with pinned ESP-IDF v6.1 in a ten-second encoded
two-BIS run. All 5,002 publications were admitted to free slots,
verified after push, and retired. The count includes seven native
startup publications. All 4,995 custom starts and rearms passed,
with 1,605 HUS minimum submission lead, no late submissions or
controller faults, and clean ISO teardown. Each BIS reported 1,000
valid SDUs and 3 losses. Build and verified app-only flash passed.
No occupied-slot failure was injected. The C3 retains the test
image and serial was closed. SHA-256
`565aaa0fb6c77c1c0aae47947173228dc2d66a4f9802bfc05eb95ce52f900fd1`.

### Activity backing lifetime at publication

The opt-in publication gate checks the submitted activity selector
against a fixed bitmap before the native push. Confirmed readback
associates the selector with the exact queue slot and token. Only
matching slot retirement releases it. This checks publication-time
ownership within the scoped BIS path. It does not protect earlier
backing preparation or account for unrelated native producers.

CONFIRMED on C3 v0.4 with pinned ESP-IDF v6.1 in a ten-second encoded
two-BIS run. All 5,002 publications admitted and retired, with no
backing refusals or held leases at teardown. All 4,995 split starts
and rearms confirmed, zero late submissions, 1,603 HUS minimum lead,
and clean ISO teardown. Each BIS delivered 1,000 valid SDUs and
reported 3 lost. No alias was injected. Build and app-only flash
passed. The bounded image remains installed and serial was closed.
Image SHA-256
`d8c85a425b2b640fd8053d7ccd971a32c407f58bf0dd378d43b0f60b6a97c4ff`.

### Activity backing validation before writes

The gated two-BIS path checks all seven planned activity selectors against
the live publication leases before the backing writer runs. A held selector
rejects the whole preparation before any of its records are written. This
extends protection to two-BIS preparation under the existing controller
execution context. Unrelated native producers are outside this lease check.

CONFIRMED on C3 v0.4 with ESP-IDF v6.1 in a ten-second encoded two-BIS run.
The capture checker passed all gates. All 4,995 custom starts and 5,002
publications retired, with zero late submissions, zero ownership refusals,
and clean teardown. Minimum submission lead was 1,602 HUS (801 µs).
Each BIS delivered 1,000 valid SDUs and reported 3 lost. A held selector
was not injected. Build and verified app-only flash passed. The bounded
image remains installed. Image SHA-256
`436c8891b8f730129c53aaf023ffff7c7419919dbb5381261ff7ea26ea193449`.

CONFIRMED in the host radio-job test that the production preflight
predicate rejects a lease on each of the seven selectors individually,
preserves the lease bitmap, and permits an unrelated lease. The test
also covers selector 255. Source order places the backing writer after
the predicate and its early return.

The updated build passed a second ten-second C3 v0.4 two-BIS run under
ESP-IDF v6.1. All 5,044 custom starts and 5,051 publications retired
cleanly, with zero late submissions or backing refusals. Minimum
lead was 1,604 HUS (802 µs). Both BIS reported 1,000 valid SDUs and 3
lost. The radio run exercised normal traffic. The forced conflict was
host-only. App-only flash verified and the bounded image remains
installed. SHA-256
`5dd11814674c2f168a0dc7d3df6bbccad141592d4791b1ed31111e2e958418e5`.

### Queue scope at retirement

The end-ISR observer now captures the native entry's callback before the
native end handler invalidates the slot. The scope receipt labels an entry
as a test job only after matching its callback and queued token. The
remaining entries are unclassified. The checker option `--isolated-queue`
requires all observed retirements to match test jobs and rejects a replay
with one unclassified retirement.

CONFIRMED on C3 v0.4 and ESP-IDF v6.1. In a ten-second encoded two-BIS
run, all 5,006 observed retirements matched test jobs. All 4,999 custom
starts retired, with 800 µs minimum submission lead, zero late submissions
and clean teardown. Each BIS delivered 1,000 valid SDUs and reported 3
lost. The verified app-only image remains installed. SHA-256
`6b99623fc0e2341f9d7fca3b58f4b12943a34a7be547dd989bf741d4d5141aaa`.

The two-BIS backing writer currently refuses any active LLD connection.
Mixed-queue validation requires the ACL-preserving path and a qualified
allocator for two-BIS activity records. An unclassified callback alone
does not prove ACL identity.

### Aligning two-BIS records with the ACL-preserving lease

The existing ACL experiment already leases seven records through a
qualified allocator exclusion and can stage and restore all seven.
Its radio programming path selects activity 2. The split receiver's
isolated profile uses layout 1, which includes ACL link 1's record.
The ACL-preserving order is layout 2 (2, 3, 8, 4, 5, 6, 7), with
record 0 as the staging source and link 1 outside the write set.
The preview and stage now share a single declaration of that order.

CONFIRMED in the host backing observation test: layout 2 matches the
existing seven-record staged binding, while layouts 1 and 3 fail the
ordered binding check. The ESP-IDF v6.1 build with ACL allocator
observation, preflight, and reversible staging enabled passed.
No firmware was flashed in this step. This checks map compatibility.
The remaining integration is multi-record publication and exact
retirement under the ACL-preserving lease, before restoring the records
and releasing the allocator exclusion.
