# Packaging validation

2026-10-14, ESP-IDF commit fff9895c82d744c7237be8847347bdd1b07c6643:

- Fresh BIS player project build from the standalone repository: PASS.
- Compile commands resolve controller-extension sources to this repository, not the original investigation component.
- Fourteen host receiver suites: PASS. These do not test the radio.
- Generated firmware/captures are ignored and excluded from the initial commit.
- No hardware flashing performed for packaging; normal BIS2 speaker image remains installed.

Known runtime limitations and diagnostic results are recorded in status.md. A standalone build is not a new interoperability or radio stability qualification.

Delivery observer change: target build and all fourteen host suites PASS. Live single-BIS1 player capture confirmed advancing decoded frames and observation counters; no radio timing or reservation setting changed. Captures remain outside the repository. Advisory snapshots are not ownership/restart receipts.

Asynchronous progress logging: relocated player build and fourteen host suites PASS. Live single-BIS1 run55s, radio/SDU/I2S timing unchanged. Output wait maximum8,741us stayed flat through all reports; previous21,696us was not reproduced. Logs excluded from commit. Two-BIS behavior not tested in this step.

Profile/delivery/run extraction: target player build PASS without compiler warnings; sixteen host suites PASS. Expanded dual-BIS tests cover borrowed payload pointers, common sync/presentation references across controller wrap, matching counters, independent missing views and unchanged outputs on malformed pairs. Profile tests cover matched FL/FR, capacity, subgroup, frame size, presentation delay and unsupported-second-BIS rejection. Native controller run/error-retirement paths are target-build checked, not host or hardware validated. No flash performed.

Packet router/compact acquisition: player target build PASS without compiler warnings; seventeen host suites PASS. New task-side router tests exercise provenance/shape rejection, map filter/publication failure, CSSN acknowledgment, termination latching and fault blocking. Combined native acquisition and metadata bridging are target-build checked only. No flash, live RF, callback/stack or runtime recovery qualification was performed.

Encoded service: player target build PASS without compiler warnings; eighteen host suites PASS. New tests cover selected BIS identity/copy validation, submit backpressure/copying, sequence wrap/gaps, duplicate/stale rejection, unchanged state/output for invalid deliveries and dual loss/recovery across controller wrap. Native official dispatch and worker ownership admission are target-build checked, not live-tested. No flash performed.

Native owner lifecycle: warning-free player target build PASS; eighteen host suites PASS. Added a controlled stop/idle-wait regression requiring the original non-null application context. Native startup/rearm/detach and default20ms wait are target-build checked only, with no flash/live qualification. Failed native completion stays failed even if an application hook returns true.

Stream adapter / encoded-only example, 2026-10-15: fresh `examples/iso_receiver` configuration and target build PASS, linked `c3_native_receiver_stream_run` confirmed in the map; no LC3/ADF dependency. Binary size 0x8eea0 (44% app partition free). Existing player regression target build PASS (0xb84a0, 28% free). Both final builds have no compiler warnings/errors. Eighteen host suites PASS, including pending dual-copy counts before/after wrapped deadline delivery. `git diff --check` PASS. Initial compile/header and wrapper archive-link failures were fixed and rebuilt. The stream adapter itself is target-build checked, not host lifecycle or live RF qualified. No flashing; callback cadence, task stack headroom, cancellation/retained-failure cleanup and continuous reacquisition remain hardware checks.
