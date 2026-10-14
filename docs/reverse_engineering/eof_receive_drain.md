# EOF receive drain and continuing8000 diagnosis — 2026-10-02

## Confirmed omission and implemented correction

c3_radio_jobs_frame returns poll_rx for RX2 and EOF0/1, transitioning EOF to
FINISHING. c3_radio_jobs_rx_claim accepts QUEUED and FINISHING. The callback
adapter previously ignored poll_rx for EOF and called complete_owned directly.
Added bounded native check/free drain before release and separate task counters
EOFpolls/EOFdescriptors. Static ownership tests now exercise a new descriptor
claim in FINISHING and prove release is blocked until native cursor retirement.
Host ASan/UBSan/warnings-as-errors and target build PASS.

Further correction: c3_dtm_probe requests end after a copied payload. During
EOF drain the radio has already reported end, while globalenv42 can still be1.
New packet_end_allowed guard only permits this from a matching QUEUED callback;
FINISHING drains copy/free without writing another end request. This preserves
native queue retirement and does not synthesize EOF or cancellation.

## Failed first EOF-drain test

Image2b6a3fab589d30a218a1bd23c1e66df57b951b6adb523f7612673f4efad6b799,
anchor-relative1000us, backing2/singlethird, build/flashPASS. Live run FAIL8000
stockassert/watchdog. Sender stopped automatically on firstassert. Retained:
event9/deadline,request5700,426 vsanchor5697,287 =>2014HUS=1007usafteranchor;
error_before0,modebefore0010070f/failing0410070f,objectstate1,queueoutstanding1.
Evidence20261002_eof_drain_{setup,live_c3}.log. No successful EOFdrain count was
captured, so recovery benefit is UNKNOWN. Do not attribute failure to new drain
without a controlled comparison; sameerror predates it.

DISPROVEN: request only74usafteranchor is necessary for8000. It also occurs
at1007us. UNKNOWN rootcause; anchor-deadline arithmetic remains a timing fix,
not an8000fix. No paired RF qualification follows from earlier bounded passes.

Failures repeatedly at event9 also coincide with the first event after the
first8callback-time observation quota. LIKELY instrumentation-sensitive timing
is worth checking, but correlation alone does not establish a cause. Added
latestcallbacktime sampling everyevent (8bytes DRAM); first8log slots unchanged.
This preserves observation overhead across the boundary and gives event9 a
validcallbacktimestamp. It performs no controller-state modification. A passing
run could hide a timing issue; it would not prove correctness by itself.

## Current qualification boundary

Combined EOFguard/continuousobserver image
6d5bf9083f9f3a656416def84cb89d33d4a450bba3d1799e0d1cc09967dbf856
built; initial flash attempts failed with no serialdata under default-reset and
usb-reset. Four-second passive capture received0bytes. User physicallyreset the
C3; retry pending. No source left running. Keep this as an installation blocker,
not firmware-test evidence. Earlier f0eeda observer-only image build is not
considered installed without a successful flashreceipt.

## Guarded EOF drain / continuous observation live checkpoint

User physicallyreset C3; subsequent default-resetflash PASS, data hash verified.
Current installed image6d5bf9083f9f3a656416def84cb89d33d4a450bba3d1799e0d1cc09967dbf856.
Guard/query,drain and framecallback verified IRAM. Bounded20s single-third run
completed without observed assert/reset/retainederror.2000EOFpolls recovered0
additionaldescriptors; all1509nativecheck/free retirements confirmed;2000event
releases and token-matched nativequeue retirements;0rejected/bad/unconfirmed/
skip/deadlinearmerrors. Four reconstructed shadow comparisons pass.
1337LC3decoded,0codecerrors/ringdrops/badpayloads;663eventswithoutdata,
659decoder missing/concealed,0resync. All1337timingsamples accepted;
maxdecode13262us,20readylatencies>10ms. EOFdrain support is now exercised,
but no missed-RX payload recovery was demonstrated.

Continuousclockobservation and redundant-packet-end guard were tested together.
This passing run does not isolate either change as a cause/solution for8000.
Instrumentation-sensitive timing remains a hypothesis; startupfault/rootcause
remains UNKNOWN. Endrequest->EOF maximum2300HUS=1150us still does not provide a
first/third bound at1628usspacing with1000usanchorbudget. PairedRF staysdisabled.

Evidence20261002_eof_guard_{setup,live_c3}.log. New reusable
tools/capture_bis_fault.py stops the experiment's boundedtimeout PID onfirst
assert, checks proc commandline beforekill, continues to reset-surviving record,
and stops source/ closesserial onexit. It is hostdiagnostic code, notcontroller
code. Source is stopped; no normalfirmware restore performed. Next correlate
actual packetready/EOF ordering and isolate timing effects before dedicated
single-event owner/grouped publication. No reliableplayback claim.
