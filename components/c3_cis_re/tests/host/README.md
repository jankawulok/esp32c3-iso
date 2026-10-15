# Native-owner host boundary

The native-owner test compiles production owner/service/config code and the pinned IDF ISO/NimBLE headers. Only RTOS task/storage services and native discovery/stream/retirement boundaries are mocked. Opaque host RTOS storage is a test substitute, not a recovered or asserted device ABI. The test never schedules a radio or validates controller timing/structure layouts. These headers are added only by the host runner and must never enter firmware include paths.

The host runner obtains include paths and preprocessor definitions from the configured native component compile manifest, excludes target libc platform headers, and uses host libc. On macOS it suppresses the SDK's NimBLE/BSD CIRCLEQ macro collision and drops unreferenced SDK inline transport sections. It does not replace or weaken firmware compiler settings. Assertions stay enabled. Each failure scenario starts in a separate process rather than clearing failed production ownership state.

The stream suite also runs production adapter/encoded queues/views/policy, with native bridges and radio/worker operations mocked. Its dispatch counter models the bridge contract and does not execute actual public ISO relay callbacks. Source-rejection liveness, bounded draining, confirmed reuse and retained failure are task-side assertions, not RF qualification.

The relay suites execute the production ISO relay and BIG callback registry with
actual SDK public/private host types and simulated task/time/critical-section
services. The paired suite explicitly enables the dual-backend compile option
only for that host binary; this does not modify firmware configuration. It checks
public callbacks, sequence/timestamp/path semantics and deferred termination,
not concurrent locking, controller retirement or RF scheduling.
