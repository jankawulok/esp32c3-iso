# One BIS receive opportunity during ACL

Status: **CONFIRMED — bounded BIS packet reception during live ACL**.
The adjusted run also restored the constructor fields and released its lease. This is a default-off experiment,
not a new public ISO capability. A later [bounded audio test](acl_bis_audio.md)
played mono audio alongside ACL; normal receiver integration remains unfinished.

## Experiment

`C3_CIS_RE_ACL_BIS_SINGLE_PROBE` uses the pinned controller and recovered raw
arbiter/programmer boundaries. It acquires a BIGInfo/anchor before accepting
ACL, releases periodic acquisition and resets the stock controller while no ACL
exists, then advertises. A central must connect within 15 seconds of the saved
anchor. No controller reset is performed with ACL connected.

The component takes the constructor-only allocation lease, selects activity2
with map2, and projects the qualified source0 constructor fields into its saved
90-byte backing record. It preserves identity and opaque fields. A fresh ACL
timing snapshot selects one BIS subevent outside the observed ACL reservation,
with 1.25 ms guards on both sides. The requested receive start is 250 us early;
the arbiter reservation is 1.5 ms and the end-request deadline is 1 ms after
that receive start. These are experiment parameters, not demonstrated limits.

Only this diagnostic can claim the constructor lease for a single publication.
Ordinary radio admission continues to refuse constructor-only leases. One
preallocated arbiter/programmer object and a fixed 200-byte packet copy are used.
Callbacks perform no allocation or logging. GPTimer setup occurs in the task.

The deadline requests end only when both arbiter ownership and native queue-head
callback/token match. An alarm after EOF is harmless. Matching RX descriptors
alone may be copied/freed; the native activity checker excludes foreign ACL
records. EOF removes the owned arbiter object. The enclosing native end wrapper
then checks queue retirement, producer/count changes and the cleared end bit.
Only a matching retirement receipt permits restoring backing and releasing the
allocation lease. Ambiguous ownership or retirement retains state for analysis;
there is no forced reuse. The bounded sequence rearms only after retirement,
checked timer teardown, restoration and lease release. It stops on any failed
receipt or packet miss.

## Evidence and limits

- **CONFIRMED (static):** the ROM end path invokes the frame callback before
  clearing queue validity/count (`40030b46..40030b84` in the pinned ECO3 ROM).
  This supports checking the current queue head inside the callback.
- **CONFIRMED (host):** guard tests reject wrong-task claims, duplicate claims,
  unretired releases and aborts while the single job is claimed. Both backing
  maps are exercised. These model ownership only, not native scheduling.
- **CONFIRMED (build):** the diagnostic target builds for ESP32-C3. The integrated
  receiver host gate passes; it does not execute MMIO or RF.
- **CONFIRMED (bounded hardware):** two runs copied one 100-byte packet each,
  with native RX status low error bits clear, while ACL stayed connected.
  Deadline/EOF/queue retirement passed in both runs. Mac completed 432 and 410
  GATT reads of 255 bytes over 45 seconds, respectively, still connected at end.
- **CONFIRMED (observation):** the packet-bearing diagnostic changed opaque
  backing halfword+86 from0000 to0100. Initial full-record verification retained
  the allocation lease. A second run identified this as the sole extra change.
  Its meaning is **UNKNOWN**. The revised policy accepts only this observed
  transition after a good packet and confirmed retirement, preserves its value
  without writing it, and verifies restoration of our constructor fields.
  This follows the existing sparse player's preservation of opaque+86; it does
  not assert that the field is disposable or safe to clear.
- **UNKNOWN:** sustained/dual-BIS coexistence and general saved-anchor drift
  tolerance. A later bounded mono audio result is documented separately above.

Do not interpret a successful queue retirement without a copied packet as BIS
reception. Record `published`, `EOF`, `retired`, `fault`, `packets`, `good`,
`copied`, deadline calls/writes, backing restoration and continuing GATT reads.

## Hardware procedure

Flash the isolated `examples/bis_player/build-acl` image after connecting C3.
Keep the nRF broadcaster running. Connect the Mac central when advertising
starts and read GATT during/after the single opportunity. Stop and analyze any
assert, reset, unexpected disconnect or unconfirmed retirement. The normal
player build/configuration remains separate and has not been flashed over.

## Clean single-event result

Image SHA256 `1db5b3fae87d7d14a037be16a13846caf403fa9a4dd23b0a3d128921844f0f1f`.
IDF/controller pins are unchanged from README (IDF `fff9895c82d744c7237be8847347bdd1b07c6643`,
controller compile `51d9dfd`); ESP32-C3rev0.4. nRF two-BIS48kHz/100-byte source,
three1198us-spaced opportunities, Mac central with255-byte GATT reads.

At saved-anchor age1078106us, selected first subevent/channel30. Receipt:
`insert=0 published=1 EOF=1 retired=1 fault=0 packets=1 good=1 copied=100 deadline=1/1`.
Opaque86 preserved0000->0100; `backing_restored=1 lease_released=1`;
`result=1 handle=1 still_connected=1`. The Mac completed416GATT reads over
45seconds and remained connected through the final read. Earlier packet-bearing run selected
third subevent/channel23; another selected first/channel18. No assertion,
watchdog or unexpected reset observed in the bounded experiments.

One earlier attempt at a much older cached anchor missed the packet but still
retired/restored cleanly and completed424GATT reads. The cause of that miss is
**UNKNOWN**; cached-clock drift is a hypothesis, not a confirmed diagnosis.
An advertising-complete callback also attempted reconfiguration during connection
and returned NimBLE6 on that attempt; it did not disconnect the resulting ACL.
These startup limitations must be addressed before continuous integration.

Next implementation boundary: repeat a bounded sequence with fresh per-event
ownership and no stale-anchor accumulation, then combine the packet path with
SDU delivery/clock tracking. The current experiment receives one opportunity
only and intentionally does not decode or play it.

## Bounded sequence extension

The same fixed arbiter/programmer and packet storage can now be reused after a
clean release. Publication/EOF/retirement flags, counts and images are reset
only on the next successful lease acquisition. The timer is disarmed, stopped,
disabled and deleted with checked return values before allowing rearm. Timer
allocation occurs in the diagnostic task between opportunities; this is not the
allocation-free continuous packet path planned for production. No callback or
ISR allocates or logs.

Host ownership tests additionally reacquire the constructor lease and verify
that an earlier modeled receipt cannot release the next claimed event after
its receipt was reset. Actual hardware validation uses16 attempts separated by
at least20ms task delay plus placement/logging overhead. This intentionally
skips many10ms ISO events and is not continuous SDU/audio reception.

Diagnostic SHA256 `698a3ec1d22faed5f901bbf30a3413dc39faeaacb86d4822f2a2a4e94b7fa19a`:
16/16 attempts copied100bytes with clear native error bits. All16 had
`insert=0 published=1 EOF=1 retired=1 fault=0`, deadline1/1, backing restored and
lease released. All selected first subevent; observed channels were
0,3,6,11,18,20,22,23,26,30,33. Opaque86 transitioned0000->0100 on the first RX
and remained0100 thereafter, preserved without writes. Mac completed423GATT reads of255bytes over45seconds and stayed connected.
IDF/controller pins and chiprev0.4 unchanged. No observed assert, watchdog or
unexpected reset. This is bounded repeated RF evidence, not a guarantee of
all-event coexistence or sustained playback.
