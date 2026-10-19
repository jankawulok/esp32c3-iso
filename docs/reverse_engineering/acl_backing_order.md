# ACL-safe backing selection: availability versus job order

## Scope and pins — 2026-10-19

Source-level implementation fix, informed by previously captured native IDs.
IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`, archive
SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Last hardware C3v0.4; no C3 USB serial port visible in this step. No flash,
controller writes, new native ABI or radio-admission qualification.

## Finding — CONFIRMED source

`c3_coex_backing_plan` deliberately proposes available IDs in ascending order.
`radio_candidate` previously compared that order directly with each receive
job's activity. Existing layout2 is2/3/8/4/5/6/7; for the observed ACL ID1,
free IDs are2/3/4/5/6/7/8. The same physical set has different job order, so
the former comparison would reject layout2. Layout3's1/3/4/5/6/7/8 order is
ascending and remains compatible with the earlier modeled ACL ID2 scope.
This was a software validation mismatch, not evidence of missing hardware.

## Implementation

Added pure `c3_coex_backing_ordered`, which retains the existing identity,
capacity and template0 checks, then validates each proposed job ID against
count, free raw state0, ACL exclusion and uniqueness. Output preserves the
caller's job order and is assigned only on success. An invalid map has a new
appended result code, leaving existing result numbers unchanged. No identity
snapshot is mutated and no native pointers are kept. More available slots than
jobs need not force selection of the ascending proposal's particular subset.

`radio_candidate` now validates its compiled job layout through this helper.
This does not change allocator freeze, HCI barrier, before/after identity,
generation, owner-task or retirement checks. Crucially the CMake radio-scope
and shadow gates STILL require map3: target map2 radio admission is NOT enabled.
Default-off ACL identity logging can report each known layout's observational
verdict; the logger neither selects a layout nor establishes an allocator lease.

## Validation

- Pure tests cover all3existing maps against ACL IDs1..8, preserving successful
  job order and refusing collisions transactionally.
- Layout2/ACL1 yields mask1fc and ordered2/3/8/4/5/6/7. Layout3/ACL1 is refused.
- Extra free backing, duplicate IDs, template0, out-of-range, busy-state IDs,
  malformed identity/capacity and null inputs are checked.
- Actual scope implementation is compiled/tested for map2/ACL1 and map3/ACL2
  with mocked native boundaries: allocation freeze, ownership, generation,
  barrier/publication race, changed AA, failed capture and retained cleanup.
  This host test does not override firmware CMake restrictions or model RF.
- Receiver host gatePASS; targeted allocation/scope testsPASS; target buildPASS;
  diff checkPASS. No new warning/error in this incremental target build.

Local built diagnostic image SHA256
`54e8ecbf35bb6bcd733ab3d4fbd1977fff59cd15362703c45625aa9393179e7a`, NOT FLASHED.
Last installed scratch-query diagnostic remainsab3d9813..., not audio playback.

## Remaining work

When C3 returns: observe the layout verdict with Mac ACL, then use an explicitly
bounded unstarted allocator scope to qualify mapped-record backing/identity
without native radio publication. Existing map2 ordering now has a correct pure
validator; it is not yet a live lease/staging receipt. Do not bypass the dual
backing function's ACL-idle guard. Actual mixed RF still needs a broadcast source.
Official ISO API coverage is unchanged.

## Tool boundary

REA tools were absent in this session. Pinned6.7.0 doctor reported Codex
registration drift; no client configuration changed. This step used existing
recorded controller evidence and ordinary source/build tools, not new REA
Evidence or a new decompilation. The tool issue did not block this source fix.
