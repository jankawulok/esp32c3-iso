# Encrypted BIS receive implementation

Status: crypto foundation implemented and host-tested; encrypted playback is
NOT enabled. Official big_sync still rejects encrypted requests; legacy
BIGInfo decoding still rejects the encrypted form. No firmware was flashed.

## Confirmed evidence

Bluetooth Core6.1 Vol6PartE1.1.2 and2.1–2.2:
https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-61/out/en/low-energy-controller/low-energy-link-layer-security.html
Bundled NimBLE controller ble_ll_iso_big.c calculate_gsk, calculate_iv and
BIGInfo packing, plus controller/test/src/ble_ll_crypto_test.c published vector,
confirm key octet order and extension offsets. GIV is wire octets33..40, GSKD
41..56 in57byte BIGInfo. Code and GSKD reverse from HCI/wire order for CMAC.
GSK output uses AES key byte order. Nonce uses39bit payload counter, direction1,
and GIV XOR AA in low32bits. CSSN/CSTF are excluded from authenticated header.

## Code and checks

`c3_bis_crypto.c` uses this SDK's TinyCrypt AES/CMAC/CCM with fixed contexts.
No own AES implementation, new controller ABI, hardware crypto register access,
allocation or logging. Target presently selects TinyCrypt; reuse elsewhere
requires that backend and its real headers. Input/output byte orders are explicit.

- Published NimBLE GSK vector passes.
- Independent Python cryptography AESCCM fixture decrypts all200 plaintext bytes.
- Bad code, counter, AAD or MIC rejects; output/length stay unchanged. Private
  unauthenticated plaintext is wiped. CSSN/CSTF changes and same-counter repetition
  authenticate correctly.
-39bit counter expansion previews forward low16 deltas, handles duplicate and
  wrap; stale/half-wrap ambiguous values reject without output change. Caller
  must supply exact trusted reference and commit only authenticated progress.
- Separate transactional BIGInfo security parser supports33/57byte forms.
- Raw ring reserves204byte storage. Normal copy limit stays200; optional
  preparation permits204 only with verified native pool capacity. This does
  not prove MIC bytes exist in a descriptor and is not called by live startup.

## Remaining integration and hardware gate

1. Publish encrypted BIGInfo/security metadata safely with transport candidate.
2. Copy Broadcast_Code through owner/foreign BIG request paths and wipe on cleanup.
3. Derive exact initial39bit counter from snapshot/advanced plan and maintain
   its reference through scheduled skips/repetitions; current live records expose
   only low16 counter.
4. Preserve ciphertext+MIC and verify descriptor behavior using encrypted known
   packet fixture; no undocumented status bits inferred.
5. Include MIC airtime in guards/windows and qualify stop/rearm timing.
6. Decrypt audio and BIG control in normal task before header/control/SDU admission;
   never acknowledge control CSSN or decode audio from unauthenticated bytes.
7. Report MIC failures and wrong code; then enable official encrypted BIG sync.

No Samsung encrypted reception, C3 decryption timing or encrypted RF capture
qualification claimed.


2026-10-13: receive plan now preserves exact39bit payload_count through anchor
advancement and skips. Low16 channel event counter derives from it. Nine host
suites pass. Radio jobs/packet records do not yet carry the full reference.


2026-10-13: full counter/valid flag now flows from exact plan through scheduled
job and captured packet record. Event skips advance the full reference. Task
decryption access is still pending; ordinary callback signature remains intact.
Ten host suites and both builds pass; added controller-callback metadata work
has not been timed on hardware. Encrypted API admission remains disabled.
