# ACL/BIS coexistence audit — 2026-10-17

SDK/controller pin: ESP-IDF `fff9895c82d744c7237be8847347bdd1b07c6643`,
controller 51d9dfd, C3 revision 0.4. This audit changes no controller code.

## Findings

| Classification | Evidence | Consequence |
| --- | --- | --- |
| CONFIRMED | `c3_native_receiver_start_rx()` requires `acl_idle()` before opening RX. Discovery recovery/rearm also require idle ACL. | Current player deliberately excludes simultaneous ACL reception. |
| CONFIRMED | `c3_bis_handoff_prepare()` waits for all manager activity states to be zero; if not idle, it can call `ble_hs_startup_go()` via `c3_bis_handoff_controller_reset()`, only after ACL-idle and scan checks. | Existing startup/reset fallback cannot be retained for a live ACL session. Do not bypass the idle checks. |
| CONFIRMED | `c3_rx_owner.c:replacement_constructor()` creates the fixed `lld_test_env`, changes shared mode `0x60031000`/control `0x600310d0`, programs the mapper-selected activity record and inserts the scheduler object. | A scheduled object exists, but event-scoped restoration of shared state alongside ACL is not qualified. |
| CONFIRMED | `c3_radio_callback_probe.c:complete_owned()` and group release write zero to `0x600310d0` before arbiter removal. | Current completion is qualified only for the exclusive receive path; other activity ownership must be considered before sharing. Do not blindly replace this with guessed saved-register restoration. |
| CONFIRMED | Paired recovery reserves 9 ms per 10 ms interval. The reservation includes six audio opportunities plus BIG control in the two-BIS profile. | Only 1 ms remains outside the reservation; phase, event duration and setup/exit guards matter. Reservation is not continuous on-air TX/RX. |
| UNKNOWN | Whether event-scoped shared mode/control handling can preserve ACL with the current receive constructor/callbacks. | Need comparison with normal ACL start/end register consumers and scheduler dispatch boundaries. Shared addresses alone do not prove incompatibility. |
| UNKNOWN | Simultaneous ACL/BIS stability, loss rate, LLCP/security and power behavior. | No live coexistence claim or hardware no-go conclusion. |

The H4 source/archive evidence remains in `h4_timing_and_c3_peripherals.md`:
ISO software enters the shared controller scheduler. ISO-associated modem writes
are not evidence of an independent radio. C3 needs scoped ownership and timing,
not just an added FreeRTOS task or removal of its admission checks.

## Timing model

`tools/analyze_coexistence.py` enumerates ideal periodic phase orbits on an integer
microsecond grid. ACL occupancy is supplied by the caller; it is not inferred
from PHY or MTU. It ignores clock drift, scheduling jitter, variable ACL event
extension/retries, setup/exit time except supplied edge guards, and LL procedures.
It does not configure the controller or prove an ACL can negotiate the chosen
anchor/occupancy. Examples:

```sh
python3 tools/analyze_coexistence.py --acl-interval-us 30000 --acl-occupancy-us 500
python3 tools/analyze_coexistence.py --acl-interval-us 48750 --acl-occupancy-us 500
python3 tools/tests/test_coexistence.py
```

With 9 ms/10 ms reservation and no guards, a hypothetical 500 us ACL event at a
30 ms interval has 501 safe initial phases on the 10000-phase grid (9000..9500).
A 48.75 ms interval repeats eight phases across 390 ms; none keeps all events
outside that reservation. These results concern **every** ACL event fitting;
real controllers can miss some events, which needs separate supervision/loss
analysis. Even a 1 ms event at 30 ms has no slack before adding real guards.
Reducing the reservation may help, but does not resolve shared-state ownership.

## Read-only hardware check

C3 USB was reconnected; serial identifies BT MAC `3c:84:27:af:3d:ea` and the
existing continuous player. At approximately 14 seconds it reported 1199 valid
frames per BIS, zero lost frames/decode errors, recovered copies 11/5, nonzero
PCM peak 23876, I2S drops zero and one unchanged startup underrun. No assert/panic
was observed in this short capture. This is a BIS baseline, **not** coexistence.

Debian SSH worked; MT7925 hci0 was available with no connected devices. A short
LE scan did not report the C3 address, consistent with advertising suppressed
while playback owns the radio. Scan was stopped afterward. No connection was
attempted against an undiscoverable device; no firmware was flashed. Captures
remain outside Git. Serial is closed.

## Next experiment sequence

1. Recover shared control/mode ownership across normal ACL event start/end and
   compare with the replacement receive callbacks. Determine which operations
   are global startup actions versus event-scoped programming; use recovered
   call sites/offsets, not guessed register meanings.
2. Add a separate opt-in no-reset startup and activity allocator path that can
   refuse incompatible ownership without disturbing ACL. Preserve default
   exclusive playback and all queue-retirement checks.
3. Begin with one bounded, no-TX receive activity in a measured free ACL gap;
   trace arbiter start/end, ACL event counter, shared-state transitions and HCI.
   If no safe gap or retirement receipt exists, reject the experiment.
4. Then attempt one-BIS first-copy reception with a controlled central interval,
   progressing to recovery/two BIS only after shared activity handling is stable.
   Initial low-duty reception is an experiment, not a replacement playback profile.
5. Measure concurrent ACL+BIS over longer runs before BASS/Assistant control.

Do not turn off idle checks in the existing handoff, reset a controller holding
ACL, or resume advertising during exclusive RX merely to force a connection.
