# How the Stock-Arbiter BIS Overlay Works

> [!NOTE]
> **Looking for the new Nov 2026 replacement global scheduler (`c3_sched_*`)?**
> See [**Replacement Global Scheduler (`c3_sched_*`)**](scheduler.md) (with vector architecture, 9-step `r_ip_funcs_p` atomic takeover, and live ESP32-C3 v0.4 ACL+GATT silicon results).
>
> This page explains the **Qualified BIS Overlay** (`Mode A`, default in `examples/auracast_speaker`, `examples/iso_receiver`, and `examples/bis_player`), which keeps the stock ROM arbiter intact while scheduling BIS receive opportunities.

## Simple explanation

There is one Bluetooth radio. Think of its schedule as an appointment book:
ACL control traffic and BIS audio cannot use that radio at the same time.

Our code plans BIS appointments and submits them to the existing controller.
The stock arbiter still decides whether to accept them, the stock programmer
queues radio instructions, and the baseband hardware executes their precise
start times. We have not replaced the entire stock scheduler.

“Custom scheduler” currently means our ISO planning, admission policy and BIS
activity lifecycle. It does not mean a new global controller or RF stack.

## Who does what?

| Responsibility | Implementation |
| --- | --- |
| Normal ACL connection scheduling | Stock controller |
| Calculate BIS anchors, channels and selected receive opportunities | Our component |
| Check whether an opportunity fits before the next known ACL anchor | Our component |
| Final arbitration of inserted activities | Stock native arbiter |
| Prepare and queue radio programming | Our callbacks using the stock programmer |
| Execute precise radio timing | Baseband hardware using controller time |
| Drain BIS descriptors, stop owned RX, confirm retirement and recycle storage | Our component plus native completion processing |
| Wake the controller when another custom opportunity is ready | Our handoff using a recovered native task-post operation |
| Pair left/right packets, decode LC3 and feed I2S | Example task pipeline |

A software plan, a native arbiter node and a programmer descriptor are different
objects. Passing our software checks is not proof that a radio event ran.
Completion and safe storage reuse require native retirement evidence.

## The experimental loop

1. Discover the broadcast and cache its BIGInfo before the ACL connection.
2. Establish ACL and reserve fixed component activity storage.
3. The owner task prepares a receive and publishes readiness, then wakes the
   native controller task.
4. Our wrapper calls the original `r_rwip_schedule` first, exactly once. After
   that native pass, our controller-task poll reads fresh ACL timing.
5. Our model chooses a selected BIS opportunity before the next concrete ACL
   anchor, checks setup time and storage, and submits a native arbiter node.
6. Its start callback programs the channel, access address, CRC and timing
   through the native programmer. Hardware performs reception.
7. A valid packet can request early end. Otherwise a 1100 microsecond deadline
   requests end. A stop request alone never proves that the event has finished.
8. Native completion retires the queue. Our checks require the exact queue pop
   and absent native references before notifying the owner and reusing storage.
9. The owner forwards the packet into fixed task-side audio storage and prepares
   the next opportunity. Stereo pairing uses the payload counter, not arrival order.

FreeRTOS prepares work and passes notifications; it does not time individual
radio packets by task delays. Clock tracking adjusts our anchor estimate, not
an RF PLL setting.

## When is it used?

| Mode | Behavior |
| --- | --- |
| Normal BLE | Stock controller scheduling |
| Normal component ISO/BAP receiver | Component BIS jobs on native scheduler primitives; currently requires ACL idle and radio handoff |
| `C3_CIS_RE_ACL_CONTROLLER_STREAM=ON` | Separate default-off, known-profile two-BIS plus ACL experiment; 20 seconds, one session per boot |

The experimental stream feeds a separate task-side audio connector. It does not
yet feed the normal official ISO callbacks. Its success does not remove the
normal backend's ACL-idle restriction. It selects opportunities one at a time;
it does not yet schedule and recover all three copies on this lane.

## What was the wake problem?

The owner prepared another reception after the controller had returned to its
normal semaphore wait. Initially it did not notify that task, so progression
often waited until another native event, such as ACL, woke it.

The recovered event-zero task-post operation wakes the existing controller
semaphore without allocating or queuing a payload. Native scheduling still runs.
This was a software notification problem; radio sleep or PLL behavior has not
been demonstrated as its cause. See the [wake ABI evidence](reverse_engineering/controller_stream_wake.md).

## What works, and what still drops?

CONFIRMED: a bounded 20-second test rendered 2001 stereo frames while ACL stayed
connected. It delivered 1932/1931 valid channel frames and concealed 69/70
(about 3.5 percent). Decoder and PCM output-drop errors were zero and cleanup
passed. Remote GATT reads succeeded during the overlapping ACL session.
These are controlled-profile results, not unrestricted coexistence qualification.

The concealment count includes opportunities we did not schedule and shutdown
tail frames; it is not a measured RF packet-loss percentage. The current policy
protects ACL and can leave audio gaps around it. Full repeated-copy recovery,
live source updates, unlimited sessions and normal ISO delivery integration
remain unfinished. The 40 ms local audio startup buffer is not a negotiated BAP
presentation guarantee.

### Audible dropout observation, 2026-10-22

CONFIRMED user observation: dropouts were heard approximately every 0.3 seconds.
The tested configuration requested and negotiated a 300 ms ACL interval.
LIKELY: audio omissions around protected ACL appointments contribute to that
cadence. UNKNOWN: exact alignment of each audible dropout with an ACL event;
no timestamped correlation capture has established this yet. Do not attribute
it to LC3 cost, DMA starvation or radio power management without measurements.

Next targeted check: correlate per-channel missing payload counters and actual
ACL anchors in one run. If omissions align, prioritize recovery from another
BIS copy outside the protected interval. Changing the ACL interval can provide
an additional cadence comparison, but also changes airtime and control latency.

## Code and evidence map

- [Software model](../components/c3_cis_re/c3_iso_scheduler.c)
- [Native poll wrapper](../components/c3_cis_re/c3_controller_poll_probe.c)
- [Controller admission and wake](../components/c3_cis_re/c3_acl_controller_preflight.c)
- [ACL protection policy](../components/c3_cis_re/c3_acl_protection.c)
- [Native node lifecycle](../components/c3_cis_re/c3_acl_controller_noop.c)
- [Receive programming and completion](../components/c3_cis_re/c3_acl_controller_rx.c)
- [Experimental audio connector](../examples/bis_player/main/controller_stream_audio.c)
- [Integration switches and limits](integration.md#experimental-controller-paced-stereo-loop)
- [Test records](validation.md) and [current status](status.md)

This document describes the implementation at commit `353acd3`; this update
adds explanation and the listening observation, with no new radio test.

### Follow-up recovery experiment

A default-off earliest-copy policy has been added and host-tested. Failed
attempts remain eligible for later copies; successful delivery suppresses them.
The first hardware run did not improve quality (3.85% worst-channel PLC and
three PCM output drops). See [validation](validation.md) and
[the experimental switch](integration.md#experimental-stream-recovery-and-admission-trace).
The dropout hypothesis remains unconfirmed; tighter reservations are not yet
qualified by this change.

The subsequent bounded trace matched16 captured BIS1 missing payload counters
to admission refusals spaced30 audio frames apart, with ACL anchors about300ms
apart. Thus periodic admission holes are confirmed for those captured frames.
Other losses remain, and the experimental recovery trial failed playback quality
gates. Preparing a fallback in advance is the next step; this has not yet been
implemented or qualified. See validation for counts and configuration differences.

### Prequeued fallback proof

The bounded follow-up now queues a third-copy appointment before opening the
first window. With ACL connected, deliberately discarding the first payload
then receiving the third worked for BIS1 and BIS2. A separate valid-first test
kept the first packet and retired the tail without opening RX. Native timing
executes the prepared appointments; there is no task scheduling round trip
between copies. This is one pair per boot, not continuous stereo recovery or a
fix for every ACL admission gap. See the [implementation and limits](reverse_engineering/prequeued_fallback.md).
