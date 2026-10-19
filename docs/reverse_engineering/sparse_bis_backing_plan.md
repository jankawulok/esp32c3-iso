# Sparse BIS backing preparation

## Scope — 2026-10-19

IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`.
This is a source-level extraction of the existing qualified dual-backing stores,
not a new native layout or a controller ABI. Last hardware C3v0.4; C3 USB is
absent. No hardware run or flash in this step.

## Implementation

Added pure `c3_rx_backing_group_plan`, with fixed component-owned source,
request and patch types. It builds up to7patches containing exactly14halfwords
at the existing offsets:

```text
0,4,12,14,16,18,22,24,26,40,42,74,76,78
```

Native identity+2 and opaque fields such as+86 cannot occur in this write set.
The copied source must retain the existing backing preconditions(raw+4=1004,
raw+28=0). Requests supply AA,24bit CRC and data channel0..36; higher-level
protocol/access-address validation remains with the existing receiver.

Source values are preserved except AA/CRC and low6 channel bits. In particular,
CRC+18's high byte and channel+22's high bits are retained exactly as the prior
native-store path did. BIS1/BIS2/control requests are separate, including their
separate CRC values. The planner validates every request and computes into
local fixed storage before publishing its caller-owned result. Failure leaves
the full output unchanged, including when the last job is invalid.

Default-off CMake `C3_CIS_RE_RX_SPARSE_BACKING_PLAN` connects it to the existing
seven-job dual-backing path. That path still performs ALL old ACL-idle, manager,
source and target checks first. It snapshots the14source halfwords, builds all
requests, prepares the complete group, then writes only those same14offsets per
record. This removes transient copying of source AA/CRC/channel followed by
replacement; the final values are staged in RAM first. No identity stores, new
native offsets, allocator calls, MMIO changes or radio publication are added.

This is validation-before-stores, NOT atomic hardware commit or rollback. Once
native stores begin, existing serialization/ownership remains essential. The
new option does not use the read-only backing observer as write permission,
and does not permit ACL alongside BIS. DefaultOFF retains the prior native
store implementation until hardware comparison is possible.

## Resource/placement evidence

Seven static sparse patches add196bytes when the experimental backend branch
is enabled. The pure builder uses fixed local storage; target object prologue
reserves208stack bytes, in addition to its caller's source/request temporaries.
No heap, logging, locks or native helper calls in the builder. Hardware callback
stack high-water and execution timing remain unmeasured.

Target objdump symbol table confirms builder in`.iram1.1` and14byte offset table
in`.dram1.0`. This is object placement evidence, not runtime latency qualification.

## Verification

Full receiver host gatePASS. New production-planner tests apply sparse patches
to ordinary90byte RAM fixtures and confirm distinct BIS/control AA/CRC/channel
results while EVERY byte outside the write set remains unchanged. Identity+2
and opaque+86 are explicitly checked. Tests cover maximum channel/CRC, source
preservation, partial group output boundaries, invalid final job and null/count/
source-precondition failures. No controller mapper or RF is emulated.

ExperimentalON target buildPASS, SHA256
`c69a477579e6fff4a723fd07000c4e2e5cd0f6b33aa7678846e23232d17769e7`.
DefaultOFF regression target buildPASS, SHA256
`a945c77ebf8a3d5e445bdcb26c5f83799afb42b884acd3a101dd6a7dd61634a2`.
Both are unflashed. Diff checkPASS; no new compiler warnings/errors. Local
cache restored to sparseOFF, while earlier ACL/backing diagnostics remainON.

## Next hardware step

First run the pending read-only backing observer with Mac ACL. Separately,
when a broadcast source is available, compare the sparse path with the old
playback path, including packet recovery, foreign-record canaries, native
retirement and callback stack/time. Do not enable mixed ACL/RF or remove idle
guards based on RAM-plan success. Official ISO API coverage is unchanged.
