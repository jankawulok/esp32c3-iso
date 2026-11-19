# Final BIS insertion diagnostics

## Purpose

The controlled two-BIS/ACL runs reach preflight repeatedly for BIS2 but deliver
few BIS2 payloads. This is an unresolved software admission/scheduling gap. Neither
an RF hardware limitation nor a particular final rejection is confirmed.

`c3_acl_controller_noop_try()` now records the final admission path separately
from `c3_acl_controller_preflight.c`. Instrumentation is compiled only for the
experimental `C3_CIS_RE_ACL_CONTROLLER_STREAM` path. It does not enable that path
in normal playback and does not change native offsets, guards or RF settings.

## Records

Six fixed records cover BIS1/BIS2 and copies1/2/3. Controller-task updates use
bounded counters; normal tasks print them once after stream completion. No callback
logging or allocation. No unbounded event history is retained.

- `entered`: final submission calls with a valid BIS/copy identity.
- `lease`, `state`, `claim`: refusals before protection, or batch claim failure.
- `reason`: protection evaluator outcome, below.
- `lead_min/max_hus`: modular first-event lead at the final protection check.
- `age_max_hus`: age of the supplied timing snapshot at that check.
- `snapshot_epoch`: snapshot refusals also observed with invalid/changed epoch.
  This observation occurs after refusal; it is diagnostic, not an atomic cause proof.
- `expired`: later publication-lead check failed after preparation.
- `insert_refused`: a native submit helper failed; the existing fault/retention
  behavior is preserved. This includes ambiguous native outcomes.
- `inserted`: all planned native insert helper calls completed successfully.
  It is not radio reception or successful SDU delivery.

Counters count attempts; retries may refer to the same payload. They cannot be
subtracted from unique SDU delivery totals to derive packet loss. An initial
state refusal can combine fault, batch-claimed, invalid input or selection failure.

| Reason | Meaning |
| --- | --- |
|0|Protection allowed; later publication is still guarded.|
|1|Invalid publication-lead argument.|
|2|Model/generation/selection not admitted.|
|3|Tracked snapshot conversion failed: identity, age, epoch or snapshot agreement.|
|4|Observed pending/active/secondary/programmer ownership not idle as required.|
|5|Next protected ACL cutoff is not in the future.|
|6|Request geometry or event span invalid.|
|7|Insufficient publication lead at protection check.|
|8|Request crosses the protected ACL cutoff/event horizon.|
|9|Lifecycle epoch changed at the final protection check.|

The existing boolean `c3_acl_protection_before_anchor()` delegates to the same
reason evaluator and allows exactly reason0. This is our own software contract,
not a recovered native controller status code or ABI.

## Qualification

CONFIRMED: target builds, host gate and focused admission classification tests
pass. Existing admission boundary tests remain enabled. Normal playback build
also checked; no diagnostic firmware was flashed for this increment.

UNKNOWN: actual final refusal distribution. Next live diagnostic must retain
500us setup/tail policy and native3075HUS publication guard, use one known USB
source writer, and join preflight attempts, final outcomes and native retirement.
Instrumentation adds bounded controller-task work and may affect very tight
publication timing; compare later with counters disabled before claiming timing
or audio-quality improvement.
