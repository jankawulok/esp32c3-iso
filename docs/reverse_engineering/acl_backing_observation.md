# Bounded read-only backing observation under ACL allocation freeze

## Scope and pins — 2026-10-19

IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`, archive
SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Last hardware C3v0.4. No C3 USB port present: this step is code/host/build
validation, not a hardware result or a new native ABI recovery.

## Implemented diagnostic

Default-off CMake `C3_CIS_RE_ACL_BACKING_OBSERVER` requires the plain allocator-only
ACL freeze probe. Shadow admission and radio-scope probe combinations are refused.
It does NOT enable map2 for native radio admission or alter the receiver layout.
The existing sampler acquires the allocator probe scope after settling, observes
known map2(2/3/8/4/5/6/7), holds the existing3second scope, observes again and
releases it. It performs no activity-record, MMIO or native programmer writes.

A failed first observation releases this unstarted read-only scope and stops the
experiment. A failed final observation also releases it and reports refusal.
Unconfirmed release retains ownership/failure state. Existing guarded allocator
behavior is unchanged; this observer is not a way around that guard.
The probe sampler stack is3072static bytes when enabled; its hardware high-water
and capture latency remain unmeasured. Two observations, not continuous tracing.

## Capture boundary

`c3_coex_backing_observe` is built only with the observer enabled. It requires
the calling task to own the existing allocator-only probe. It captures ACL
identity, validates proposed IDs, resolves source0 and target mappings outside
the critical section, then bounds-checks addresses. Inside one short critical
section it rechecks the manager/count and reads target raw state/record identity
plus source identity. A second ACL capture and pure validation follow. Output
is assigned only on complete success. No mapper is called inside this observer's
critical section; the existing manager snapshot uses its qualified getter.

This reuses evidence for mapper selector0x400, stride90, record identity+2 and
manager stride68/state+64; it defines no new native C structure. Receipt fields
are ordinary component-owned observations. Upper identity bits are preserved
and compared for continuity, not assigned invented meanings.

## Pure validation

`c3_backing_observation_validate` combines existing strict ACL identity/freeze
shape, ordered-map availability and mapped-target validation. It rejects:

- ACL binding/count/AA/CRC changes between before/after samples.
- Source/ACL address overlap, or a source low5 identity other than0.
- Target/ACL overlap, including partial aliases despite a plausible logical ID.
- Source/target or target/target overlap, invalid range/alignment, wrong target
  identity/order, duplicate IDs or nonfree target state.

`c3_backing_observation_same` checks two individually valid observations for
continuity of the immutable ACL binding, source address/full raw identity and
each target address/full raw identity. ACL counters, PHY and scheduler pointers
can advance. Output masks remain unchanged on validation failure.

CONFIRMED by host tests: map2/ACL1 fixture passes; aliasing, stale state,
wrong identity/order, invalid address/count/null input and changed backing are
rejected. Tests also distinguish individually valid moved backing from stable
backing. This is memory/identity logic, not an emulation of the native mapper,
FreeRTOS serialization, controller lifecycle or RF behavior.

## Important limits

Even success is an OBSERVATION, not a lease, constructor, write permission or
radio admission receipt. The existing allocator wrapper excludes new calls
through its qualified entry; alternative allocation/publication paths remain
part of the earlier scope limitations. Before/after matching cannot establish
arbitrary lifetime or absence of ABA. No code uses these observations to modify
records. Source0 need not yet contain a constructed BIS template; this step
checks backing identity, not complete RF configuration.

## Validation and next experiment

Full receiver host gatePASS; target observer-enabled buildPASS; diff checkPASS.
No new compiler warnings/errors in this incremental build. Built diagnostic:
`11eb6a1a3f86a1e19f241f5b78747dc3b50db0a1cf0e2d8b0452e891035f2e46`.
NOT FLASHED. Last installed image remains scratch-query diagnosticab3d9813... .

When C3 is available, hold a Mac ACL connection and inspect the two explicit
`ACL backing observation final=0/1 valid=1` results plus freeze state2, continued
GATT traffic and clean disconnect. Any failed observation/release must be
analyzed before adding record staging. Only after that bounded qualification
should selected native-record writes be considered under a stronger proven
ownership scope. No BIS transmitter is needed for this read-only check; actual
mixed ACL/BIS RF remains dependent on a broadcast source.
