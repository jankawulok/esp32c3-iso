## Long-term accumulation policy and 30s reception — 2026-10-02

CONFIRMED (software): cumulative timing correction now uses unsigned modulo32
arithmetic. Capture residual/snapshot separation remain bounded to800HUS and
both task and insertion slews to2HUS/event. Removed the +/-800HUS cumulative
limit; no large corrective jumps. Packet/job correction fields and published
atomic changed together to uint32_t; these are component records, not native
ABIs. Tests passed ASan/UBSan across70000 events,16-bit event-counter wrap,
positive/negative accumulator wrap,stale/duplicate/outlier snapshots.

CONFIRMED (live): image2123aa5b0d65e5458f7f0cca5271523aa91f12f98185d82d7fc6b35ff7fe33b2;
IDF fff9895c82d744c7237be8847347bdd1b07c6643,controller51d9dfd,chipv0.4.
30s reception,miss-firstOFF,1000us paired windows:3001groups/6002 matched
retirements,bad0,blocked0,owned0,clean shutdown/advertising,no observed assert
or reset. Decoded2764/errors0,missing237/concealed237,duplicates1010,resync0,
ringdrops0. Missing237/(2764+237)=7.90% after first/third selection,not
per-copy loss. Tracker accepted2763/rejected1010,baseline54HUS,correction1215HUS
(607.5us,exceeds old bound),residual54..56HUS. Readymax7470us,over10ms0;
queue mean1021us/max5573us,timing3773samples/bad1. Source stopped,serialclosed.
Evidence:notes/evidence/20261002_clock_long_{setup,live}.log.

LIKELY: successful correction beyond old bound supports sustained clock
following. UNKNOWN: hours-long operation,reacquisition after extended loss,
absolute RF timestamp bias. Losses remain. Next experiment:1200us per-copy
window/2400HUS occupancy,still within3256HUS first-third spacing and8000HUS
reservation; add bounded task-side missing-burst histogram. No RF/MMIO changes.

## Live clock tracking integrated — 2026-10-02

CONFIRMED: task-owned tracker consumes valid descriptor phase once per BIG
counter. Component job metadata and copied RX records preserve applied
correction alongside the anchor; first/third share the same snapshot. Future
anchors consume the published desired correction with a second 2-HUS slew
bound, normalized fine/coarse wrap. No native ABI changes, new MMIO bits,
callback allocation or callback logging. OFF by default; build helper passes
explicit C3_BIS_CLOCK_TRACK. Acquisition resets tracker/correction state.

Target build and ASan/UBSan policy tests passed. Flashed image SHA256
`cf4a430cb339325c3d6dc4fd947d3429c260a766cfeb376f2d22d98caaf489fc`.
IDF fff9895c82d744c7237be8847347bdd1b07c6643, controller51d9dfd, chip v0.4.
Ordinary10s run (deliberate first-channel miss disabled):1003 groups,
2006 matched native retirements,group bad0/blocked0/owned0,EOF/retired masks3.
Static constructor/cleanup completed1 each,bad0,ownerreleased1. No observed
assert, watchdog or reset; normal advertising resumed. Source stopped and
serial closed. LC3decoded904/errors0,missing99/concealed99,duplicates327,
resync0;selected first891/third13. Raw delivered1231,badpayload0,ringdrops0.
Tracker accepted903/rejected326 (includes duplicates), baseline51 HUS,
correction407 HUS; accepted phase min/max51/53 HUS. Timing1229samples,
bad2,readymax20239us,over10ms1. Evidence:20261002_clock_setup.log,
20261002_clock_live.log,20261002_clock_rx_object.dis under notes/evidence.

LIKELY: observed tight residual while anchors move supports correct feedback
sign and source-clock following. It does not prove loss-rate improvement or
absolute RF phase accuracy. UNKNOWN: cross-copy bias/long-term stability.
The current +/-800 HUS (400us) cumulative bound is deliberately finite; it
will eventually reject further drift, so continuous playback is NOT complete.
Next experiment: extend safe cumulative accounting/holdover bounds before a
longer bounded run; investigate task-ready deadline outlier independently of
RF losses. Preserve source-off/fault-stop and matched-retirement checks.

## Historical policy-only stage (superseded by integration above)

# BIS clock tracking — 2026-10-02

## Evidence and implementation

- CONFIRMED (source): `c3_rx_param_start` restores 800 HUS (400 us) from
  the early acquisition anchor when recording the BIG reference. Packet phase
  arithmetic subtracts the selected subevent offset from the normalized native
  descriptor timestamp. Existing ROM normalization evidence remains in the
  timestamp notes; absolute RF phase bias is not newly qualified here.
- CONFIRMED (software tests): added task-owned `c3_bis_clock` policy. It preserves
  the first accepted phase as baseline, rejects repeated/stale BIG counters
  modulo 16 bits, rejects invalid/out-of-window observations, and limits changes
  to 2 HUS (1 us) per accepted event and +/-800 HUS cumulative correction.
  Missing events hold the last correction; they do not permit larger jumps.
- CONFIRMED (arithmetic): positive observed-minus-reference drift requests a
  later future anchor. Error plus the correction applied to the recorded anchor
  reconstructs phase relative to the original schedule. This is component math,
  not a recovered controller ABI or an experimentally proven control-loop sign.
- UNKNOWN: suitable live gains, cross-subevent timestamp bias, achievable loss
  improvement, and stability over long playback. Bounds are experimental policy.

## Integration boundary

The helper is compiled but not called by the receiver. It does not modify any
controller state and does not yet provide live clock tracking. Before enabling:

1. Add the cumulative correction to component job metadata and the copied RX
   record alongside the existing anchor and BIG counter. Preserve that snapshot
   through task draining; never substitute a newer global correction.
2. Feed one accepted timestamp per BIG counter to the task-owned policy.
3. Publish the cumulative desired correction atomically. Apply only its delta
   when advancing the next component anchor; normalize fine time and coarse
   wrap. Keep both paired subevents on the same corrected reference.
4. Reset policy and published/applied correction at a fresh BIG acquisition.
   Keep all timer/baseband programming on the existing evidenced path.
5. Run with deliberate first-channel misses disabled, inspect correction/phase,
   ownership and clean shutdown, then extend bounded duration. Compare drift
   and losses without claiming a causal improvement from unrelated short runs.

No flashing or RF test was performed for the policy-only change. Existing
installed image retains the prior bounded first-channel-loss diagnostic.

Target IDF build passed (miss-first diagnostic disabled). Unflashed image SHA256:
`5d5af39d69045b912b19544ab5f5915159672c0e49eb09560e25149926867159`. Policy is unused and may be removed by linker garbage collection.
