# C3 slice scheduler: recovered core and supported component implementation

2026-11-14. Original rev3 ROM and pinned C3 controller archive, read-only.
No device execution, firmware flashing, native list/parameter write or live routing.

## Evidence and raw operations

Fresh original `sch_slice.o` SHA256:
`98066a0bd9d78f006d7e74f3546b3e24f1a01ad606187bf1d4a09345a36603c1`.
Object remains `/private/tmp/c3-slice-original.o`, outside Git. ROM and archive
hashes/provenance are recorded in `global_scheduler_resume.md`. GNU original-ROM
instructions and fresh archive relocations agree on the core operations below.
REA skill workflow is used; previous provider/soft-float limitations remain.
No new Ghidra decompilation result or native C structure declaration is claimed.

CONFIRMED original ROM locations:

| Site | Operation |
|---|---|
|400310b2..1116|compute reads environment halfword+92 into output halfword+4, initializes output word+0 toffffffff and starts minimum at65535|
|400310e0|periodic active-mask word is environment+8|
|40031168..19a|highest set mask bit identifies a row, checked against platform-result byte+13; row address is environment+8*index; period word is row-relative+12|
|4003119e..1be|duration halfword at+16 divided by625; subtract from raw period, truncate16bits; if result>2 subtract2 and truncate16bits again; minimize|
|4003110e..122|multiply minimum by625, clamp to environment halfword+92, store output halfword+4|
|40031120..148|foreground word environment+4 supplies output word+0 unless sentinelffffffff|
|400311e2..1f2|initialization clears96bytes of environment|
|40031200..204|sets output word+0 and environment word+4 toffffffff|
|40031212..232|parameter getter slot input23, size byte2, destination env+92; nonzero result falls back to0x57e4=22500|
|4003124c..29a|background add/remove updates only low-byte bitmap env+0 then tailcalls IP+71c compute|
|4003129c..2c8|foreground add type2 sets bitmap bit2 and env+4=a1 then computes; other type reaches assert|
|400312fa..350|foreground remove type2 clears bit2, sets env+4 sentinel, computes; if result word+0 remains sentinel, tailcalls IP+42c|
|40031376..3a8|periodic add types3/4 sets bit a1 in env+8; stores a2 at env+12+8*a1, low16(a3) at env+16+8*a1|
|400313da..40e|periodic remove types3/4 clears the bit and zeroes only period word; duration/opaque halfword remain|

Fresh `ip_funcs.o` relocation+42c resolves `r_lld_scan_restart`. This establishes
that foreground removal can request a scanner restart; it does not establish
a callable C prototype, callback register contract or the safety of invoking it
from our owner. The component returns an explicit restart intent instead.

The96-byte cleared region, period/duration stride and final max field at+92 back
ten rows (12..91), not32 rows despite the32-bit active bitmap. Configured row
limit is a separately supplied native platform byte and may be less than10.
Never use a bit number as permission to index beyond actual configured backing.

Raw native environment offsets preserved by snapshot import:

-+0 low-byte mask; +1..3 remain opaque.
-+4 foreground raw word; +8 periodic mask.
-+12+8*i period raw word; +16+8*i duration halfword; +18+8*i opaque halfword.
-+92 maximum halfword; +94..95 remain opaque.

There is no guessed raw C struct cast: import performs bytewise little-endian
reads and creates a component-owned representation with generation/revision.

## Implemented supported subset

`c3_sched_slice.c` provides initialization with explicit configured-row count and
maximum, stable96-byte snapshot import, pure compute, and bounded background,
foreground and periodic add/remove operations. State/output are disjoint and
refusal is atomic. All storage is caller-owned and fixed; no heap, controller
callback, MMIO, parameter setter or log operation is introduced.

Supported IDs are background0..7, foreground type2 and periodic types3/4 with
index below the supplied backed configuration limit (at most10). Native invalid
foreground IDs can mutate the bitmap before asserting; the component refuses
before mutation. This is a deliberate safety difference, not asserted invalid-
argument equivalence. Raw periodic add duration truncates to16bits. Period0 with
an active bit is ignored by compute. Period remove preserves duration/opaque data.

Compute reproduces the observed machine arithmetic, including u16 truncation
and underflow. For example period1/duration1250 produces a wrapped result, not
negative slack; period65536/duration0 truncates to zero slack. These fixtures
verify instructions, not that native protocol producers accept such parameters.
No extra physical-radio safety guard or minimum receive duration is inferred.

The environment's low-byte background bitmap is preserved, but compute does not
read it; the result derives from foreground raw word, periodic rows/mask and the
maximum. No behavior for all other native consumers of that bitmap is inferred.
Foreground-remove restart is returned only as intent. Public read-only compute
never triggers a restart. Equal native recomputations are allowed; revision
tracks model mutations, not a recovered native counter.

Archive `sch_slice_params` references were observed in advertising start-CS,
initiating scheduling/start, scan-try scheduling (hack and ECO), and scan start.
Thus a correct pure calculation is not sufficient for takeover: live publication
of parameter words, all producer bindings and the restart path must be integrated
under native ownership/serialization. The configured platform limit/getter,
reset-reason behavior, native parameter import/writeback, ROM bypass coverage,
sleep/coexistence, IRQ/IRAM cost and all live RF behavior remain unqualified.

## Validation

Strict-warning ASan/UBSan host test PASS: configured ten-row backing, minimum
selection, period0 ignore, u16 underflow/truncation, duration truncation,
foreground/raw sentinel, restart intent, type/index refusal, background bitmap,
revision exhaustion, output alias, all truncated import lengths, unaligned
import and opaque retention. Standalone pinned C3 GCC15.2 `-Os -march=rv32imc
-mabi=ilp32 -Wall -Wextra -Werror` compile PASS. No full application integration
or hardware result is claimed by these focused tests.

Integration source list: `c3_sched_slice.c`; host suite sources:
`tests/test_sched_slice.c`, `c3_sched_slice.c`. There are no component dependencies.
