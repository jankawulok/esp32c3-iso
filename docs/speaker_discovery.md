# Speaker discovery and broadcast selection

## Current behavior

The receiver scans extended announcements and synchronizes to the first
compatible broadcast (or an explicitly configured broadcast ID). The component
BAP frontend owns that selection/acquisition. A broadcast source does not need
to connect to or discover the speaker for autonomous BIS reception.

The example can resume ordinary connectable advertising after confirmed clean
receiver teardown. This does not advertise a complete LE Audio Broadcast Sink
or provide Broadcast Assistant control. It is not a claim that the speaker will
appear in a phone's audio-output or Auracast receiver UI.

## Phone-controlled discovery still to implement

A discoverable, controllable Broadcast Sink needs an application/profile layer:
BASS Scan Delegator GATT services and receive-state reporting, appropriate GAP
advertising, authentication/pairing policy, and the Assistant operations that
select a source and request PA/BIG synchronization. Codec capabilities/services
must match the admitted profile and the intended BAP role; ordinary device-name
advertising is insufficient. Phone UI behavior requires interoperability tests.

Keep these services above the ISO data API. The current radio handoff requires
ACL idle and intentionally releases PA before exclusive BIS reception. Therefore
adding a service UUID alone cannot provide an active control connection during
playback. Concurrent ACL/BIS scheduling remains a prerequisite for dependable
Assistant control throughout playback; it is not implemented or qualified here.

Next order: finish autonomous public BAP sink lifecycle compatibility, then add
profile/GATT discovery and Assistant command handling with a verified coexistence
path. Do not falsely advertise unsupported LE Audio services in the meantime.

See the [ACL/BIS coexistence audit](reverse_engineering/acl_bis_coexistence.md)
for current shared-state/reset blockers, timing-model results and safe experiment
sequence. No simultaneous connection/playback result is claimed.
