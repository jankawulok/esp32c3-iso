# Native-owner host boundary

The native-owner test compiles production owner/service/config code and the pinned IDF ISO/NimBLE headers. Only RTOS task/storage services and native discovery/stream/retirement boundaries are mocked. Opaque host RTOS storage is a test substitute, not a recovered or asserted device ABI. The test never schedules a radio or validates controller timing/structure layouts. These headers are added only by the host runner and must never enter firmware include paths.

The host runner obtains include paths and preprocessor definitions from the configured native component compile manifest, excludes target libc platform headers, and uses host libc. On macOS it suppresses the SDK's NimBLE/BSD CIRCLEQ macro collision and drops unreferenced SDK inline transport sections. It does not replace or weaken firmware compiler settings. Assertions stay enabled. Each failure scenario starts in a separate process rather than clearing failed production ownership state.
