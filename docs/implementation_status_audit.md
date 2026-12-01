# Implementation-plan audit — 2026-10-28 (Historical Snapshot)

> [!NOTE]
> Historical point-in-time audit from 2026-10-28 (when ISO coverage stood at 8/21). For the current 21/21 ISO API coverage, 52 `esp_ble_audio_*` functions, reusable LE Audio GATT modules (`C3_CIS_RE_LE_AUDIO_GATT`), `examples/auracast_speaker`, and `esp-emu` verification, see [`README.md`](../README.md) and [`status.md`](status.md).

Documentation/code audit only; no new build, test run, RF capture or flash.
Historical test results below are recorded evidence, not rerun today. Repository
has existing uncommitted implementation work; this audit does not commit it.

## Plans crosschecked

- `reverse_engineering/native_iso_api_plan.md`: historical incremental API,
  crypto and receive work; old entries saying dual BIS/timestamps unsupported
  are superseded by README/status/integration evidence.
- `reverse_engineering/sparse_bis_backing_plan.md`: restricted independent
  backing/ownership experiments, not a complete scheduler replacement.
- `reverse_engineering/scheduler_replacement_plan.md`: live overlay versus
  eventual global arbiter ownership, timer/cancel/priority shadow stages.
- `i2s_sync_implementation_plan.md`: new observation-first output sync work;
  planned only, no implementation yet beyond existing aggregate EOF counters.
- `cis_feasibility.md`, `scheduler_explained.md`, `custom_scheduler.md`,
  `acl_bis_coexistence.md`, README and latest status/validation entries.

## Current implementation state

| Workstream | Implemented/recorded evidence | Remaining |
|---|---|---|
| Original read-only/ABI milestones | Recovered time/event probes, controller/scheduler/LLD evidence, trace infrastructure and custom events progressed to audio reception | Exact support remains pinned to audited IDF/controller/silicon; no universal ABI compatibility |
| BIS-only speaker | Selected BIS1/BIS2; restricted two-BIS FL/FR48k100 stereo; three-copy recovery, LC3/PLC, I2S output, lifecycle and reusable component | Broader profiles, long-run/interoperability qualification and accurate output synchronization |
| Official common ISO header | All21 symbols defined;8 functional in admitted receiver subset |13 explicit unsupported operations, including CIS and ISO TX; not complete native LE Audio support |
| ISO timing | Receive timestamp/sequence metadata implemented | Live timestamp accuracy, controller/local/output mapping and actual acoustic presentation qualification |
| BAP reuse | Opt-in source-level stream/control adapters and receiver frontend | Official BAP sink compatibility/control integration not complete; common ISO API alone does not provide all BAP/GAP services |
| Encryption | Key derivation/decryption/counter foundations with recorded host tests | Live encrypted radio/MIC capture, key/context delivery and authenticated playback qualification; public encrypted admission remains restricted |
| Live custom scheduling | Component policy/planning overlay, controller-boundary event handling and independent event records; retains native insert/program/LLD machinery | Global dispatch/timer/list ownership not replaced; robust deadlines/priority/cancellation/coexistence integration |
| BIS plus ACL | Default-off bounded mono and stereo audio tests; stereo20s run at300ms ACL interval recorded~3.6% concealment/channel | Continuous robust stereo, channel fairness, later-copy recovery, official callback delivery and normal-player integration |
| Reduced ACL margins | User-selected500us per side baseline and bounded successful listening/recovery evidence | Long listening exposed ACL timeout, PCM pressure and channel imbalance; not stable production qualification |
| Replacement arbiter | Timer-target model, six-way conflicts, pair priority and bounded whole-list transactional insertion shadow; recorded420000 differential cases and10000transaction invariants | Generation-checked commit, deferred cancel/retry lifecycle, options/shift semantics, sleep/coexistence contract, live shadow comparison and eventual handover |
| I2S synchronization | Existing free-running output, fixed PCM ring and aggregate DMA observation; review/plan written | Per-block tags, common sample timeline, clock map, shadow estimator, qualified actuator and aligned startup |
| CIS RX/TX | Parsers/models and reusable BIS timing/buffer/ownership foundations | Live CIS LLCP/instant handling, independent ACL/CIS execution, timed return packets, sequence/retransmission/ISOAL and API lifecycle |
| BIS TX on C3 | Not implemented in public API | Generic controlled TX evidence, complete broadcast source/ISO scheduling and interoperability |

## Scheduler: important interpretation

There are two different deliverables:

1. **Live custom scheduling overlay:** already used to prepare/select reconstructed
   receive activities and run bounded ACL+BIS experiments. Native arbiter,
   programmer, queue and LLD services still participate.
2. **Full replacement arbiter:** the planned owner of pending events, timer
   dispatch, cancellation and priority policy. Current newest work is OFFLINE
   shadow logic. No live global ownership takeover is established.

Separate component-owned first/fallback records prevent software identity from
being overwritten, but do not by themselves establish independent physical
backing, timer ownership or safe concurrent radio execution. Pairwise priority
math passing tests does not demonstrate successful native displacement.

The principal unresolved scheduler evidence is the live cause of BIS2 refusal/
starvation and phase-dependent ACL timeout under tight margins. Prepared boundary
instrumentation must be run before attributing either to a hardware limit or
assuming the whole-list shadow fixes it. REA artifact-adapter limitations are
not a radio/hardware impossibility; direct Ghidra/disassembly evidence exists.

## Recommended next work

1. Keep known working BIS-only speaker as baseline. First implement I2S plan
   Steps1–3 (timeline sidecars and tagged DMA observation), with no clock changes.
2. In parallel as a separate experimental build/workstream, finish offline
   generation-checked arbiter proposal commit and deferred cancellation lifecycle.
   Do not mix its runtime activation with I2S synchronization changes.
3. With C3/sender/ACL peer available, run the prepared500us boundary recorder and
   capture BIS2 admission/ACL timing before enabling new arbitration policy.
4. Compare shadow decisions against native decisions; qualify ownership, timer,
   callback, cancellation and sleep contracts before any takeover.
5. After stable scheduling, integrate continuous dual-BIS+ACL into the reusable
   official receive path. Keep CIS timed-response work a separate feasibility gate.

No defensible single overall completion percentage: basic playback, API symbol
coverage, replacement-arbiter completion and production reliability are different
measures. The8/21 (~38%) figure is only official common-header function coverage.

## Separate nRF/Mac work

Working nRF stereo BIS broadcaster and Sony BASS selector are not C3 TX/CIS
features. Sony relative volume through nRF is verified; Sony physical buttons
remain unresolved. Mac companion endpoint lacks BASS in the tested mode.
GMAS was not exposed on the tested Sony LE Audio connection. A newer read-only
PACS/ASCS probe is built but not yet flashed/captured; Sony microphone formats
remain unknown. This pending branch does not advance C3 scheduler replacement.
