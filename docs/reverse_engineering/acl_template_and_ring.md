# Free-template staging and native ACL RX-ring check

## Questions and evidence — 2026-10-19

Same pinned IDF/controller/rev3 ROM as [backing staging](acl_backing_staging.md).
The current radio admission gates remain unchanged. This step combines two
bounded experiments; it does not schedule BIS RF alongside ACL.

1. Can the constructor's qualified record projection be staged in FREE activity0
   while a separate ACL uses activity1?
2. Does the pinned native checker reject a wrong activity ID on a live ACL
   descriptor without consuming/changing that descriptor?

`C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE` is defaultOFF and requires the existing
backing-stage diagnostic. It additionally requires source0 manager state0,
backs up the complete90byte source record, stages the same fourteen qualified
halfwords, and compares/restores the complete record after3seconds. Identity+2,
raw28 and all opaque words remain untouched. A changed source prevents blind
restoration and retains the allocator freeze. Source0=6 is deliberately refused
by this write experiment, although the older read-only observer accepts it.

Existing defaultOFF RX_RING_PROBE/RX_RING_RECHECK are enabled for the diagnostic
only. The recheck runs once per observed activity after a positive native check,
with interrupts serialized and native helper identities pinned. It supplies an
intentionally different activity to the real native checker, expects return0,
and verifies unchanged consumer cursor/head/status/tag. It neither frees a
descriptor nor forces the refill flag. The native checker may normally ingest
hardware descriptors into the shared ring; this experiment is not described as
a side-effect-free query. Counters and compact records are logged by tasks.

## Important constructor correction

The native RX record constructor preserves offset28: ROM stores recovered in
`c3_rx_record_re_dtm_plan` write mode/coexistence, PHY, AA/CRC, channel, window,
capacity and counters, but do not clear this halfword. See
[constructor reconstruction](receive_constructor_reconstruction.md). The current
backing writer's `source[14]==0` check is a component guard, not a recovered
native RX-constructor requirement. Its precise hardware semantics remain
UNKNOWN here; no arbitrary zeroing or production guard removal is introduced.
Freed advertising previously left raw28=1400. A valid constructor projection
must not be confused with a fully qualified live RF constructor/retirement.

## Results

CONFIRMED live, C3rev0.4, Mac central, same pinned controller:

- First image `2c3e170a282ab271615f21858df31fbefc1df56c606655f4f71fba8f2f8fc360`:
  FREE template0 and seven backing records staged/restored across3seconds;
  45second ACL,400reads of255bytes, intentionaldisconnect531, no observed reset,
  assert or watchdog. Sampler/logger minimum free1500/936bytes.
- The ring probe was armed but its playback-only task drainer was absent in the
  ACL diagnostic. Fixed this by assigning the ring exclusively to the ACL
  logger when ACL_IDENTITY_PROBE is enabled; otherwise playback keeps it.
- Second image `507f20d91fbf316706e2353b4baff3272b6ce388291828048ed47978978d252a`:
  same successful stage/restore,45second ACL,395reads of255bytes; intentional
  disconnect531. Sampler/logger minimum free1500/968bytes. No observed panic,
  assert, watchdog or unexpected reset.
- Native ACL filter result: activity1, wrong2, result0; consumer1->1,
  producer9->9, head9028->9028, status0080->0080, tag08db->08db. This is a
  bounded live wrong-ID check on an ACL descriptor, not an emulator result.
  Activity0 also passed its separate once-only wrong-ID check before ACL.
- Captured ring subset by the last connected snapshot:1472positive checks,
  1472frees/cursor advances, bad0;7762trace records dropped because the64-entry
  diagnostic ring is drained once per second. These are observation losses,
  not inferred packet losses. Do not claim complete lifecycle coverage from
  this subset or that every descriptor was checked for the wrong ID.
- Both wrong-ID rechecks happened before the template-staging interval; the
  subsequent ACL/GATT traffic continued throughout staging. These are distinct
  observations within one run, not simultaneous recheck/write execution.

Full host gatePASS, including existing pure record constructor/preservation
and sparse planner tests; diagnostic target buildsPASS with two existing unused
player-function warnings. The staging now reuses `c3_rx_record_re_dtm_plan`
instead of duplicating native constants. No new native ABI or RF support claim.

## Next bounded radio experiment prerequisites

The remaining software integration is explicit: acquire an identity-bound
constructor lease for FREE source0 and map2, initialize a static owner without
publishing it, then publish exactly one job at a qualified ACL gap. Current
radio lease still requires source0=6 and map3; it is not relaxed by these probes.
The per-record raw28 restriction needs to be separated from the instruction-
derived constructor projection, not silently zeroed in native memory. Queue
head/token, shared-ring consumer, global deadline request and EOF retirement
must all refer to that one job before it can be stopped/released. No BIS radio
event was inserted in this experiment; mixed ACL/BIS RF remains UNKNOWN.
