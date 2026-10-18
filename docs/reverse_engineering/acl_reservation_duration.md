# Native ACL reservation calculation

## Evidence and scope

2026-10-18, CONFIRMED static instruction/data flow in the pinned C3 archive:
IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`,
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
Last hardware revision observed: v0.4. No hardware test, flash, native call,
controller mutation or new ABI declaration in this investigation.
Offsets below are function-relative objdump offsets with archive relocations.
Raw field names deliberately avoid assigning unverified protocol meanings.

## Base calculation

`r_lld_con_evt_time_update` obtains `lld_con_env[ID]` as its environment.
At +96..aa it computes `S = u16(env+136) + 150 + u16(env+138)`.
At +14a..166 it stores `2*S + u16(sdk_cfg_priv_opts+50)` to both
`env+92` and `env+16`. The latter is the scheduler duration, in half-microseconds
(HUS), consumed by ACL start. Subsequent configuration branches can overwrite it:

- platform getter(+56), returned byte+21 == 0: retains that base result here.
- byte == 1: +204..218 caps it against `1250 * s1`, then optional preference
  object(+12/+16) logic at +25c..298 may replace it with another multiple of1250.
- other byte values: +29c..2e0 derives limits from env+118/+120 and stores a
  multiple of1250. Exact configuration enum meanings remain UNKNOWN.

`s1` also depends on interval-like env+100, `rwip_prog_delay`, raw env+132 flags,
env+122, `p_lld_env+212` and env+116. Do not simplify these branches into a
universal packet-duration formula. Earlier +26..70 can raise env+136/+138 to2704
for raw PHY indices2/3; optional IP+848 can subsequently limit those fields.
The semantic labels and complete legal index domains need separate validation.

## ECO overwrite — important for proposed reductions

`r_lld_con_evt_time_update_eco` first calls the base function at +16.
It obtains the same platform getter(+56); only if returned byte+21 == 0 does
it run +30..82:

```text
index = u8(env+147)
if index == 3: index = 2
F = u16(fixed_tx_time + 2*index)
R = max(2500, 2*(max(u16(env+136), u16(env+138)) + 150 + F)
              + u16(sdk_cfg_priv_opts+50))
u32(env+92) = R
u32(env+16) = R
```

This is transcription of data flow, not a callable implementation or a complete
PHY timing specification. The floor2500HUS equals1250us. This is a SOFTWARE
policy on this branch, not evidence of an immutable hardware limit. ECO then
passes the low16bits of this result to IP+1836 (+84..9c), matching the base
notification call shape. Archive relocations also reference the ECO wrapper
from patch setup; the active runtime pointer and branch still need capture.

Thus a smaller preferred limit in the base function does not establish a
smaller final reservation on this ECO branch. Neither a1ms reservation nor
arbitrarily editing env+16 is justified. The earlier observed5372..5374HUS ACL
reservation is consistent with a data-dependent calculation; this audit does
not reproduce it without its raw inputs.

## Existing preference path

`hci_vs_set_pref_slave_evt_dur_cmd_handler` +50..62 reads a parameter halfword
at+2 and normalizes parameter byte+4 to boolean; it passes internal ID and
those two values to IP+896. The relocation identifies the target as
`r_lld_con_pref_slave_evt_dur_set`.

The setter saves input a1 to env+116 at +3a, calls IP+844 at +40..44, then
replaces bit13 of env+132 with shifted input a2 at +46..54. It uses native
critical-section entries and an existing-environment check. Symbol naming is
not sufficient evidence for units, HCI opcode, public handle conversion,
legal range or safe use during BIS. No prototype or command is added.
The call occurs BEFORE the flag update: do not assume the update call observes
the new bit13 value. This ordering should be retained in any future analysis.

`r_lld_con_evt_duration_min_get` +18..28 returns env+92 (or zero if absent)
inside native critical entry/exit. Despite its name it reports the stored
calculated field, not an independently proven hardware minimum.

## Consequences and next experiment

CONFIRMED: there are native software controls and configuration-dependent
reservation rules. DISPROVEN as a general assumption: a preference setter
necessarily forces a1ms final reservation. UNKNOWN: the active branch and
minimum safe reservation for our connection profile, and simultaneous ACL/BIS
radio ownership. Existing ACL-idle guards remain enabled.

When hardware is available, capture the active timing-update target, getter
byte+21 and raw inputs above alongside `c3_coex_acl_timing_capture`, under one
coherent read-only observation. Compare the derived ECO result to observed
+16/+92 before proposing any bounded parameter change. Reducing data length or
changing PHY is a hypothesis until that comparison succeeds. A short software
reservation alone does not qualify the shared baseband or packet-owner path.

## Live read-only confirmation — 2026-10-18

CONFIRMED on C3v0.4, Mac CoreBluetooth central, one ACL. Opt-in
`C3_CIS_RE_ACL_IDENTITY_PROBE=ON` now advertises without launching BIS owner,
and captures duration/raw inputs to the existing static task/log ring.
Sampler stack2048bytes; no ISR logger or controller-state write added.
The getter is the already-qualified platform+56 path. ROM ELF independently
identifies `fixed_tx_time` at3ff1f510 with size8; reads require that pinned
address and bounded index. The optional capture remains normal-task only.

Image SHA256 `629a1e53e35122230ac0cf7902a80252e764ff28a42db2646cf2cd11cc502297`
built, flashed, esptool hash verification passed. Full4MiB pretest flash backup
is outside Git. Same IDF/controller pins as above. Mac held ACL for30seconds
and discovered servicefff0, then intentionally disconnected (C3reason531).
Connection interval15ms, latency0; documented GAP update changed supervision
from360ms to4000ms. This is normal BLE control, not a reverse-engineered write.

All31 logged timing samples have config21=0, valid calculation and stored+92
equal to the recovered ECO calculation. Runtime IP+844=4038c7e8 equals the
linked `r_lld_con_evt_time_update_eco` symbol. Observed inputs/results:

| Phase | raw136/138 | raw147/148 | fixed | private margin | stored+92HUS | scheduled+16HUS |
|---|---|---|---|---|---|---|
| Initial |2120/2120|0/0|80|400|5100|5272|
| Negotiated |1064/1064|1/1|44|400|2916|3088 or3224|

Thus the active ECO branch is confirmed, but the2500HUS clamp is NOT BINDING
in this experiment: calculated minimum2916HUS=1458us already exceeds it.
Scheduled occupancy was1544us or1612us after negotiation, not simply the
stored minimum. Additional reservation expansion has not been recovered;
do not attribute it to drift without tracing its writer. Reducing the clamp
alone would have no effect on these samples. Actual RF occupancy remains
unmeasured, and no mixed ACL/BIS qualification is implied.

No observed assert/panic/watchdog/reset; all probe drops0. Logger minimum
free stack984bytes, sampler1180bytes. A pre-connect advertising-completion
callback attempted a redundant restart, rejected by NimBLE rc6; ACL then
connected normally. This diagnostic startup warning is recorded, not counted
as a controller failure or claimed fixed. No source packet/RF test performed.
Next: trace the additional env+16 expansion and evaluate supported data-length
controls before considering any shorter reservation. Preserve idle guards.

## Scheduler expansion and coexistence alternatives — 2026-10-18

CONFIRMED static: `r_lld_con_sched_hack` +2d8..2e0 loads env+92, adds s1,
and writes env+16 immediately before insertion at+2e8..2ee. The preceding
+2ac..2d8 path shifts the start earlier by s1/2 using coarse625HUS/fine
normalization. Thus this writer expands occupancy on the leading side; the
86/154us live excess must not automatically be interpreted as trailing RF use.
The complete s1 construction is configuration/elapsed-time dependent (+206..2aa);
clock-uncertainty interpretation is LIKELY, not yet a confirmed complete model.

Design alternatives, all UNQUALIFIED for mixed operation:

- Distinguish CPU preparation lead from exclusive RF occupancy. The observed
  931us callback lead is not independently measured radio occupancy. The calendar
  with exclusive setup is deliberately conservative; FIT/non-FIT there is not
  hardware feasibility. Compare start callbacks, programmer queue ownership,
  actual RX/EOF and shared MMIO before allowing preparation during another job.
- Match a future ACL reservation first, then select BIS receive opportunities.
  Omitting two adjacent redundant copies of one BIS on selected events can make
  a contiguous gap while retaining its first copy and other BIS/control jobs.
  This trades loss resilience for control traffic and requires a new verified
  admission policy; current cancellation is only after accepted payloads.
- Where the peer accepts connection-parameter changes, seek a repeatable ACL
  phase relative to BIG anchors rather than shrinking both event windows blindly.
  Existing Mac ACL interval15ms alternates phase relative to a10ms BIG.
  Intervals20/30ms would repeat a phase if accepted; phase placement itself is
  not guaranteed by the interval request. No such request/test performed here.

Actual hard boundaries to qualify are serialized RF use, record/packet ownership,
retuning/start/stop latency and interrupt deadlines. A scheduler duration clamp
alone establishes none of those boundaries. Preferred next experiment is
source-off queued no-radio/BIS-shaped activity preparation alongside live ACL,
with native ACL unchanged, independent records and existing retirement guards.
An actual radio receive job must remain gated until shared-state audit and
that bounded experiment succeed. No guard relaxation or new flash in this step.
