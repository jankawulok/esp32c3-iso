# Deadline ownership gate

2026-10-02; IDFfff9895c82d744c7237be8847347bdd1b07c6643,
controller51d9dfd, C3rev0.4. SHA256:
e9e97840c456f876870fb998570670507dd5e35e85a8f09ec12b2a5fe11f03dd.

CONFIRMED: old GPTimer path verified event label/global DTMstate but did not
verify native queue token and active arbiter object before global bit26request.
Component IRAM read-only predicate now requires:
- current token/nonzero event and object == live global fixture;
- sch_arb_env+8 active object == owned object;
- matching job token, QUEUED state, native_pending, metadata event;
- native consumer<16, entry byte12valid, callback == our frame callback,
  entry context == current token.

Failed predicate increments deadline_unowned and does not issue end request.
No hardware bits acknowledged, no queue release synthesized, no controller
layout guessed: raw offsets from existing scheduler evidence. This does not
prove baseband actual packet activity, nor cover terminal native TestEnd path.

Build/hash-verified flash PASS; predicate IRAM4038b314, timer4038aa5c.
Live20s singlethird2M:1240LC3 decoded/0codec errors/ring drops/duplicates;
2001native/job retirements,0unconfirmed/bad; deadline_unowned0;
cancellation calls0/bad0; no observed assert/reset. Acquisition/radio loss remains
(event_gaps750), so no playback-quality claim. Invalid-ownership branch was not
exercised in this run; no evidence that stale deadline caused earlier8000fault.

Evidence: evidence/20261002_deadline_owner_setup.log,
deadline_owner_live.log, deadline_owner_linked.dis (same date prefix).
Source stopped; serial closed; diagnostic firmware installed.

H4 crosscheck: h4_iso_preparation.md uses distinct subevent records and per-event
ledger, plus conditional descriptor copies when hardware references match.
This supports explicit ownership design, not H4register transplantation or a
claim about C3error8000meaning. Existing C3hardware error handler recognizes only
20000/400001 as recoverable cases;8000remains unknown and must not be suppressed.

Next: controlled old/new diagnostic-cadence comparison with retained owner
snapshot; keep phase/RF limits explicit. Terminal cleanup replacement and paired
RF remain gated on understanding intermittent baseband failure.
