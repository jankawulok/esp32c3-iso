# Reversible free-record staging alongside ACL

## Experiment — 2026-10-19

Pinned IDF/controller and record evidence are unchanged from
[the observer](acl_backing_observation.md) and
[sparse planner](sparse_bis_backing_plan.md). This experiment does not add an ABI.

Default-off `C3_CIS_RE_ACL_BACKING_STAGE_PROBE` requires the existing plain
allocator freeze and backing observer. Layout2 is fixed: 2/3/8/4/5/6/7,
excluding observed ACL1 and source0. It never invokes a native constructor,
programmer, scheduler insertion or RF/MMIO setter. Normal playback admission
and its ACL-idle checks remain unchanged.

The existing allocator wrapper is frozen, in-flight allocations are excluded,
and an HCI RSSI barrier completes before the binding capture. The diagnostic
requires the qualified one-ACL manager shape and free target states. This is
bounded experimental ownership under those conditions, not a general lease.

## Transaction and failure discipline

1. Revalidate mapped identities/nonaliasing and immutable ACL binding.
2. Save all 45 halfwords of source0 and each of seven targets.
3. Build a constructor projection in component RAM using the recovered
   `replacement_constructor` step6/7 stores and read-only `c3_start_values_query`.
   Freed advertising is NOT used as a constructed RX template. The synthetic
   source projection has format1004/raw28=0 for the pure planner; native raw28
   is never written. Synthetic AA/CRC/channel values are never submitted to RF.
   This projection alone is not an RF-ready constructor receipt.
4. Inside one critical section recheck manager/free-state/identity/source,
   then write only the qualified fourteen halfword offsets. Read back complete
   target records, including untouched identity and opaque words.
5. Hold the records for the existing three-second observation interval while
   the controller services normal ACL traffic.
6. Revalidate binding, source and complete staged records before restoring only
   those same fourteen offsets; verify all saved values before releasing the
   allocator freeze.

A failed staging/restore receipt or disconnect while held stops the diagnostic
and retains the allocation guard. It does not guess at cleanup or overwrite
unexpected changes. No partial-write rollback is claimed after corruption.
All logging is task-side. Static save/expected/source storage is about1.5KiB;
plan/capture stack and critical-section duration need live qualification.

## What success does and does not establish

Success demonstrates that these free backing fields can be staged and restored
while ACL packets continue. It does not establish shared RX descriptor ownership,
EOF dispatch, safe deadline MMIO writes, or concurrent BIS reception. Those
remain prerequisites for a bounded receive event; no radio gate is relaxed here.

## Results

CONFIRMED: first preflight safely refused freed source0 (format0000/raw28=1400),
without writes. Native source0 was not normalized to bypass that refusal.
The revised diagnostic reconstructs the fourteen-word projection only in RAM.

First successful image19b36331d1954a32208894b0fc24ef48209c72b71debb51ca68fe9dc30d6a270:
Mac ACL45seconds,330reads of255bytes; staged/restored receipts1/1 across3seconds,
both observationsvalid, intentionaldisconnect531. Sampler free1588bytes,
logger960bytes. No observed assert, watchdog, panic or unexpected reset.

A second build adds full manager-state and ACL-environment pointer revalidation
inside the write critical section, since allocation exclusion does not prevent
disconnect. Imagec3be7cd26db9733a8cda190aae78e372d28f2364bad16674638400e44eddd928
also passed staged/restored receipts1/1: Mac ACL45seconds,398reads of255bytes,
intentionaldisconnect531, sampler/logger free1588/960bytes. No observed
assert/watchdog/panic/unexpected reset.
Full host gatePASS; diagnostic buildPASS (two existing unused diagnostic-player
functions), diffPASS. No BIS packets were scheduled in these experiments.
Critical-section latency is unmeasured; stack results are bounded observations.

## Next RF boundary: recovered RX descriptor filter

CONFIRMED static on rev3 ROM ELF: `r_lld_rxdesc_check`4002022c reads the shared
cursor at p_lld_env+216. At40020398..3b0 it maps descriptor base0x1000,
reads halfword descriptor+12, shifts right11, compares with the caller activity,
and returns0 on mismatch. Only a matching ready descriptor reaches the status
check at400203b4..3ce. The archive `r_lld_rxdesc_check_hack`+a calls that ROM
routine and can apply error handling only on a positive result. Earlier ROM
branches can ingest shared hardware descriptors; this is not a side-effect-free
query. Activity filtering supports a shared-ring design but does not prove
IRQ nesting, pending-descriptor fairness or mixed EOF retirement at runtime.

The existing component uses queue-head callback/token matching for global end
requests, and native frees retain native behavior outside the owned drain.
Before enabling one mixed receive event, the constructor/lease must support the
observed FREE source0 plus nonoverlapping map2 without borrowing the read-only
probe as radio authority. Strict radio lease still requires source state6 and
firmware gate/map3; normal dual-backing still refuses any live ACL. These are
concrete integration prerequisites, not evidence of a hardware limitation.

An optional later experiment also stages FREE template0, reusing the existing
pure constructor builder. The original target-only option still preserves its
source. See [template/ring qualification](acl_template_and_ring.md) for the
separate gate, complete-record restoration checks and runtime limits.
