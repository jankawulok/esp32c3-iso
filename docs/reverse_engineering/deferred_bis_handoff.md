# C3 prequeued BIS handoff: preparation versus retirement

## Scope and artifact identity

2026-10-22, ESP32-C3rev0.4, pinned IDF/controller as README. Experimental
controller stream, one ACL negotiated300ms, two-BIS nRF fixture,2M/10ms,
BN1/PTO0/NSE3. Not the normal public ISO receiver backend.

REA6.7.0 MCP connected after restart (207tools), Ghidra12.1.4 detected. Actual
open attempts rejected both `sch_prog.o` (ET_REL not admitted) and linked C3 ELF
(soft-float ABI not admitted by its double-float lane). No input metadata changed,
no provider configuration changed. No successful REA native Evidence record.
Read-only direct Ghidra exports and original objdump instructions are the evidence
below; these are NOT REA Evidence IDs or original source.

C3 `sch_prog.o` SHA256
`f9be03726a80abebd5e3a92a3d4b9d53dd0e468b40d89496b51d472ffef1039c`.
H4 archive SHA256
`1bd088076006b2bf85815dcb89f66c27ca326252895e3230a3232d75b4ec30f6`.
Outputs outside Git: `/tmp/c3-handoff-focus`, read-only project exports.
Ghidra language `RISCV:LE:32:AndeStar_v5`, compiler `gcc`.

## Questions and evidence

### What failed with500us leading clearance?

CONFIRMED captured receipts, image
`61753d9400f46db16e54c27683ebabe545dfbfc7e3650003a01368b1aa642d9a`:

- First node `3fc9f33c`, requested `(29979,411)`, callback kind2 (real RX).
- Tail node `3fc9f3c0`, requested `(29987,203)`, callback `(29984,218)`.
- Tail start receipt: active=tail, queue=`010a09` (consumer9,producer10,count1).
- First retirement receipt: active first->tail, queue=`000909`->`000a0a`,
  unconfirmed removal receipt. Both component node states5;644starts/642retired.
- Tail preparation arrived2932HUS=1466us after first requested time,68HUS=34us
  before its nominal3000HUS reservation ended. First-to-tail anchor delta4792HUS.
- First's queue entry still existed when tail callback ran. Tail attempted no
  native push because `started()` requires an empty programmer. First later
  failed completion attribution because `frame()` additionally required its
  node to remain arbiter-active.
- Stop-refused counter0. No observed baseband assert/watchdog/reset. This is NOT
  a reproduction of the old FSMERR2 error or proof of its root cause.
- Completed329deliveries,good323/6,selected misses0/0. Audio408PCMframes,
  PLC85/402,outputdrops/errors0. Native ownership retained; FAILED lifetime gate.
  User heard nearly acceptable audio before stop. Not a stable quality result.

CONFIRMED software issue: our callback treats early preparation of the next own
node as an ownership error while the previous programmer context can still be
live. LIKELY contributor to previous paired-stream failures; earlier captures
lack the exact receipts needed to identify the same chain in each run.

### What does native C3 completion actually own?

CONFIRMED `r_sch_prog_end_isr_handler`, original object+0x1e..0xcc:

1. Read consumer byte at `sch_prog_env+256`, count+258 and head validity+12.
2. Read consumer-indexed exchange-memory state bits3..5.
3. On eligible end state, load callback/token from that head and invoke callback.
4. AFTER callback, clear head validity, decrement count, advance consumer.

No arbiter-active comparison in this handler. Direct Ghidra corroborates this;
its relocatable global aliases/extra inferred parameters are not adopted as ABI.
The enclosing end wrapper's before/after receipts can therefore prove the exact
queue pop. An arbiter pointer alone cannot prove RF ownership or retirement.
Mode1 `r_sch_arb_remove` only clears an exact matching dispatched node and does
not remove a different pending node (previous producer/consumer instruction
proof in scheduler_layout.md). No new undocumented declaration introduced.

### What does H4 suggest?

CONFIRMED57.o `r_sym_ble_VliZtGKQHLuJN6iEJcxJ`+1c4..26a:
read two hardware-exposed low20bit record references at600c107c/600c1080;
compare reconstructed40800000-based pointers with the proposed source record.
Submit original when unreferenced; otherwise copy92bytes to parity scratch and
submit that copy. If the chain already used scratch, return-2. Per-record ledger
selection occurs separately after submission. Thus preparation and record lifetime
are not collapsed into one active-arbiter pointer. Exact hardware pointer names,
H4 abort authorization and automatic RF chaining remain UNKNOWN. No H4 addresses,
92byte structures or guessed function prototypes are transplanted into C3.

## Narrow C3 correction

Default-off `C3_CIS_RE_ACL_STREAM_PAIR_DEFER`, requires repeated real-first pairs.
This retains one physical RX context and SERIALIZES programming, rather than
pretending C3 has H4's independent record banks:

- Tail callback with an own first singleton programmer head and its exact own
  arbiter node may register a held tail. No RF/MMIO/queue mutation then.
- First frame attribution may recognize that exact held own tail as arbiter
  successor, while still requiring its own published queue callback/token.
  Foreign ACL/other nodes do not qualify.
- Global bit26 stop still requires BOTH queue ownership and first arbiter
  ownership. An early packet cannot globally stop an already dispatched tail.
  Deadline refusal still faults/retains; no error IRQ suppression.
- After native exact first pop, require empty queue, cleared stop bit and exact
  held-tail arbiter ownership. Successful first payload releases held tail with
  mode1 and verifies absence without RF. Keep immutable first payload for task.
- Missing first may switch the already-checked channel word, reset ONLY retired
  component context and program the held tail. Require500HUS remaining lead;
  native BLE programmer's recovered350HUS check remains unchanged. Too late is
  a fault, not a stale transmission or forced native queue advancement.
- Existing node absence/reuse/restoration and both receipt counters remain gates.

Native entry pointers, RX record and global controller state are never reused
before the exact retirement receipt. No callback heap/logging. New APIs refer
only to our own objects and observed native queue bytes, not guessed ABI fields.

## Validation

Target build and admission sanitizer test passed before hardware run. Full host
gate checks task/protocol code, not this native ISR behavior. Runtime results are
recorded below. Reduced margin and deferred mode remain experimental/default OFF;
normal player/API behavior is unchanged by default.


## Follow-up results and fixes

The first deferred image (`e6191b6d62886482b056ad691cebd959b055f669a9a15ff1ddf920e63c61708e`)
failed two ACL setup attempts before any C3 ACL callback; after a Debian adapter
reset, it exercised1held tail but found insufficient remaining lead. Its RX fault
was not propagated to the owner, leaving the bounded test stalled. Fixed atomic
RX-fault propagation; it never grants ownership release.

Late fallback handling now removes only its exact held/unprogrammed arbiter node
AFTER clean first queue retirement, zero queue and cleared hardware stop bit,
and reports a missing first-copy receipt. It never programs stale RF. A helper
initially inspected bound return registera0 after another C call: save native
return to a normal C local BEFORE epoch-end. New linked instructions show
`mv s0,a0` before that call. Earlier frame/remove wrappers already saved correctly.
A real Mac audio attempt before this correction faulted the held tail with native
active pointer cleared and queue empty; no baseband error was observed. Its
listening feedback is not a clean lifecycle receipt.

Corrected non-injected20s test:2595deliveries,good1959/632,selected misses2/2,
1346pairs/1249singles,3941starts=retirements,2595absence checks; lease/backing
restored. PCM2000frames,PLC42/1368,output_drop1,decoder_errors0. No held-tail
callback occurred; therefore NOT proof of the deferral branch. FAILED audio
quality despite clean native lifetime. User heard longer undistorted periods.

Forced-first-discard test:2004deliveries,1998pairs/6singles,1994fallback
recoveries/4failed pairs;4002native starts=retirements,clean lease/backing
restoration. PCM2001frames,valid1995/4,PLC6/1997,outputdrops/errors0. No held
callback occurred. Confirms repeated fallback under deliberate first loss,
NOT natural loss rate, stereo fairness, or exercised deferred handoff. Native
lifetime diagnostic checker can be used with explicitly relaxed audio thresholds;
normal audio gate fails. Default audio thresholds were not loosened.

User explicitly selected500us per side as the WORKING controller-stream baseline:
setup/tail defaults now1000HUS. This is not long-run qualification. The trailing
side is still not independently exercised by before-anchor-only admission.
Legacy non-stream single-probe margins remain unchanged.20s remains the default
stream duration; a configurable1..120s listening window allows real Mac audio
checks. Intentional first loss must be OFF for listening. Reduced-margin/error
investigation continues; no hardware-error handler is suppressed.
