# BIS start preparation write-set audit

## Pins and scope — 2026-10-18

IDF `fff9895c82d744c7237be8847347bdd1b07c6643`, controller `51d9dfd`,
archive SHA256 `2c503e2f86294f7284cec7c879abb2ad3d3c76252b27d85d682cb643880f08e7`.
C3rev0.4, Mac ACL central. Reverse-engineered native calls stay component-local.
No guessed native prototypes, H4 layouts or new RF mode settings.

## Audited boundaries — CONFIRMED static

| Boundary | Evidence | Writes / constraint |
|---|---|---|
| test power setter | `r_lld_test_set_tx_power`+18..1c calls rwip_rf+28 with a0=format,a1=ID; +32..6a selects mapped0x400+90*ID+24 | RMW low8 of indexed activity+24; not safe to invoke on a foreign record |
| power query | `r_bt_rtp_get_txpwr_idx_by_act_hack`+10..48 calls module516/504, fallback platform244 getter+1 | Local output byte only; rule helpers read database, write supplied output |
| antenna query | `r_bt_rma_get_ant_by_act`+10..62 calls module476/464, fallback platform56 bytes28/29 | Caller output bytes only; no direct MMIO or record writes |
| format rule lookups | RMA format+32, RTP format+2c invoke module524 | `r_rf_util_cs_fmt_convert`+0..22 is bounded format/table lookup, no stores |
| index rules | RMA index+0..42, RTP index+0..38 | Read flags/rule entry and write nonnull caller outputs; no database update |
| extended config getter | `r_sdk_cfg_priv_opts_ext_get`+0..8 | Returns static config pointer, no store |
| replacement start | `c3_rx_param_probe.c:replacement_start` | Calls setter for template0, writes template control bits6/7; builds local32-byte program and submits it, then publishes own state |
| publication wrapper | `__wrap_r_sch_prog_push` | Patches caller descriptor, invokes backing/job preparation and native queue publication; not a read-only query |
| native BLE programmer | `r_sch_prog_ble_push_hack`+80..c4,+14a..16e | Writes mapper0 scheduler slot indexed by producer; activity reference comes from descriptor byte24. Also has late-entry path; not arbitrary scratch RAM |

The helper closure is qualified against existing runtime table-target checks in
`c3_rx_owner_helpers_qualified`. Symbol names alone do not authorize calls.
These statements describe inspected bodies and pinned callees, not generic
side-effect guarantees for future controller versions or rule registrations.

## Global MMIO correction

The source contains a completion clear of600310d0, but current profile has
`C3_CIS_RE_RX_PRESERVE_GLOBAL_CONTROL=ON`: completion reads/records the value,
not clears it. `RX_CONSTRUCTOR_NORMAL_MODE=ON` also omits the legacy constructor
writes to60031000bit14 and600310d0bit27. Those inactive source branches are NOT
a demonstrated current blocker. Deadline end requests still affect shared
60031000, and RX/EOF ownership must remain separately qualified. No guard removed.

## Implemented scratch query and live test

Added component-owned `c3_start_values_query`. It queries only the existing
BIS template0/format29 selection, using raw register shims recovered above.
Result is three ordinary bytes(power index, antenna7/6), assigned transactionally
only when helper identity/output checks pass. No mapper or full power-setter
call; no native activity/MMIO/programmer write. Existing helper-qualification
counters are component-owned instrumentation. With pinned helpers disabled the
query returnsfalse. The production BIS start is unchanged; this is an internal
building block for a later staged start, not an ISO API or a radio submission.

Default-off `CONFIG_C3_CIS_RE_SCHED_START_VALUES_PROBE` adds this query to the
already-qualified24 no-radio pairs. Values are copied to the static callback
ring and logged by its task. Query failure stops the experiment after own-object
release. No allocation or logging in callbacks. Native ACL remains untouched.

Image SHA256 `ab3d9813d9a5349418d16308e93df6b619f55b4adf445f8fcdc37a50f0eaf982`
built/flashed/hash-verified. Mac connection45seconds,373GATT reads(last255bytes),
intentional disconnect(reason531). Results:

-24pairs,48start callbacks and48own-object releases0; no deferrals or ring drops.
-48/48scratch queries valid: power index11, antenna7/6=0/0 on this configuration.
-Two queries ran after the callback observed matching queued ACL head. This
 shows the pinned query path can execute in that scheduler context; it does
 not prove simultaneous RF or permit modifying an ACL activity.
-No observed assert/panic/watchdog/reset or unexpected disconnect.
-Full receiver host gatePASS(existing suites do not emulate these native calls).
 Target buildPASS(two existing diagnostic unused-function warnings), diffPASS.
 Query duration and scheduler-task stack high-water are not measured.

## Concrete next boundary

Current speaker record map3 uses1/3/4/5/6/7/8, conflicting with live Mac ACL ID1.
Existing map2 uses2/3/8/4/5/6/7 and is a candidate that avoids this observed ID;
its prior existence is not live coexistence qualification. Dynamic selection
must use a fresh validated ACL identity, allocator exclusion and backing receipt,
not assume every connection uses ID1. Dual-backing code currently rejects ANY
`lld_con_env` entry; this guard deliberately remains. Test query success does
not authorize bypassing it.

Next: qualify non-overlapping record ownership under the existing allocation
scope, then selected per-record staging. Native radio publication, foreign EOF,
RX-ring attribution and shared deadline writes remain gated. Broadcast-source
access is still needed for eventual ACL/BIS packet and playback qualification.
