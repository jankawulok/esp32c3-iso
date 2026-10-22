#!/usr/bin/env python3
"""Check bounded experimental stereo+ACL runtime receipts; not audio quality/RF loss."""
import argparse
from pathlib import Path
import re
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('capture', type=Path)
p.add_argument('--gatt-log', type=Path, help='optional bluetoothctl log with four-byte remote read counters')
p.add_argument('--min-gatt-reads', type=int, default=1)
p.add_argument('--min-events', type=int, default=3800)
p.add_argument('--max-plc-fraction', type=float, default=.05)
a = p.parse_args()
s = a.capture.read_text(errors='replace')
def require(ok, reason):
    if not ok:
        raise SystemExit('FAIL: ' + reason)
require(a.min_events > 0 and 0 <= a.max_plc_fraction <= 1, 'invalid limits')
require(not re.search(r'fault latched|fault slot=|ownership retained|Guru Meditation|assert failed|watchdog got triggered', s), 'fault or retained ownership')
events = re.findall(r'c3_acl_ctrl_stream: events=(\d+) good=(\d+)/(\d+) missing=(\d+)/(\d+) stopped=(\d+)', s)
require(bool(events), 'no stream metrics')
n, left, right, ml, mr, stopped = map(int, events[-1])
require(stopped == 1 and n >= a.min_events and n == left + right + ml + mr, 'incomplete/inconsistent receive counts')
wakes = re.findall(r'c3_acl_ctrl_stream: wakes=(\d+) errors=(\d+)', s)
require(bool(wakes) and int(wakes[-1][0]) > 0 and int(wakes[-1][1]) == 0, 'native wake failure')
end = re.search(r'acl_stereo_audio: stopped frames=(\d+) paired=(\d+) valid=(\d+)/(\d+) PLC=(\d+)/(\d+) output_drop=(\d+) errors=(\d+) output_rc=(-?\d+) codec_rc=(-?\d+)', s)
require(end is not None, 'no decoder/output shutdown receipt')
frames, paired, vl, vr, pl, pr, drops, errors, output, codec = map(int, end.groups())
require(frames > 0 and vl + pl == frames and vr + pr == frames and paired <= min(vl, vr), 'inconsistent stereo totals')
require(not (drops or errors or output or codec), 'decoder/output failure')
require(max(pl, pr) / frames <= a.max_plc_fraction, 'excessive concealment')
require(not re.search(r'acl_stereo_audio: frames=.*?stale=[1-9]|acl_stereo_audio: frames=.*?future=[1-9]', s), 'stale/out-of-window audio frames')
queue = re.search(r'bis_i2s: queue pushed=(\d+) consumed=(\d+)', s)
require(queue is not None and tuple(map(int, queue.groups())) == (frames, frames), 'PCM not fully drained')
cleanup = re.search(r'c3_acl_ctrl_lease: (?:release=1 all_nodes_retired=1 restored=1|idle release=1 all_nodes_absent=1 restored=1)', s)
connected = s.find('ACL connected;')
disconnected = s.find('ACL disconnected;', connected + 1)
require(cleanup is not None and 0 <= connected < cleanup.start() < end.start() < disconnected, 'ACL/retirement/output lifecycle not bracketed')
print(f'PASS: selected={n} received={left}/{right} output={frames} paired={paired} '
      f'PLC={pl}/{pr} ({100 * max(pl, pr) / frames:.2f}%), clean ACL/RX/audio shutdown')
print('PLC includes unscheduled opportunities and shutdown tail; not an RF packet-loss measurement.')

if a.gatt_log:
    gatt = re.sub(r'\x1b\[[0-9;]*[A-Za-z]', '', a.gatt_log.read_text(errors='replace'))
    values = sorted({int.from_bytes(bytes.fromhex(v), 'little') for v in
                     re.findall(r'^\s+((?:[0-9a-fA-F]{2} ){3}[0-9a-fA-F]{2})\s', gatt, re.M)})
    require(a.min_gatt_reads > 0 and len(values) >= a.min_gatt_reads and
            values == list(range(1, values[-1] + 1)), 'remote GATT read counter evidence incomplete')
    print(f'PASS: {len(values)} advancing remote GATT counters in the captured ACL session; individual overlap timestamps not checked.')
