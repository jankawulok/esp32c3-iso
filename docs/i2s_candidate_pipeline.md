# Candidate presentation/EOF pipeline —2026-10-29

Optional `C3_CIS_RE_I2S_WRITE_TRACE=ON` now joins write-observer candidates to
a task-side clock-mapping pipeline. Default remains OFF. No live clock actuation,
no flashing, no measured speaker synchronization claim.

## Implemented flow

1. Copy-begin records preserve an owned snapshot of the PCM frame tag: source
   frame sample index, estimated controller presentation HUS, generation and PLC.
   EOF records retain the local32bit timestamp captured by the existing ISR.
   The ISR only enqueues a bounded record; it does not fit clocks or run a servo.
2. The output task replays copy/EOF records. A fully committed candidate invokes
   a borrowed task callback with frame tag, actual block sample position/count,
   generation and local EOF time. Fragments spanning frame boundaries accumulate
   PLC status; the first fragment supplies the presentation reference.
3. Once per second in this opt-in output task, bracket the evidence-backed
   `c3_bt_probe_time_read` with ESP timer reads. Reject invalid coarse/fine data
   and wide/implausible observations through the tested clock-map model.
4. Compute the candidate block's intended END from its frame reference plus
   the sample offset/rate, modulo controller wrap. Extend the local32bit EOF
   timestamp against current64bit ESP time only when its age is<=1second.
5. Project the controller target into local time with map uncertainty. Report
   candidate error bounds, accepted/rejected maps, fitted clock-domain slope,
   candidate/rejection counts and shadow command/update counters.

A candidate error is NOT calibrated output phase: FIFO/serializer/DAC latency,
GDMA prefetch/read-start safety and ISR observation delay remain unqualified.
The local clock-map slope is not automatically the sender-to-DAC oscillator
error. `phase_valid=0`, `actuator=OFF` and a false read-start qualification gate
prevent these candidates entering rate correction. Shadow-controller integration
accepts no real correction samples yet; zero shadow updates are expected.
No call to tune/reconfigure I2S clocks has been added.

## Tests

- Production observer host tests under ASan/UBSan now verify task callback
  metadata, source presentation reference, generation, sample count, block position
  and EOF timestamp, in addition to prior event-order/fault cases.
- Pure candidate-error tests: ready/invalid maps, stale generation, delayed EOF,
  local32bit timestamp wrap versus64bit time, expected phase sign and unchanged
  outputs on rejection. Existing synthetic drift tests remain in the host gate.
- Instrumented target build PASS without compiler warnings; observer-OFF normal
  regression and full receiver host gate also PASS. OFF source manifest verified.
- Host tests do not simulate GDMA prefetch, actual ISR latency, paired clock-read
  load, RTOS races, DAC delay or RF behavior. Hardware gate is still required.

## Next evidence needed

Run the opt-in observer on C3 and capture candidate coverage, observer faults,
map bracket rejection and candidate-error distribution. Establish conservative
copy-before-read-start lead and DAC/FIFO observation offset. Only then expose a
qualified phase sample to the shadow servo, validate its recommendations, and
consider a separately qualified C3 rate actuator. Never enable feedback merely
because the numeric candidate errors look smooth.
