# Constructor-only ACL lease and unpublished environment

## Pins and scope — 2026-10-19

IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`, archive
SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
C3rev0.4. Same raw constructor stores, mappings and allocation wrapper as
[template staging](acl_template_and_ring.md) and
[constructor reconstruction](receive_constructor_reconstruction.md).
No new native ABI or structure declaration.

## Implemented ownership subtype

`c3_activity_guard_acquire_acl_constructor` uses the existing allocation freeze,
in-flight exclusion, HCI barrier, immutable ACL binding and owner-generation
checks. Unlike ordinary radio acquisition it requires FREE template0 (raw0),
not retained scan state6. The configured job order is validated against the
observed ACL/free records. The live diagnostic selects map2:2/3/8/4/5/6/7,
excluding ACL1. The template and targets remain unallocated natively while the
wrapper excludes competing allocations; this is a bounded component lease, not
a native busy-state fabrication or a claim about alternate allocator paths.

A distinct atomic constructor-only flag is published with ownership. RF claims
are always refused for this subtype, so normal admission cannot arm its mode3
HCI exception through this lease. `release(true)` cannot substitute an old RX
retirement receipt. Unstarted abort requires the original task, unchanged native
owner generation, no installed RX environment, and a fresh matching ACL binding.
Stale/disconnected binding retains the freeze rather than guessing at reuse.
Ordinary radio acquisition still uses the original source0=6 predicates.

DefaultOFF `C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE` requires identity/freeze,
template staging and scope/map2, and refuses radio-scope/shadow combinations.
It permits map2 only in this diagnostic build; normal firmware retains map3's
existing CMake gate. No production startup invokes constructor-only acquisition.

## Unpublished constructor image

`c3_rx_record_re_env_plan` is a pure transactional builder for the recovered
44-byte fixed2M RX environment: zero image, coarse+4, duration2500 at+16,
flags6000|(increment&15) at+20, priority+22, start+24, cancel+32, channel input19
at+39, RX/state bytes38/42 zero. Callback words are data, not called. Invalid
coarse/callback/output inputs preserve output. Host tests cover image fields,
zero holes and invalid-input transactionality.

The diagnostic obtains current time and existing callback/priority values, then
prepares that image in component RAM and saves an exact44-byte comparison copy.
It does not assign `lld_test_env`, change the real RX-owner generation, call RF
lifecycle/constructor helpers, insert an arbiter, or publish programmer records.
After the three-second native-record experiment it verifies/discards this image
before aborting the constructor lease. Preparation time is NOT a future event
anchor: later publication must replan from fresh timing/ownership evidence.

The observer/stager accepts this explicit owner subtype only in the constructor
probe configuration and rechecks readiness. The existing plain allocation probe
remains separate. Competing public advertising configuration is deliberately
attempted after staging, requiring native allocation rejection before protected
records can be initialized. A failure retains the lease and stops the probe.

## Validation — CONFIRMED within stated bounds

- Host ownership tests pass for configured map2/ACL1 and map3/ACL2 fixtures:
  FREE/stopped-scan separation, wrong task, stale binding/template changes,
  generation mismatch, barrier/publication race, allocator exclusion, RF-claim
  refusal and clean abort. These are native-work models, not RF emulation.
- Full receiver host gatePASS, including new44-byte image tests. Diagnostic
  buildPASS with two existing unused-player-function warnings. An initial build
  rejected treating the existing void time reader as boolean; fixed before flash.
- Live image `9d21bcf9560edb0415153c9d6f1571efc041e405a94e5629194d8a8a0a3e7b2b`:
 45second Mac ACL,400GATT reads of255bytes; intentionaldisconnect531.
- Prepared1, staged1(template0 plus seven targets), RF claim blocked1;
  competing allocation returned519(expected519), scope still ready1.
- After3seconds: final backing observationvalid1, restored1, image discarded1,
  scope state2(released), active_count0, allocations_blocked1, claimed0 and real
  RX generation0/0. Sampler/logger minimum free1352/928bytes.
- No observed panic/assert/watchdog/unexpected reset. No BIS event was scheduled
  during ACL; this is constructor ownership qualification, not mixed RF proof.

## Next publication/retirement boundary

The free-template/map2 lease mismatch is resolved for the unstarted path. Next
needs one independently owned job with a fresh gap anchor, selected backing ID,
programmer callback/token and deadline/EOF receipt. The prepared image must not
be inserted as-is: its native callback assumes the real global test owner and
its preparation time has elapsed. The regular backing writer still requires
ACL idle and raw28=0; this diagnostic does not bypass those checks or invent a
meaning for raw28. A dedicated one-event publisher must qualify the relevant
per-record inputs and shared end-request ownership before RF is enabled.
