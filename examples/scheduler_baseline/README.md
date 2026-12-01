# ESP32-C3 scheduler startup baseline

This diagnostic boots the stock controller and initializes NimBLE on ESP32-C3
ECO3 or later. It observes the route table, list roots, programmer queue,
descriptor controls, clock routes, both scheduler timers, and Bluetooth
interrupt sources before the host task starts. A second sample follows a
500 ms FreeRTOS delay. The app then returns and the controller stays enabled.

The project compiles selected scheduler readers from the shared component.
It has no BIS playback task or legacy scheduler wrapper. The samples record
startup state and leave lifecycle exclusion through a route switch unverified.

With the pinned ESP-IDF environment active, build with a separate configuration
and build directory:

```sh
idf.py -C examples/scheduler_baseline -B /tmp/c3-scheduler-baseline \
    -DSDKCONFIG=/tmp/c3-scheduler-baseline.sdkconfig build
```

The app is silent. Flash the BIS player image to resume playback.

Add `-DC3_SAMPLE_SCHED_ALARM_PROBE=ON` to exercise the alarm model
with an independent GPTimer interrupt. The probe queues alarms for 20, 40 and
60 ms, cancels the middle alarm, and rearms the timer from the model after
the first dispatch. A C3 v0.4 run woke once per surviving alarm at 20,022 µs
and 60,006 µs. Both alarms retired, the model returned a disabled timer
target, and the controller idle check passed afterward. Bluetooth HS dispatch
and replacement-route activation still require a separate hardware test.

Each sample now prints the awake predicate, MIE state, interrupt masks before
and after sampling, the programmer producer/consumer/count, disabled readback
for HS and HUS, and the four hook bytes when IP+0x860 points to the pinned ROM
address. The existing summary reports the two idle decisions and full route
image equality. A clean baseline requires both idle samples, stable routes,
awake=1, MIE clear, zero observed IRQ and queue count, and both timers disabled.
This measures a bounded pre-host window. Producer exclusion across a live
route write and callable-hook qualification remain separate gates.

C3 v0.4, ESP-IDF v6.1-dirty, controller 51d9dfd. Both explicitly MIE-masked
samples passed all idle checks and had identical full route images. The
insertion target was 0x40001500 and IP+0x860 pointed to 0x40001ce0 with four
zero bytes. The independent timer experiment retired and its controller
idle check also passed. The first revision of the diagnostic measured
MIE still set under the FreeRTOS critical section alone. The verified run
explicitly saved, cleared and restored MIE around the snapshot.

Diagnostic app SHA-256: 6b70c013d02d345a5f0b40ad4233946386f0ae4129b13f4632f72c1bc4499a02

Enable `-DC3_SAMPLE_SCHED_TABLE_SWAP=ON` to exercise a brief pointer swap
before starting the host. The probe copies all 633 words into static
storage, checks the original pointer and image with MIE masked, publishes
the identical copy, verifies it, then restores and verifies the original
before unmasking. It issues no controller commands while the copy is live.

C3 v0.4 with both diagnostic options enabled reported
`identical table swap verified=1 restored_idle=1` and
`independent timer probe retired=1 controller_idle=1`. This establishes
pointer publication and restoration in the observed pre-host window.
Executing changed routes, swapping during traffic, and producer exclusion
across full activation and retirement remain unqualified.

Enable both `-DC3_SAMPLE_ACL_HOOK_TRACE=ON` and
`-DC3_SAMPLE_SCHED_ACL_TABLE_COPY=ON` for the live-ACL publication probe.
After a successful central connection, it copies all 633 words into static
internal RAM, masks local interrupts only for the aligned route-pointer store,
keeps the identical table published for 1.5 seconds, then restores the stock
pointer under the same short exclusion. The ACL frame observer records the
table base sampled before the ROM callback.

C3 v0.4 passed the active-copy probe: the copied table was published and
stable, a status-0 callback observed its base and returned the same raw value
as the stock table, and the stock pointer was restored. The ACL stayed up
until the central disconnected it. No reset or assertion occurred. This only
validates identical-pointer publication during the observed peripheral ACL;
it does not qualify timer ownership, scheduler retirement, or full scheduler
takeover.

Enable `-DC3_SAMPLE_SCHED_ACL_INSERT_FORWARDER=ON` to run a bounded live-ACL
replacement-entry check. The captured source table already points IP+0x6b0 at
the link-time IRAM observer. The probe copies the full route image and changes
only that entry to a separate IRAM component function, which counts calls and
forwards the raw candidate to the original ROM insert function. After 1.5 s it
restores the stock table pointer. No candidate fields or scheduling decisions
are changed by this diagnostic.

C3 v0.4 reported `published=1`, then `stable=1 restored=1 calls=133`; the
live status-0 callback sampled the copied table while it was published. The
ACL remained active until the central disconnected it, with no assert or
reset. This validates one replacement entry’s call path and ROM forwarding
under peripheral ACL traffic. The ROM still owns insertion, arbitration,
timers, and radio programming; this is not scheduler takeover.

Enable `-DC3_SAMPLE_SCHED_CHANGED_ROUTE=ON` for the single-entry diagnostic.
It verifies the live planner remove target against the pinned ROM thunk,
then calls it with a null node and checks for zero. Under the same MIE mask
it publishes a copy with only IP+0x6f4 replaced, calls that entry through the
live table, and checks that the diagnostic handler ran exactly once and
returned zero. The full stock table is restored and checked before unmasking.

On C3 v0.4, the build with all three diagnostics enabled reported
`planner NULL route verified=1 calls=1 restored_idle=1`. The identical-table
and independent timer checks also passed in the same boot. This test uses
an explicit diagnostic caller and an empty planner. Native dispatch and
removal of a live node remain unverified.

The changed-route diagnostic also triggers the stock ROM planner check
thunk (0x40001510 to 0x40030668) while only IP+0x6ec is replaced. The
ROM tail-calls that slot with a0=1, a1=0, a2=0 and a3 equal to the input
check buffer. The replacement records the four arguments and returns raw
status 3. The diagnostic checks that status after it propagates back, then
verifies full stock restoration before unmasking.

C3 v0.4 reported `ROM planner dispatch verified=1 calls=1 args_ok=1
restored_idle=1`. The explicit NULL removal, identical-table and independent
timer probes also passed in the same boot. This proves native ROM dispatch
into one replacement entry under a synthetic pre-host trigger. A normal
radio workload still needs to exercise an intercepted route.

Enable `-DC3_SAMPLE_SCHED_ADV_ROUTE=ON` to run a separate 500 ms
nonconnectable advertising diagnostic. The image publishes an otherwise
identical table with IP+0x6b0 set to a resident counting wrapper that forwards
the candidate and result through the stock ROM insertion thunk. Host
completion and controller state are logged in the application task. If the
strict idle receipt is absent, the diagnostic retains its static forwarding
table and leaves the controller enabled.

On C3 v0.4, two runs reported normal NimBLE advertising completion
(BLE_HS_ETIMEOUT, 13) and six calls through the wrapper. After up to ten
samples, the programmer producer/consumer/count were 5/5/0, both timers
read disabled, scheduler roots were empty and no BLE IRQ was observed.
The descriptor controls no longer all matched the pre-host 0x0018 pattern.
Restoration was therefore refused. The next experiment must characterize
retired descriptor control values under stock advertising before changing
that predicate or attempting a scheduler handoff during traffic.

### Stock comparison and verified restoration

With `C3_SAMPLE_SCHED_ADV_STOCK=ON`, stock advertising ended with queue
indices 5/5/0, disabled timers, empty roots, no observed IRQs and descriptor
words 0x281a in slots 0–4 and 0x0018 in slots 5–15. The forwarding run
produced the same 16 words. The diagnostic now accepts that exact
post-advertising profile only for this bounded workload and resamples
it with MIE masked before restoring the pointer. A final capture checks
all 633 stock words and the idle receipt after restoration.

On C3 v0.4 the forwarding run completed with the expected status 13,
six insertion calls, `restored=1` and `stock_idle=1`. This retires the
forwarding wrapper after advertising. It does not qualify other
descriptor values or exercise component-owned insertion.

### Component-owned alarm on the controller timer

Enable `C3_SAMPLE_SCHED_HS_ROUTE=ON` to schedule one no-radio alarm
50 ms ahead in the component alarm model. The experiment redirects only
IP+0x710. It checks the stock callback and setter identities first. The
stock HS interrupt handler disables the expired timer and dispatches the
replacement, which records controller time and a count. The task checks
the disabled timer and restores the stock table under MIE exclusion, then
completes the alarm in the model.

The C3 v0.4 fired exactly once at the requested coarse count (0x913),
retired the component alarm, and passed the stock-table idle check.
The bounded advertising interception and restoration passed afterward in
the same boot. This qualifies one controlled HS alarm with the host
stopped. It leaves active ACL/BIS coexistence and full timer ownership
handoff unverified.

### Controller HUS deadline measurement

Enable `C3_SAMPLE_SCHED_HUS_ROUTE=ON` for two pre-host no-radio
preparation deadlines. The timer setter at modules+0x2dc must match the pinned
thunk. The original IP+0x6a8 must match the ROM start thunk or the linked
archive start handler. The first C3 run refused the ROM-only check because the
live route was the archive handler. The ELF resolves it to
`r_sch_arb_event_start_isr_hack`. The verified retry substitutes a resident
timestamp recorder and exercises the native HUS IRQ and one-shot disable.

C3 v0.4 observed requested fine values 80 and 480 at 87 and 487,
respectively, within their requested coarse ticks. Both readbacks confirmed
the programmed target and subsequent disable. Each callback ran once, at
+7 half-microseconds (3.5 microseconds) measured at the recorder. Full stock
table restoration and the subsequent advertising test passed. These two
samples do not bound jitter or radio preparation time under traffic.

The HUS diagnostic now admits two component arbiter events in sequence. For
each, it validates the calendar's timer plan with a fixed three-coarse-tick
preparation offset, programs the native timer, and uses the IRQ timestamp to
dispatch and retire the same event ID in the application task. On C3 v0.4 both
reported `arbiter_retired=1` and the same +7 HUS timestamp delta. Full table
restoration and the subsequent advertising probe passed. The IRQ itself only
records time and a count. No event was published to the native radio
programmer, and the three-tick diagnostic offset does not qualify a BIS or ACL
reservation.

The advertising wrapper now captures up to eight stock insertion receipts in
fixed storage. It samples the decoded prefix inputs, controller time and
programming delay at entry and checks native publication after the original
call. The application task replays only successful publications that started
with empty arbiter roots. C3 v0.4 matched all six native admissions and
published coarse times, with zero skips or drops. Full stock restoration
and both component HUS events passed in that boot. The replay does not
exercise conflict/displacement or write a radio descriptor.

For the standalone takeover preflight, use a fresh build and SDK configuration
with `-D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.exclusion'`.
This disables software coexistence callback registration and controller modem
sleep for the diagnostic. The application never initializes Wi-Fi. Controller
task and IRQ exclusion still require their own receipts during publication.

### Real installer refusal test

Build with `-DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON` to link the native
installer and entry adapters into this app. Use a fresh build/configuration
or the standalone exclusion profile. In the pre-host window the app builds
the 37-change ROM candidate from live addresses, prepares the installer,
suspends task dispatch and masks BLE IRQ 8. It verifies the live stock image, then deliberately refuses the ROM
hook proof at BEFORE_STORE. The expected receipt is
`prepared=1 startup=1 refused=1 stage=2 untouched=1`. This proves the
native pre-store rejection path. Add `-DC3_SAMPLE_SCHED_ADV_ROUTE=ON`
to test stock advertising after the refusal.

### Live no-radio takeover test

Build with `-DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_NO_RADIO=ON`
(which automatically includes `sdkconfig.defaults.exclusion`). It installs the
replacement route table via `c3_sched_route_handoff_native_install`, transfers
both HS and HUS timers to `C3_TIMER_COMPONENT` (epoch 2), schedules one
no-radio HS alarm through `IP+0x70c` (`coarse + 160`), lets `IP+0x710` fire
once into `live_no_radio_alarm_cb`, verifies empty radio programmer queue, and
retires cleanly back to stock timer ownership (epoch 3) and the exact stock
table. On C3 v0.4 (ELF `d5f1bdfd...`, `.bin` `a4ac9350...`), it passed with
`pass=1 live_wired=1 prepared=1 installed=1 live_ok=1 clock_ok=1 armed=1 cb_calls=1 cb_in_isr=1 cb_arg_ok=1 cb_clock_ok=1 target_hs=0000090c fired_hs=0000090e/568 delta_hs=2 engine_alarms=1 runtime_passes=1 cb_returns=1 starts=0 cancels=0 fault=0 hs_disabled=1 hus_disabled=1 queue=0/0/0 retired=1 can_disable=1 restored_exact=1 owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1440`
and returned cleanly from `app_main()`.

### Live ACL + GATT takeover test

Build with `-DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_ACL=ON`
(which automatically includes `sdkconfig.defaults.exclusion` with `-O2` and
`CONFIG_FREERTOS_ISR_STACKSIZE=3072`). After NimBLE host synchronization, it
assigns a static random address (`BLE_OWN_ADDR_RANDOM`), installs the full
replacement scheduler table, registers `0xFFF0`/`0xFFF1` GATT read/write
handlers, advertises as `C3-Sched-ACL`, handles two connections with read/write
verification and peripheral connection-parameter update, and retires cleanly back
to stock timer ownership and the exact original route table.

On ESP32-C3 v0.4 (ELF `b3c1c527...`, `.bin` `7775a697...`, `0x95560` bytes)
with a macOS CoreBluetooth `bleak` central (`LIVE_ACL_CENTRAL PASS sessions=2 reads=31 writes=30`),
it passed with
`live ACL takeover pass=1 ... connects=2 disconnects=2 gatt_reads=31 gatt_writes=30 param_upd_req=1 param_updates=1 upd_status=0 conn_itvl=9 adv_inserts=32 con_inserts=261 removes=295 pushes=293 starts=293 cancels=0 alarms=0 finish_completed=293 frame_returns=293 slice_completed=18 plan_completed=7 runtime_passes=586 cb_returns=293 fault=0 pre_retire_idle=1 hs_disabled=1 hus_disabled=1 queue=5/5/0 retired=1 can_disable=1 restored_exact=1 owners=1:3/1:3 post_idle=1 step=9/9 rel=1/1 stack_hwm=1384`
and returned cleanly from `app_main()`. BIG/BIS/ISO streams are not enabled in this mode.

### Live LE Audio control producers test (Milestone 1b)

Build with `-DC3_SAMPLE_SCHED_INSTALLER_PREFLIGHT=ON -DC3_SAMPLE_SCHED_LIVE_LE_AUDIO_CTRL=ON`
and a clean `-DSDKCONFIG` path (which automatically includes `sdkconfig.defaults.exclusion`
and `sdkconfig.defaults.le_audio_ctrl` with `CONFIG_BT_NIMBLE_EXT_ADV=y`,
`CONFIG_BT_NIMBLE_EXT_SCAN=y`, and `CONFIG_BT_NIMBLE_ENABLE_PERIODIC_SYNC=y`).
It installs `C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL`, runs connectable non-legacy
Extended Advertising (`C3-Sched-LEAudio`, exercising both primary `lld_adv_env[i]`
and secondary `lld_adv_env[i] + 52` aux nodes) plus passive Extended Scanning
(`lld_scan_env->params[0..1]`), opportunistically creates Periodic Advertising
Sync (`lld_sync_env[i]`) if a periodic advertiser is seen (and accepts ACL
connections if a central connects), waits for controller queues and all LLD
environments to drain cleanly, and retires back to stock ownership.

Host tests (`tools/check_receiver_host.py`), clean C3 build (`ELF 2600f29f...`),
direct-call audit, and RT IRAM closure audit (`156` ELF functions / `48,860` B,
`0` flash leaks) PASS; physical ESP32-C3 v0.4 live execution is pending hardware
flash.

# ACL callback target probe

To capture the live IP+0x860 target during a normal ACL connection (separate
from ROM `r_lld_con_frm_cbk`, whose `lw t1,860(a5)` is decimal `+860` =
`IP+0x35c` `r_lld_con_frm_isr` rather than `IP+0x860`), configure
this example with `-D C3_SAMPLE_ACL_HOOK_TRACE=ON`. This option starts a
connectable NimBLE peripheral and the fixed-ring ACL trace task. It only reads
the current hook word before forwarding ROM frame callbacks; records are
printed from a task. It does not publish scheduler routes or alter callback
arguments. Connect from a central and keep the link active long enough to see
the once-per-second trace summary. Record the frame callback `arg2` status and
`hook=` target values for statuses 0 and 1, then compare against the startup
`hook=` table value.

Build into a clean output directory so retained experiment flags do not leak
into this probe:

```sh
idf.py -B build-acl-hook -D C3_SAMPLE_ACL_HOOK_TRACE=ON build
```

Do not combine this option with a scheduler route experiment. It is a
read-only ABI qualification image, not an installer or scheduler takeover.
