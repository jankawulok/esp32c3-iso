#!/usr/bin/env python3
"""Check a bounded controller-BIS UART capture against raw expected LC3 frames.

Input frames are supplied externally; vendor audio/firmware and logs stay out
of this repository. This verifies one packet and cleanup, not loss rate/timing.
"""
import argparse
import hashlib
from pathlib import Path
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('frames', type=Path, help='concatenated fixed-size raw LC3 frames')
    parser.add_argument('--allow-single-recycle', action='store_true', help='require eight clean events and one qualified slot0 reuse')
    parser.add_argument('--bis2-frames', type=Path, help='distinct expected frames for BIS2; requires both BIS identities')
    parser.add_argument('--frame-size', type=int, default=100)
    parser.add_argument('--min-events', type=int, default=1)
    parser.add_argument('--min-packets', type=int, default=1)
    args = parser.parse_args()
    log = args.capture.read_text(errors='replace')
    frames = args.frames.read_bytes()
    if args.frame_size <= 0 or not frames or len(frames) % args.frame_size:
        parser.error('expected frames must have a positive integral frame count')
    bis2_frames = args.bis2_frames.read_bytes() if args.bis2_frames else None
    if bis2_frames is not None and (not bis2_frames or len(bis2_frames) % args.frame_size):
        parser.error('BIS2 frames must have a positive integral frame count')
    reports = list(re.finditer(r'c3_acl_ctrl_rx: packets=(\d+) bad=(\d+) copied=(\d+)', log))
    if args.min_events < 1 or args.min_packets < 1 or len(reports) < args.min_events:
        raise SystemExit('FAIL: insufficient reported events')
    required = ('published=1 EOF=1 retired=1 fault=0',
                'release=1 all_nodes_retired=1 restored=1')
    if any(value not in log for value in required) or re.search(r'fault=1|fault latched|Guru Meditation|assert failed|rearm failed|ownership retained', log):
        raise SystemExit('FAIL: unconfirmed cleanup or controller fault')
    completions = re.findall(r'c3_acl_ctrl_rx: published=1 EOF=1 retired=1 fault=0', log)
    receipts = re.findall(r'c3_acl_ctrl_noop: receipt slot=(\d+) state=4 kind=2 .*?remove_rc=0', log)
    if args.allow_single_recycle:
        attempts = list(map(int, re.findall(r'c3_acl_ctrl_rx: identity bis=\d+ attempt=(\d+)', log)))
        if (len(reports) != 8 or sorted(map(int, receipts)) != [0, 0, 1, 2, 3, 4, 5, 6]
                or attempts != list(range(8))
                or log.count('recycle slot=0 absent=1 retired=1 receipt_archived=1') != 1):
            raise SystemExit('FAIL: missing exact eight-event/single-recycle evidence')
    elif len(set(receipts)) < args.min_events:
        raise SystemExit('FAIL: insufficient distinct clean native retirements')
    if len(completions) != len(reports) or len(receipts) != len(reports):
        raise SystemExit('FAIL: RX and native retirement receipt counts differ')
    connected = log.find('ACL connected;')
    disconnected = log.find('ACL disconnected;', connected + 1)
    previous = {}
    seen_bis = set()
    packets = []
    for index, report in enumerate(reports):
        if connected < 0 or not connected < report.start() < disconnected:
            raise SystemExit('FAIL: packet not bracketed by ACL connection and disconnect')
        count, bad, copied = map(int, report.groups())
        if bad or copied not in (0, args.frame_size) or (copied and not count):
            raise SystemExit('FAIL: packet errors or unexpected packet shape')
        stop = reports[index + 1].start() if index + 1 < len(reports) else len(log)
        section = log[report.end():stop]
        identity = re.search(r'c3_acl_ctrl_rx: identity bis=(\d+)', section)
        bis = int(identity[1]) if identity else 1
        if bis not in (1, 2) or (bis2_frames is not None and identity is None):
            raise SystemExit('FAIL: missing or unsupported BIS identity')
        counter = re.search(r'payload_count=(\d+)', section)
        if not counter:
            raise SystemExit('FAIL: missing planned payload counter')
        value = int(counter[1])
        if bis in previous and not 0 < ((value - previous[bis]) & ((1 << 39) - 1)) < (1 << 38):
            raise SystemExit('FAIL: repeated/stale planned payload counter')
        previous[bis] = value
        if not copied:
            continue
        expected = bis2_frames if bis == 2 and bis2_frames is not None else frames
        dump = bytearray()
        for line in log[report.end():stop].splitlines():
            match = re.search(r'c3_acl_ctrl_rx: ((?:[0-9a-fA-F]{2} ?)+)$', line)
            if match:
                dump.extend(bytes.fromhex(match[1]))
                if len(dump) >= args.frame_size:
                    break
        packet = bytes(dump[:args.frame_size])
        matches = sum(packet == expected[i:i + args.frame_size]
                      for i in range(0, len(expected), args.frame_size))
        if len(packet) != args.frame_size or not matches:
            raise SystemExit('FAIL: received payload differs from supplied source frames')
        packets.append(packet)
        seen_bis.add(bis)
    if bis2_frames is not None and seen_bis != {1, 2}:
        raise SystemExit('FAIL: both BIS payload identities were not verified')
    if len(packets) < args.min_packets:
        raise SystemExit('FAIL: insufficient matching packets')
    print(f'PASS: events={len(reports)} matching_packets={len(packets)} bytes_each={args.frame_size}, '
          'ACL connected, queue/backing/lease retired')
    print('payload_sha256=' + ','.join(sorted({hashlib.sha256(p).hexdigest() for p in packets})))



if __name__ == '__main__':
    main()
