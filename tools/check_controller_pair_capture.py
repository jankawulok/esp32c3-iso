#!/usr/bin/env python3
"""Validate the one-batch first-omitted/third-RX probe, not continuous recovery."""
import argparse
from pathlib import Path
import re

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('capture', type=Path)
p.add_argument('--frames', type=Path, required=True, help='external 100-byte source frame fixture')
p.add_argument('--bis', type=int, choices=(1, 2), default=1)
p.add_argument('--success-first', action='store_true', help='require first RX delivery and tail without RF')
p.add_argument('--first-rx', action='store_true', help='require real first RX with intentional payload discard and deadline')
a = p.parse_args()
if a.first_rx and a.success_first:
    p.error('--first-rx and --success-first are mutually exclusive')
s = a.capture.read_text(errors='replace')

def require(ok, reason):
    if not ok:
        raise SystemExit('FAIL: ' + reason)

require(not re.search(r'fault latched|ownership retained|Guru Meditation|assert failed|watchdog got triggered', s),
        'native fault or uncertain ownership')
rows = re.findall(r'c3_acl_ctrl_pair: slot=(\d+) state=(\d+) kind=(\d+) insert=(\d+) '
                  r'lead_hus=(\d+) requested=(\d+),(\d+) callback=(\d+),(\d+) '
                  r'queue=([0-9a-f]+)->([0-9a-f]+) remove=(\d+)', s)
require(len(rows) == 2, 'expected exactly two native receipts')
values = []
for expected, row in enumerate(rows):
    slot, state, kind, inserted, lead, c, f, cc, cf = map(int, row[:9])
    before, after = int(row[9], 16), int(row[10], 16)
    require((slot, state, kind, inserted, int(row[11])) == (expected, 4, (2 if expected == 0 else 1) if a.success_first else (2 if a.first_rx else expected + 1), 0, 0),
            'incorrect event kind, acceptance or retirement')
    require(lead >= 3075 and f < 625 and cf < 625, 'invalid publication lead/time')
    if expected == 0:
        require(before >> 16 == 0 and (before & 255) == (before >> 8 & 255), 'first queue not empty')
        if a.first_rx or a.success_first:
            next_index = ((before & 255) + 1) & 15
            require(after == (next_index | next_index << 8), 'first RX queue did not retire exactly once')
        else:
            require(before == after, 'omitted first event changed programmer queue')
    values.append((c * 625 + f, lead))
spacing = re.search(r'bounded BIS plan accepted=1 count=3 sub_interval_us=(\d+)', s)
require(spacing is not None, 'no qualified three-copy source')
wrap = 625 << 28
require((values[1][0] - values[0][0]) % wrap == 4 * int(spacing[1]), 'not first-to-third timing')
# Publication must precede the first requested start for both nodes, not just
# meet the lead bound individually after the first opportunity has passed.
require(values[1][1] > (values[1][0] - values[0][0]) % wrap, 'fallback was published too late')
rx = re.findall(r'c3_acl_ctrl_pair: RX bis=(\d+) copy=(\d+) payload=(\d+) good=(\d+) bytes=(\d+)', s)
require(len(rx) == 1 and tuple(map(int, rx[0][1:2] + rx[0][3:])) == (1 if a.success_first else 3, 1, 100),
        'third-copy receive failed or unexpected extra receives')
require(int(rx[0][0]) == a.bis, 'wrong BIS identity')
payload = bytearray()
for line in s.splitlines():
    m = re.search(r'c3_acl_ctrl_pair: ((?:[0-9a-fA-F]{2}(?: |$))+)', line)
    if m:
        payload.extend(bytes.fromhex(m[1]))
frames = a.frames.read_bytes()
require(frames and len(frames) % 100 == 0 and len(payload) == 100, 'bad source fixture or payload dump')
require(bytes(payload) in {frames[i:i + 100] for i in range(0, len(frames), 100)},
        'received bytes do not match source frames')
connected = s.find('ACL connected;')
cleanup = s.find('c3_acl_ctrl_lease: release=1 all_nodes_retired=1 restored=1')
disconnected = s.find('ACL disconnected;', connected + 1)
require(0 <= connected < s.find('c3_acl_ctrl_pair: RX') < cleanup < disconnected,
        'ACL/receive/cleanup lifecycle not bracketed')
if a.first_rx or a.success_first:
    first = re.findall(r'c3_acl_ctrl_pair: first_RX retired=(\d+) packets=(\d+) suppressed=(\d+) alarms=(\d+) stops=(\d+) switched=(\d+)', s)
    require(len(first) == 1, 'missing first RX receipt')
    retired, packets, suppressed, alarms, stops, switched = map(int, first[0])
    if a.success_first:
        require(retired == stops == 1 and alarms in (0, 1) and suppressed == switched == 0 and packets > 0,
                'first RX success/skip receipt failed')
        require(int(rows[1][9], 16) == int(rows[1][10], 16), 'tail changed programmer queue despite first success')
        print('PASS: first copy delivered and source-matched; prequeued tail retired without RF alongside ACL')
    else:
        require((retired, alarms, stops, switched) == (1, 1, 1, 1) and packets >= suppressed > 0,
                'first RX did not exercise intentional loss/deadline/channel switch')
        print('PASS: first RX deliberately discarded payload; prequeued third copy received, source-matched and retired alongside ACL')
else:
    print('PASS: first opportunity omitted without radio; third copy prequeued, received, source-matched and retired alongside ACL')
print('One batch only; continuous stereo recovery, natural loss and removal of pending tail nodes remain unqualified.')
