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
