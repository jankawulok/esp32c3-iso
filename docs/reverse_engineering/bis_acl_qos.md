# BIS/ACL capacity and scheduler QoS —2026-10-22

## H4 configured capacity

CONFIRMED local pinned SDK source:

- `components/bt/porting_btdm/controller/ble/Kconfig.in`: BT_LE_ISO_BIG range1..2,
  default1; BT_LE_ISO_BIS range1..6,default2; BT_LE_ISO_BIS_PER_BIG range1..total,
  defaulttotal. These are configurable resource limits, not measured RF capacity.
- H4 `components/bt/include/esp32h4/include/esp_bt.h` copies separate ACL/CIS/BIS
  counts into the controller configuration; hci_conn_num is their sum. The
  Bluedroid shared ACL option permits1..70(default3); NimBLE instead sources its
  connection count through the host/controller configuration.

LIKELY intended H4 capacity includes six total BIS with ACL alongside, subject to
profile/timing/resources. UNKNOWN: guaranteed six-BIS-plus-ACL throughput and any
smaller runtime controller limit. No H4 board is present, and neither Kconfig
ranges nor the handle sum establish simultaneous worst-case capacity. Distinguish
six BIS from six BIGs: the shared configuration permits two BIGs, not six.

## C3 priority evidence

Read-only objdump of pinned C3 sch_arb.o, outside Git at
`/tmp/c3-handoff-focus/sch_arb.dis`:

- `r_sch_arb_insert+4` preserves input candidate in s0. Conflict processing
  +24a/+24e loads candidate byte+22 and existing entry byte+22.
- +252 uses unsigned `existing >= candidate` to take the alternate branch.
  A strictly greater candidate priority reaches the potential displacement path,
  except +256/+25a explicitly excludes the current dispatched/active entry.
  This is NOT authority to stop an active radio event.
- `r_sch_arb_elt_cancel+8c..a4` can add the options low nibble to priority byte+22
  while decrementing an encoded count. Native priority aging exists; meanings of
  all option bits/cancellation lifetime remain incomplete.
- Native programmer separately clamps descriptor byte+20 to31 and packs it into
  exchange-memory control. Arbiter byte+22 and programmer byte+20 are separate
  stages; changing one is not a complete scheduler policy.

Current experimental BIS node preparation copies ACL's option/priority word with
maskffff3fff; it does not explicitly outrank ACL. Its programmed descriptor byte20
is5. We have NOT changed either field as part of500us guard testing. No native
QoS superiority or public priority API is claimed.

## Proposed policy, not yet implemented

BIS deadlines should usually outrank optional ACL bulk/GATT traffic. Preserve
connection maintenance, supervision, encryption and required control procedures.
Within audio, prefer a missing required BIS channel over redundant copies of an
already received payload. Do not starve BIS2 in order to protect BIS1 duplicates.

Implementation order:

1. Finish exact queue/record lifetime and shared-context handoff receipts.
2. Measure per-BIS missed deadlines and admission gaps; schedule both channels
   fairly before spending time on redundant copies.500us stays the working guard.
3. Audit native cancellation/defer callbacks and priority aging before permitting
   overlap in the admission model. Current model refuses protected ACL overlap
   BEFORE native insertion: a larger priority number cannot override that gate.
4. Test an explicit component-owned BIS priority at both stages, with bounded ACL
   maintenance budget and no writes to native ACL records. Confirm outcomes from
   callbacks/queue retirement, not insert success alone.

This is local radio scheduling QoS, separate from FreeRTOS task priorities and
from source-selected ISO parameters (BN/NSE/IRC/latency). Receiver scheduling
cannot create retransmissions the broadcaster did not transmit.
